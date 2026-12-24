// Mono3DS contributors, GPLv3 or later. See LICENSE.txt.
#pragma once

#include <array>
#include <atomic>
#include "common/common_types.h"

namespace Mono3DS {
enum class Panel : u8 { Full, Actions, Moves, Pause };
inline std::atomic<Panel> panel{Panel::Full};
inline std::atomic<Panel> displayed{Panel::Full};
inline std::atomic_int focus{0};
inline std::atomic_int pressed_slot{-1};
inline std::atomic_bool menu_input{};
inline std::atomic_uint overlay_percent{80};

// First override on a native menu exposes its original 3DS controls.
inline bool ToggleOriginal(bool visible) {
    return panel.exchange(Panel::Full) != Panel::Full || !visible;
}
inline std::array<std::atomic<u32>, 4> move_slots{}; // ID, remaining PP, capacity
inline constexpr u32 last_move = 617;                // X/Y, before the ORAS additions

inline bool Enabled(Panel kind, int index) {
    if (kind == Panel::Pause)
        return index >= 0 && index < 6;
    return index >= 0 && index < 4 && (kind == Panel::Actions || move_slots[index].load() != 0);
}

struct Point {
    u16 x, y;
};
constexpr Point Target(Panel kind, int index) {
    if (kind == Panel::Pause) {
        // Vertical list -> native two-column X menu.
        constexpr Point pause[] = {{240, 60},  {80, 60},  {80, 120},
                                   {240, 120}, {80, 180}, {240, 180}};
        return pause[index];
    }
    constexpr Point actions[] = {{160, 100}, {40, 216}, {280, 216}, {160, 224}};
    return kind == Panel::Actions ? actions[index]
                                  : Point{static_cast<u16>(80 + 160 * (index % 2)),
                                          static_cast<u16>(64 + 60 * (index / 2))};
}

inline bool MapTouch(Panel kind, float& x, float& y) {
    const int index = kind == Panel::Pause ? static_cast<int>(y * 6) : (y >= .5f) * 2 + (x >= .5f);
    if (!Enabled(kind, index))
        return false;
    focus = index;
    menu_input = true;
    const auto pos = Target(kind, index);
    x = pos.x / 320.f;
    y = pos.y / 240.f;
    return true;
}

// Only the selected layout owns controller input. Emit one short native touch
// per A edge, even if A stays held across a transition. B remains guest input.
struct Navigation {
    u32 previous{};
    unsigned remaining{};
    bool consume_a{};
    Point point{};
    Panel last{};

    template <typename Pad>
    bool Poll(Pad& pad) {
        const Panel kind = displayed.load();
        const u32 keys = pad.hex & 0x4f3u; // X, D-pad, B, A
        const u32 edge = keys & ~previous;
        previous = keys;
        if (edge & 0x402u) // X opens the pause menu, B returns through submenus.
            menu_input = true;
        if (!(keys & 1))
            consume_a = false;
        if (consume_a)
            pad.hex &= ~1u; // A held through dismissal must not reach the guest again.
        if (last != kind) {
            pressed_slot = -1;
            remaining = 0;
            last = kind;
        }
        if (kind == Panel::Full)
            return false;
        pad.hex &= ~0xf1u;
        int index = focus.load();
        if (kind == Panel::Pause && (edge & 0xf0u)) {
            index = (index + ((edge & 0x60u) ? 5 : 1)) % 6;
            focus = index;
        } else if (edge & 0xf0u) {
            const int axis = (edge & 0x30u) ? 1 : 2;
            if (Enabled(kind, index ^ axis))
                index ^= axis;
            else if (Enabled(kind, index ^ 3))
                index ^= 3;
            focus = index;
        }
        if ((edge & 1) && !remaining && Enabled(kind, index)) {
            point = Target(kind, index);
            consume_a = true;
            pressed_slot = index;
            menu_input = true;
            remaining = 9; // 38 ms at 234 Hz, covering a full 30 Hz game frame.
        }
        if (!remaining) {
            if (pressed_slot.load() >= 0)
                pressed_slot = -1;
            return false;
        }
        --remaining;
        return true;
    }
};
} // namespace Mono3DS
