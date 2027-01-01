// Licensed under GPLv2 or any later version. See misc/licenses/gplv2.txt.
package org.citra.citra_emu.overlay

import android.hardware.input.InputManager
import android.view.InputDevice
import android.view.KeyEvent

enum class ControllerVisibility {
    AUTO, ALWAYS_SHOW, ALWAYS_HIDE;

    fun visible(hasController: Boolean) = when (this) {
        AUTO -> !hasController
        ALWAYS_SHOW -> true
        ALWAYS_HIDE -> false
    }

    companion object {
        fun fromPreference(value: String?, previouslyShown: Boolean) =
            entries.firstOrNull { it.name == value } ?: if (previouslyShown) AUTO else ALWAYS_HIDE

        @JvmStatic
        fun connected(manager: InputManager) = manager.inputDeviceIds.any { id ->
            val device = manager.getInputDevice(id) ?: return@any false
            // Some phones advertise joystick axes without playable game buttons.
            isController(device.sources, device.isVirtual) &&
                device.hasKeys(KeyEvent.KEYCODE_BUTTON_A, KeyEvent.KEYCODE_BUTTON_B).all { it }
        }

        fun isController(sources: Int, virtual: Boolean) = !virtual &&
            ((sources and InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD ||
                (sources and InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK)
    }
}
