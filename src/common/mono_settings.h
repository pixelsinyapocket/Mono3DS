// Mono3DS contributors, GPLv3 or later. See LICENSE.txt.
#pragma once

#include <atomic>
#include "common/settings.h"

namespace Mono3DS {
// Shared Layout keys. The order also defines the per-game editor rows.
enum Option { Mode, Position, Size, Opacity, Scale, Peek, Cursor, Press, MapEnabled, MapCorner, MapSize, MapOpacity, Details, PeekHold, Count };
using OptionSetting = Settings::SwitchableSetting<int, true>;
inline OptionSetting options[Count]{
    OptionSetting{0, 0, 3, "mono_mode"},
    OptionSetting{0, 0, 5, "mono_position"},
    OptionSetting{80, 40, 100, "mono_overlay_percent"},
    OptionSetting{100, 20, 100, "mono_opacity"},
    OptionSetting{100, 70, 130, "mono_menu_scale"},
#if defined(_WIN32) || defined(__ANDROID__)
    OptionSetting{1, 0, 5, "mono_peek"},
#else
    OptionSetting{0, 0, 5, "mono_peek"},
#endif
    OptionSetting{1, 0, 2, "mono_cursor"},
    OptionSetting{0, 0, 4, "mono_press"},
    OptionSetting{0, 0, 1, "mono_map_enabled"},
    OptionSetting{3, 0, 3, "mono_map_corner"},
    OptionSetting{28, 18, 42, "mono_map_size"},
    OptionSetting{90, 30, 100, "mono_map_opacity"},
    OptionSetting{0, 0, 1, "mono_move_details"},
    OptionSetting{0, 0, 1, "mono_peek_hold"},
};
// Keep profile overrides separate from the user's persistent global/per-game settings.
inline std::atomic_bool external_active{};
inline std::atomic_int external_values[Count]{};
inline int Value(Option key) {
    return external_active ? external_values[key].load() : options[key].GetValue();
}
} // namespace Mono3DS
