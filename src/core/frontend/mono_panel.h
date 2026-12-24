// Mono3DS contributors, GPLv3 or later. See LICENSE.txt.
#pragma once

#include <array>
#include <atomic>
#include <cstdlib>
#include "common/common_types.h"

namespace Mono3DS {
enum class Panel : u8 { Full, Actions, Moves, Pause };
inline std::atomic<Panel> panel{Panel::Full};
inline std::atomic<Panel> displayed{Panel::Full};
inline std::atomic_int focus{0};
inline std::atomic_int pressed_slot{-1};
inline std::atomic_bool menu_input{};
// HID publishes only changes. Presentation is rebuilt on the render thread.
inline std::atomic_bool layout_enabled{}, touch_available{}, peek_held{}, layout_dirty{};
inline std::atomic_bool cursor_active{}, cursor_visible{}, dragging{};
inline std::atomic<float> pointer_x{.5f}, pointer_y{.5f};

inline std::atomic_bool cursor_dirty{};
inline std::atomic_bool map_visible{}, watch_area_nav{};
inline std::atomic_uint area_nav_draws{};
inline std::atomic_bool move_details{};
inline constexpr int GridHeight = 216;
inline constexpr int DetailHeight = 256;

// Only verified profiles own native controls. Other titles use original LCD images.
inline std::atomic_bool active{};
enum class Screens : u8 { Auto, Top, Overlay, Bottom, Dual };
inline std::atomic<Screens> detected{Screens::Dual};
inline std::atomic<Screens> manual{Screens::Auto};
inline std::atomic<Screens> preset_mode{Screens::Auto};
inline std::atomic_bool cursor_override{};

inline Screens CurrentScreens() {
    const auto choice = manual.load();
    const auto preset = preset_mode.load();
    const auto mode = choice != Screens::Auto ? choice
                    : preset != Screens::Auto ? preset : detected.load();
    return cursor_override && mode == Screens::Top ? Screens::Overlay : mode;
}

// Unprofiled games cycle the original LCDs. Native menus first reveal their original controls.
inline bool ToggleOriginal(bool visible) {
    if (!active || preset_mode != Screens::Auto) {
        switch (manual.load()) {
        case Screens::Auto:
            manual = CurrentScreens() == Screens::Overlay ? Screens::Dual : Screens::Overlay;
            break;
        case Screens::Overlay:
            manual = Screens::Dual;
            break;
        case Screens::Dual:
            manual = Screens::Top;
            break;
        case Screens::Top:
            manual = Screens::Bottom;
            break;
        case Screens::Bottom:
            manual = Screens::Auto;
            break;
        }
        return CurrentScreens() != Screens::Top;
    }
    return panel.exchange(Panel::Full) != Panel::Full || !visible;
}
inline std::array<std::atomic<u32>, 4> move_slots{}; // ID, remaining PP, capacity
inline constexpr u32 last_move = 621;
inline std::atomic_int pause_rows{6};
constexpr int PauseHeight(int rows) {
    return rows * 102 + 12;
}

inline bool Enabled(Panel kind, int index) {
    if (kind == Panel::Pause)
        return index >= 0 && index < pause_rows.load();
    return index >= 0 && index < 4 && (kind == Panel::Actions || move_slots[index].load() != 0);
}

struct Point {
    u16 x, y;
};
constexpr Point Target(Panel kind, int index) {
    if (kind == Panel::Pause) {
        if (pause_rows == 5)
            return {static_cast<u16>(80 + 160 * (index % 2)),
                    static_cast<u16>(60 + 60 * (index / 2))};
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
    if (kind == Panel::Moves && move_details) {
        y *= static_cast<float>(DetailHeight) / GridHeight;
        if (y >= 1.f)
            return false; // The information strip is not a move button.
    }
    const int index = kind == Panel::Pause ? static_cast<int>(y * pause_rows.load())
                                          : (y >= .5f) * 2 + (x >= .5f);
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
    u32 blocked{}, direction{}, stick{};
    unsigned repeat{};
    bool wait_neutral{};
    Point point{};
    Panel last{};

    template <typename Pad>
    bool Poll(Pad& pad, s16& x, s16& y) {
        const Panel kind = displayed.load();
        if (!active)
            return false;
        const u32 keys = pad.hex & 0x4f3u; // X, D-pad, B, A
        const u32 edge = keys & ~previous;
        if (last != kind) {
            blocked |= previous;
            wait_neutral = wait_neutral || stick != 0;
            direction = repeat = 0;
            pressed_slot = -1;
            remaining = 0;
            last = kind;
        }
        previous = keys;
        blocked &= keys;
        pad.hex &= ~blocked;
        if (edge & 0x402u) // X opens the pause menu, B returns through submenus.
            menu_input = true;

        // Calibrated range +/-154. Separate engage/release thresholds and
        // favour the current axis near diagonals to avoid alternating steps.
        const int ax = std::abs(x), ay = std::abs(y);
        if (ax <= 40 && ay <= 40) {
            stick = 0;
            wait_neutral = false;
        } else if (ax >= 80 || ay >= 80) {
            const bool use_x = stick && std::abs(ax - ay) <= 16 ? (stick & 0x30) != 0 : ax > ay;
            stick = use_x ? (x > 0 ? 0x10 : 0x20) : (y > 0 ? 0x40 : 0x80);
        }
        if (kind != Panel::Full || wait_neutral)
            x = y = 0;
        if (kind == Panel::Full)
            return false;
        const u32 dpad = pad.hex & 0xf0u;
        const u32 held = dpad ? (dpad & direction ? direction : dpad & (0u - dpad))
                              : (wait_neutral ? 0 : stick);
        pad.hex &= ~0xf1u; // B remains a single guest cancel, A becomes touch.
        bool step = held && held != direction;
        if (held != direction) {
            direction = held;
            repeat = 82; // 350 ms at 234 Hz; first movement is immediate.
        } else if (held && kind == Panel::Pause && --repeat == 0) {
            repeat = 28;
            step = true;
        }
        int index = focus.load();
        if (kind == Panel::Pause && step) {
            const int rows = pause_rows.load();
            index = (index + ((held & 0x60u) ? rows - 1 : 1)) % rows;
            focus = index;
        } else if (step) {
            // A held direction must not repeatedly flip a two-cell grid.
            const int axis = (held & 0x30u) ? 1 : 2;
            if (Enabled(kind, index ^ axis))
                index ^= axis;
            else if (Enabled(kind, index ^ 3))
                index ^= 3;
            focus = index;
        }
        if ((edge & 1) && !(keys & 2) && !remaining && Enabled(kind, index)) {
            point = Target(kind, index);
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
