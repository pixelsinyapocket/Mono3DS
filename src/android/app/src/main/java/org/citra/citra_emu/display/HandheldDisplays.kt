// Pixels inya pocket | GPL-3.0-or-later
package org.citra.citra_emu.display

import android.content.Context
import android.hardware.display.DisplayManager
import android.os.Build
import android.view.InputDevice
import android.view.WindowManager
import android.view.Display

object HandheldDisplays {
    // Query on display changes and setup only. A second built-in LCD can
    // present as HDMI, with a different resolution from the touch panel.
    @Suppress("DEPRECATION")
    fun primary(context: Context): Display? =
        context.getSystemService(WindowManager::class.java)?.defaultDisplay

    fun hasPair(context: Context): Boolean {
        val dm = context.getSystemService(DisplayManager::class.java) ?: return false
        val main = dm.getDisplay(Display.DEFAULT_DISPLAY)
        return dm.getDisplays(DisplayManager.DISPLAY_CATEGORY_PRESENTATION).any { isPair(main, it) }
    }

    private fun multipleTouchPanels(): Boolean {
        var count = 0
        for (id in InputDevice.getDeviceIds()) {
            val device = InputDevice.getDevice(id) ?: continue
            if (!device.isVirtual && device.supportsSource(InputDevice.SOURCE_TOUCHSCREEN) &&
                ++count >= 2) return true
        }
        return false
    }

    private fun prefs(context: android.content.Context) =
        context.getSharedPreferences("handheld_display", android.content.Context.MODE_PRIVATE)

    @JvmStatic fun dual(context: android.content.Context) = prefs(context).getBoolean("dual", false)

    @JvmStatic fun select(activity: android.app.Activity, changed: Runnable) {
        android.app.AlertDialog.Builder(activity)
            .setTitle("Screen mode")
            .setSingleChoiceItems(arrayOf("Auto · Prefer bottom screen", "Dual · Always use both"),
                if (dual(activity)) 1 else 0) { dialog, selected ->
                prefs(activity).edit().putBoolean("dual", selected == 1).apply()
                dialog.dismiss()
                changed.run()
            }.show()
    }

    @JvmStatic fun isPair(primary: Display?, secondary: Display?): Boolean {
        if (primary == null || secondary == null || !primary.isValid || !secondary.isValid ||
            primary.displayId == secondary.displayId || secondary.state == Display.STATE_OFF ||
            secondary.name == "HiddenDisplay" || secondary.flags and Display.FLAG_PRIVATE != 0 ||
            secondary.flags and Display.FLAG_PRESENTATION == 0) return false

        // Presentation alone includes virtual and wireless displays. Android
        // doesn't provide a public physical-panel type on all supported APIs.
        val protectedOutput = Display.FLAG_SECURE or Display.FLAG_SUPPORTS_PROTECTED_BUFFERS
        return (Build.VERSION.SDK_INT >= 31 && secondary.deviceProductInfo != null) ||
            secondary.flags and protectedOutput == protectedOutput || multipleTouchPanels()
    }
}
