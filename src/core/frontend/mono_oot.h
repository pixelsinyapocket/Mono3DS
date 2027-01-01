// Mono3DS contributors, GPLv3 or later. See LICENSE.txt.
#pragma once

#include "core/frontend/mono_panel.h"

namespace Mono3DS::Oot {
// CTR-P-AQEE. Match the loaded, unpatched text before using any guest addresses.
inline constexpr u64 Title = 0x0004000000033500ULL;
inline constexpr u32 TextSize = 0x3c99a8;
inline constexpr u64 Fingerprint = 0xfb2726ac60f896f4ULL;
inline std::atomic_bool enabled{};

// Symbol references: gamestabled/OoT3D_Randomizer 1a7419b, code/oot.ld and
// include/z3D/z3D.h. Verified against the local AQEE executable. Gameplay init
// and update store state+0x14 at 0x539f98. Check the live main callback so a
// leftover pointer or a zero-initialised pause flag cannot identify gameplay.
struct Detector {
    bool saw_play{};

    template <typename Read>
    Screens Sample(const Read& read) {
        const auto context = read(0x539f98).value_or(0);
        if (context >= 0x14 && !(context & 3) &&
            read(context - 0x10) == 0x45238cu && read(0x587958 + 0x14e4) == 0u) {
            // PauseContext_GetState (0x3695f8) and its setter (0x2f43d8).
            const auto pause = read(0x5043d4 + 0x14);
            if (pause == 1u) {
                saw_play = false;
                return Screens::Overlay;
            }
            if (pause == 0u) {
                // Show menus immediately, but don't hide one on a single
                // transient unpaused sample between pages.
                if (!saw_play) {
                    saw_play = true;
                    return detected.load();
                }
                return Screens::Top;
            }
        }
        saw_play = false;
        return Screens::Dual;
    }
};
inline Detector detector;
} // namespace Mono3DS::Oot
