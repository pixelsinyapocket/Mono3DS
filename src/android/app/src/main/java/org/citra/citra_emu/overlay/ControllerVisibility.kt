// Licensed under GPLv2 or any later version. See misc/licenses/gplv2.txt.
package org.citra.citra_emu.overlay

import android.view.InputDevice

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

        fun isController(sources: Int, virtual: Boolean) = !virtual &&
            ((sources and InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD ||
                (sources and InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK)
    }
}
