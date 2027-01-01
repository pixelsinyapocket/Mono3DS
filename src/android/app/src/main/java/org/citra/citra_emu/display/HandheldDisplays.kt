// Pixels inya pocket | GPL-3.0-or-later
package org.citra.citra_emu.display

import android.os.Build
import android.view.Display

object HandheldDisplays {
    // This handheld exposes its second internal panel as HDMI. Do not commandeer
    // ordinary external monitors, casting sessions or the emulator's virtual surface.
    @JvmField val rgds = Build.MANUFACTURER.equals("Anbernic", true) &&
        Build.MODEL.replace(" ", "").equals("RGDS", true)

    @JvmStatic fun isPair(primary: Display?, secondary: Display?): Boolean =
        rgds && primary != null && secondary != null &&
            primary.displayId != secondary.displayId && secondary.isValid &&
            secondary.state != Display.STATE_OFF && secondary.name != "HiddenDisplay" &&
            secondary.flags and Display.FLAG_PRIVATE == 0 &&
            secondary.flags and Display.FLAG_PRESENTATION != 0 &&
            secondary.mode.physicalWidth == primary.mode.physicalWidth &&
            secondary.mode.physicalHeight == primary.mode.physicalHeight
}
