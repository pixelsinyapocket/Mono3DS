// Mono3DS contributors, GPLv3 or later. See LICENSE.txt.
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdlib>
#include <optional>
#include "common/common_types.h"

namespace Mono3DS {
enum class Panel : u8 { Full, Actions, Moves, Pause, Choice, Pockets, Inventory, Use, Team, HeldSource, HeldTarget, MemberActions, TargetParty,
                        RestoreItems, FieldTeam, OrderSource, OrderTarget, FieldActions, HeldActions, BagRows, BagOptions, SummaryCard, ItemDialog, QuantityDialog, ConfirmDialog, Notice };
struct ResultNotice {
    std::array<char, 48> first{}, second{};
    bool operator==(const ResultNotice&) const = default;
};
inline ResultNotice notice{};
struct FieldDialog {
    std::array<char, 40> subject{};
    unsigned available{}, quantity{};
    bool can_use{}, saving{}, giving{};
    unsigned registration{};
    bool operator==(const FieldDialog&) const = default;
};
inline FieldDialog field_dialog{};
inline u32 dialog_revision{};
inline std::atomic_bool dialog_has_use{}, dialog_give{};
constexpr bool FieldModal(Panel p) {
    return p == Panel::Notice || p == Panel::ConfirmDialog || p == Panel::QuantityDialog || p == Panel::ItemDialog;
}
struct SummaryData {
    std::array<char, 16> nature{};
    std::array<char, 25> nickname{}, species{}, ability{}, item{};
    std::array<std::array<char, 25>, 4> moves{};
    std::array<unsigned, 4> pp{}, max_pp{}, ids{};
    std::array<unsigned, 5> stats{};
    unsigned level{}, hp{}, max_hp{};
};
inline SummaryData summary_data{};
inline u32 summary_revision{}, bag_pocket{};
inline std::atomic_bool original_summary{}, summary_details{};
constexpr bool BagPanel(Panel p) {
    return p == Panel::BagRows || p == Panel::BagOptions;
}
// Renderer owns the fixed snapshot. Never pass guest pointers to HID.
struct ListItem {
    bool operator==(const ListItem&) const = default;
    std::array<char, 25> name{};
    u32 record{};
};
inline std::array<ListItem, 6> bag_rows{};
inline std::atomic_int bag_count{}, bag_actions{};
inline int bag_cursor{};
inline bool bag_free_space{};
inline u32 bag_revision{};
constexpr bool FieldActions(Panel p) {
    return p == Panel::FieldActions || p == Panel::HeldActions;
}
constexpr bool PickSource(Panel p) {
    return p == Panel::HeldSource || p == Panel::OrderSource;
}
constexpr bool FieldGrid(Panel p) {
    return p == Panel::FieldTeam || p == Panel::OrderSource || p == Panel::OrderTarget;
}
inline std::atomic_int held_request{-1}, held_cursor{-1};
inline std::atomic_uint held_mask{};
inline std::atomic_bool selected_has_item{};
inline std::atomic_int member_slot{-1};
constexpr bool HeldItems(Panel kind) {
    return kind == Panel::HeldSource || kind == Panel::HeldTarget || FieldGrid(kind);
}
constexpr bool Roster(Panel kind) {
    return kind == Panel::Team || kind == Panel::TargetParty || HeldItems(kind);
}
inline std::atomic_int target_highlight{-1};
// Preserve the game's party sprites, status indicators, cursor and contextual
// commands together. Full routes both drawing and input to the original screen
// inside the current field or battle overlay.
constexpr Panel PresentationPanel(Panel kind) {
    return Roster(kind) || FieldActions(kind) || kind == Panel::MemberActions
               ? Panel::Full : kind;
}
inline constexpr int TargetHeight = 380;
inline constexpr int HeldHeight = 480;
inline constexpr int PocketHeight = 318;
inline std::atomic<u32> item_record{};
// Render-thread snapshot. Never expose guest pointers to input or rendering.
struct ItemSheet {
    std::array<char, 25> name{};
    std::array<char, 193> description{};
    unsigned count{}, pocket{};
};
inline ItemSheet sheet_data{};
inline u32 sheet_revision{};
struct Member {
    std::array<char, 13> name{};
    std::array<char, 13> held{};
    u16 hp{}, max_hp{};
    u8 level{};
    bool asleep{};
    bool operator==(const Member&) const = default;
};
// Single render thread owns the snapshot. HID only needs the selectable count.
inline std::array<Member, 6> team{};
inline std::atomic_int team_count{};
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
inline std::atomic_bool active{}, sun_input{};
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
// Both families expose redundant 14-byte move records. Only publish a
// complete, matching set with known metadata and valid PP.
template <typename Read>
bool ReadMovePairs(Read& read, u32 first, u32 second, u32 maximum, std::array<u32, 4>& result) {
    for (u32 i = 0; i < result.size(); ++i) {
        const auto record = [&](u32 address) -> std::optional<u32> {
            const auto lo = read(address & ~3u);
            if (!lo || !(address & 2))
                return lo;
            const auto hi = read(address + 2);
            if (!hi)
                return std::nullopt;
            return (*lo >> 16) | (*hi << 16);
        };
        const auto value = record(first + i * 14);
        if (!value || value != record(second + i * 14))
            return false;
        const u32 id = *value & 65535, pp = (*value >> 16) & 255, max_pp = *value >> 24;
        if (*value && (!id || id > maximum || !max_pp || max_pp > 64 || pp > max_pp))
            return false;
        result[i] = *value;
    }
    return result[0] != 0;
}

template <typename Read>
bool PublishMoves(Read& read, u32 first, u32 second, u32 maximum) {
    std::array<u32, 4> result{};
    if (!ReadMovePairs(read, first, second, maximum, result))
        return false;
    for (unsigned i = 0; i < result.size(); ++i)
        if (move_slots[i].load() != result[i])
            move_slots[i] = result[i];
    return true;
}

inline std::atomic_int pause_rows{6};
inline std::atomic_bool hoenn_style{}, replacement{};
constexpr int PauseHeight(int rows) {
    return rows * 102 + 12;
}

inline bool Enabled(Panel kind, int index) {
    if (kind == Panel::Notice) return index == 0;
    if (FieldModal(kind))
        return index >= 0 && index < (kind == Panel::ConfirmDialog ? 2 : 4) &&
               (kind != Panel::ItemDialog || index != 0 || dialog_has_use);
    if (kind == Panel::SummaryCard)
        return index >= 0 && index < 4;
    if (kind == Panel::BagOptions)
        return index >= 0 && index < bag_actions;
    if (kind == Panel::RestoreItems)
        return index >= 0 && index < 3;
    if (kind == Panel::HeldActions && !selected_has_item)
        return index == 0 || index == 3;
    if (FieldActions(kind))
        return index >= 0 && index < (kind == Panel::FieldActions && !sun_input ? 5 : 4);
    if (kind == Panel::MemberActions && replacement && index == 1)
        return false;
    if (kind == Panel::MemberActions)
        return index >= (member_slot == 0 ? 1 : 0) && index < (sun_input ? 4 : 5);
    if (Roster(kind))
        return index >= 0 && index < team_count.load();
    if (kind == Panel::Inventory || kind == Panel::Use)
        return index == 0 || index == 1;
    if (kind == Panel::Pockets)
        return index >= 0 && index < 6;
    if (kind == Panel::Choice)
        return index >= 0 && index < 2;
    if (kind == Panel::Pause)
        return index >= 0 && index < pause_rows.load();
    return index >= 0 && index < 4 && (kind == Panel::Actions || move_slots[index].load() != 0);
}

struct Point {
    u16 x, y;
};
inline Point Target(Panel kind, int index) {
    if (kind == Panel::Notice) return {144, 20};
    if (kind == Panel::ItemDialog)
        return {274, static_cast<u16>(134 + 30 * index)};
    if (kind == Panel::QuantityDialog) {
        constexpr Point qty_points[] = {{263,185},{263,160},{250,107},{297,215}};
        return qty_points[index];
    }
    if (kind == Panel::ConfirmDialog)
        return !sun_input && dialog_give ? Point{274, static_cast<u16>(194 + 30 * index)}
                         : sun_input ? Point{258, static_cast<u16>(66 + 28 * index)}
                         : Point{274, static_cast<u16>(84 + 30 * index)};
    if (kind == Panel::SummaryCard)
        return sun_input ? Point{15, 224} : Point{296, 225};
    if (kind == Panel::BagOptions)
        return {242, static_cast<u16>(222 - (bag_actions - 1 - index) * 28)};
    if (FieldActions(kind) && !sun_input)
        return {274, static_cast<u16>((kind == Panel::FieldActions ? 105 : 135) + index * 30)};
    if (FieldActions(kind))
        return {266, static_cast<u16>(134 + index * 28)};
    if (kind == Panel::TargetParty)
        return {72, static_cast<u16>(19 + 33 * index)};
    if (kind == Panel::RestoreItems) {
        constexpr Point choices[] = {{120,175},{120,210},{299,225}};
        return choices[index];
    }
    if (kind == Panel::MemberActions) {
        constexpr Point xy[] = {{160,105},{120,175},{62,210},{190,210},{299,225}};
        constexpr Point alola[] = {{181,179},{115,211},{236,211},{15,224}};
        return sun_input ? alola[index] : xy[index];
    }
    if (kind == Panel::Use && sun_input)
        return index ? Point{15, 222} : Point{180, 222};
    if (kind == Panel::Inventory || kind == Panel::Use)
        return index ? Point{298, 221} : kind == Panel::Use ? Point{130, 215} : Point{80, 32};
    if (Roster(kind))
        return {static_cast<u16>(80 + 160 * (index % 2)),
                static_cast<u16>(sun_input ? 40 + 63 * (index / 2) : 30 + 60 * (index / 2))};
    if (kind == Panel::Pockets) {
        if (sun_input) {
            constexpr Point tabs[] = {{230,47},{15,222},{169,12},{211,12},{253,12},{295,12}};
            return tabs[index];
        }
        constexpr Point kalos[] = {{80,50},{240,50},{80,134},{240,134},{120,214},{298,222}};
        constexpr Point hoenn[] = {{73,50},{245,66},{73,122},{245,138},{120,215},{296,222}};
        return hoenn_style ? hoenn[index] : kalos[index];
    }
    // Base Sun's 320x240 Battle_BTN layout has a vertical move list.
    // Resolve the guest button centre independently of the native grid.
    if (kind == Panel::Choice)
        return sun_input ? Point{160, static_cast<u16>(90 + 60 * index)}
                         : Point{160, static_cast<u16>(109 + 70 * index)};
    if (sun_input && kind != Panel::Pause) {
        constexpr Point commands[] = {{285, 121}, {41, 165}, {41, 81}, {163, 219}};
        return kind == Panel::Actions ? commands[index]
                                     : Point{238, static_cast<u16>(51 + 50 * index)};
    }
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
    if (kind == Panel::Notice) {
        const auto target = Target(kind, 0);
        x = target.x / 320.f;
        y = target.y / 240.f;
        return true;
    }
    if (FieldModal(kind)) {
        const int py = static_cast<int>(y * (kind == Panel::ConfirmDialog ? 236 : 320));
        const int row = py - (kind == Panel::ConfirmDialog ? 128 : 112);
        if (row < 0 || row % 102 >= 96 || x < .016f || x > .984f || (x > .493f && x < .507f))
            return false;
        const int choice = 2 * (row / 102) + (x >= .5f);
        if (!Enabled(kind, choice)) return false;
        const auto target = Target(kind, choice);
        x = target.x / 320.f;
        y = target.y / 240.f;
        return true;
    }
    if (kind == Panel::SummaryCard) {
        if (y < 400.f / 480) return false;
        const int tab = std::clamp(static_cast<int>(x * 4), 0, 3);
        focus = tab;
        if (tab < 2) {
            summary_details = tab == 1;
            return false;
        }
        if (tab == 2) {
            original_summary = true;
            menu_input = true;
            return false;
        }
        x = (sun_input ? 15.f : 296.f) / 320;
        y = 225.f / 240;
        return true;
    }
    if (kind == Panel::BagRows) {
        const int index = static_cast<int>(y * 4);
        if (!sun_input) {
            if (index == 3) {
                const int tab = std::clamp(int(x * 6), 0, 5);
                x = (tab == 5 ? 299.f : 16.f + 32 * tab) / 320;
                y = (tab == 5 ? 225.f : 19.f) / 240;
                return true;
            }
            const int n = bag_count;
            if (n <= 2 && index == 0) return false;
            const int row = n <= 2 ? (n == 1 ? 0 : int(x >= .5f)) : index * 2 + (x >= .5f);
            if (row < 0 || row >= bag_count) return false;
            x = 230.f / 320;
            y = (30.f + row * 30) / 240;
            return true;
        }
        if (index == 3) {
            if (x < .85f) {
                x = (159.f + 24 * static_cast<int>(x * 6 / .85f)) / 320;
                y = 11.f / 240;
            } else {
                x = 15.f / 320;
                y = 222.f / 240;
            }
            return true;
        }
        const int row = index * 2 + (x >= .5f);
        if (row < 0 || row >= bag_count)
            return false;
        x = 230.f / 320;
        y = (46.f + row * 28) / 240;
        return true;
    }
    if (kind == Panel::BagOptions) {
        const int count = bag_actions.load();
        const int row = static_cast<int>(y * 4) - (4 - count);
        if (row < 0 || row >= count)
            return false;
        x = 242.f / 320;
        y = (222.f - (count - 1 - row) * 28) / 240;
        return true;
    }
    if (kind == Panel::Actions && sun_input) {
        y *= static_cast<float>(DetailHeight) / GridHeight;
        if (y >= 1.f) {
            // The physical Y key goes straight to the guest. A footer tap
            // instead targets the game's original ball shortcut, once.
            x = 14.f / 320.f;
            y = 14.f / 240.f;
            return true;
        }
    }
    if (kind == Panel::Moves && move_details) {
        y *= static_cast<float>(DetailHeight) / GridHeight;
        if (y >= 1.f)
            return false; // The information strip is not a move button.
    }
    if ((kind == Panel::Inventory || kind == Panel::Use) && y < (sun_input ? .66667f : .5f))
        return false;
    if (kind == Panel::TargetParty || kind == Panel::Team) {
        y *= static_cast<float>(TargetHeight) / PocketHeight;
        if (y >= 1.f) {
            if (x < .75f || (kind == Panel::Team && replacement))
                return false;
            x = (sun_input ? 15.f : 298.f) / 320;
            y = 222.f / 240;
            return true;
        }
    }
    if (HeldItems(kind) && y < .125f && x > .75f) {
        x = (sun_input ? 15.f : 295.f) / 320;
        y = 222.f / 240;
        return true;
    }
    if (kind == Panel::FieldTeam && y > .81f && x > .28f) {
        x = (sun_input ? (x > .64f ? 268.f : 150.f) : (x > .64f ? 110.f : 40.f)) / 320;
        y = 222.f / 240;
        return true;
    }
    if (HeldItems(kind)) {
        y = (y * HeldHeight - 60.f) / (kind == Panel::FieldTeam ? 330.f : 420.f);
        if (y < 0)
            return false;
    }
    if ((kind == Panel::MemberActions || FieldActions(kind)) && y < 1.f / 3 && (sun_input || x < .5f))
        return false;
    const int index = kind == Panel::RestoreItems ? (y < .5f ? (x >= .5f) : 2)
                    : (kind == Panel::MemberActions || FieldActions(kind)) ? (y < 1.f / 3 ? 4 : (y >= 2.f / 3) * 2 + (x >= .5f))
                    : (kind == Panel::Pockets || Roster(kind)) ? 2 * static_cast<int>(y * 3) + (x >= .5f)
                    : (kind == Panel::Inventory || kind == Panel::Use) ? (x >= .5f)
                    : kind == Panel::Choice ? (x >= .5f) : kind == Panel::Pause ? static_cast<int>(y * pause_rows.load())
                                          : (y >= .5f) * 2 + (x >= .5f);
    if (!Enabled(kind, index))
        return false;
    focus = index;
    menu_input = true;
    if (PickSource(kind) && sun_input) {
        if (held_mask.load() & (1u << index))
            held_request = index;
        return false; // Guest touch drags the item instead of choosing a source.
    }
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
    unsigned source_ticks{}, source_pulse{}, source_steps{}, source_release{};
    u32 source_button{};
    int source_from{-1};

    // Advance the actual game cursor one edge at a time. Never confirm an
    // inferred position. Abort on cancel, transition or missing feedback.
    u32 SourceButton(bool cancel) {
        const int goal = held_request.load();
        const int here = held_cursor.load();
        if (cancel || goal < 0 || goal >= team_count || ++source_ticks > 180) {
            held_request = -1;
            source_ticks = source_pulse = source_steps = source_release = 0;
            source_from = -1;
            return 0;
        }
        if (source_pulse) {
            if (--source_pulse == 0) {
                // A single neutral HID sample may be missed between game frames.
                // Separate repeated directions without delaying the first input.
                source_release = 9;
                return 0;
            }
            return source_button;
        }
        if (source_release) {
            --source_release;
            return 0;
        }
        if (here < 0 || here == source_from || source_steps >= 5)
            return 0;
        source_from = here;
        ++source_steps;
        source_pulse = 10;
        if (here == goal) {
            source_steps = 5;
            return source_button = 1;
        }
        if (here / 2 != goal / 2)
            return source_button = here < goal ? 0x80 : 0x40;
        return source_button = here < goal ? 0x10 : 0x20;
    }


    template <typename Pad>
    bool Poll(Pad& pad, s16& x, s16& y) {
        const Panel kind = displayed.load();
        if (!active && !sun_input)
            return false;
        const u32 keys = pad.hex & 0x4f3u; // X, D-pad, B, A
        const u32 edge = keys & ~previous;
        if (last != kind) {
            blocked |= previous;
            wait_neutral = wait_neutral || stick != 0;
            direction = repeat = 0;
            pressed_slot = -1;
            remaining = 0;
            if (PickSource(last))
                SourceButton(true);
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
        // The field list uses the game's own cursor for scrolling, sorting,
        // descriptions and validation. Never also inject an A touch.
        if (kind == Panel::BagRows || kind == Panel::Notice) {
            if (wait_neutral)
                x = y = 0;
            return false;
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
        if (kind == Panel::BagOptions && step) {
            const int count = bag_actions.load();
            if (count > 0)
                focus = index = (index + ((held & 0x60u) ? count - 1 : 1)) % count;
        } else if (kind == Panel::HeldActions && !selected_has_item && step) {
            index = index == 0 ? 3 : 0;
            focus = index;
        } else if (kind == Panel::RestoreItems && step) {
            index = index == 2 ? 0 : (held & 0x30u) ? index ^ 1 : 2;
            focus = index;
        } else if ((kind == Panel::MemberActions || (kind == Panel::FieldActions && !sun_input)) && step) {
            if (index == 4)
                index = (held & 0x40u) ? 3 : 1;
            else if (!sun_input && ((index == 1 && (held & 0x40u)) ||
                                    (index == 3 && (held & 0x80u))))
                index = 4;
            else
                index ^= (held & 0x30u) ? 1 : 2;
            if (!Enabled(kind, index))
                index = Enabled(kind, 1) && (held & 0x30u) ? 1 : 3;
            focus = index;
        } else if ((kind == Panel::Pockets || Roster(kind)) && step) {
            const int count = Roster(kind) ? team_count.load() : 6;
            if (held & 0x30u) {
                if ((index ^ 1) < count)
                    index ^= 1;
            } else {
                const int rows = (count + 1) / 2;
                const int row = (index / 2 + ((held & 0x40u) ? rows - 1 : 1)) % rows;
                index = std::min(row * 2 + index % 2, count - 1);
            }
            focus = index;
        } else if (kind == Panel::ConfirmDialog && step) {
            focus = index = (held & 0x60u) ? 0 : 1;
        } else if (kind == Panel::SummaryCard && step) {
            focus = index = (index + ((held & 0x60u) ? 3 : 1)) % 4;
            if (index < 2) summary_details = index == 1;
        } else if ((kind == Panel::Choice || kind == Panel::Inventory || kind == Panel::Use) && step) {
            index = (held & 0x60u) ? 0 : 1;
            focus = index;
        } else if (kind == Panel::Pause && step) {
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
        if (PickSource(kind) && sun_input) {
            if ((edge & 1) && Enabled(kind, index) && (held_mask.load() & (1u << index)))
                held_request = index;
            pad.hex |= SourceButton(keys & 2);
            return false;
        }
        if ((edge & 1) && !(keys & 2) && !remaining && Enabled(kind, index)) {
            if (kind == Panel::SummaryCard && index < 2) {
                summary_details = index == 1;
                return false;
            }
            if (kind == Panel::SummaryCard && index == 2) {
                original_summary = true;
                menu_input = true;
                return false;
            }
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
