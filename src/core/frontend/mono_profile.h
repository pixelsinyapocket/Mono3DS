// Mono3DS contributors, GPLv3 or later. See LICENSE.txt.
#pragma once

#include <array>
#include <atomic>
#include <optional>
#include <span>
#include "common/common_types.h"
#include "core/frontend/mono_panel.h"

namespace Mono3DS {
enum class State {
    Unknown,
    Field,
    BattleIntro,
    BattleActions,
    Moves,
    Animation,
    Party,
    Bag,
    Menu,
    Pokedex,
    Keyboard,
    Confirmation,
    NativeMenu,
    Trainer,
    Options,
    CommandGap,
    BattleBag,
    BattleParty
};

enum class Original { Overlay, Primary, Both, BattleOverlay };
inline std::atomic<Original> original{Original::Overlay};

constexpr Original Presentation(State state) {
    switch (state) {
    case State::BattleBag:
    case State::BattleParty:
        return Original::BattleOverlay;
    case State::Party:
    case State::Bag:
    case State::Confirmation:
        return Original::Primary;
    case State::Trainer:
    case State::Options:
    case State::Pokedex:
    case State::Keyboard:
        return Original::Both;
    default:
        return Original::Overlay;
    }
}

constexpr bool ShowTouch(State state) {
    // Boot, loading and unmatched screens always start unobstructed.
    switch (state) {
    case State::BattleActions:
    case State::Moves:
    case State::NativeMenu:
    case State::Menu:
    case State::BattleBag:
    case State::BattleParty:
    case State::Bag:
    case State::Party:
    case State::Pokedex:
    case State::Trainer:
    case State::Options:
    case State::Keyboard:
    case State::Confirmation:
        return true;
    default:
        return false;
    }
}

// This image has no usable NCSD CVer or title version. Identify its loaded text
// rather than assigning a region or inheriting another cartridge's version.
struct Profile {
    u64 title;
    u32 text_size;
    u64 text_id;
    std::array<u32, 5> addresses;
};

inline constexpr Profile pokemon_y{0x0004000000055E00ULL,
                                   0x43bedc,
                                   0x44aaed65f8bc70c9ULL,
                                   {0x623900, 0x623700, 0x623ae4, 0x623b04, 0x5d111c}};

// FNV-1a build identifier, computed once on load. No game bytes are stored.
inline u64 TextId(std::span<const u8> code) {
    u64 id = 14695981039346656037ULL;
    for (const auto byte : code)
        id = (id ^ byte) * 1099511628211ULL;
    return id;
}

// Guest UI parameters sampled in the English opening sequence, Aquacorde Town
// and Shauna battle. Match combinations: individual values recur across menus.
constexpr State Classify(const std::array<u32, 5>& words) {
    const auto [a, b, c, d, layers] = words;
    if ((a == 0x43200000 || a == 0x42a00000) && b == 0x41880000 && c == 0x43200000 && d == c &&
        layers == 4)
        return State::Field; // PSS idle, including ordinary speech over the field
    if ((a == 0x43200000 || a == 0x42a00000) && b == 0x3f800000 && c == 0x43020000 &&
        d == 0x41a00000 && layers == 4)
        return State::Menu;
    if (words == std::array<u32, 5>{0x3f800000, 0x3f800000, 0x428c0000, 0x41a00000, 4})
        return State::Confirmation;
    if (a == 0x42ac0000 && b == 0x3f800000 && c == 0x41800000 && d == c)
        return State::Keyboard;
    if (layers != 3)
        return State::Unknown;
    if (a == 0x42e00000 && b == 0x3f800000 && !c && !d)
        return State::BattleIntro;
    if (a == 0 && b == 0x41880000 && c == 0x43000000 && !d)
        return State::BattleActions;
    if (a == 0x42a60000 && b == 0x3f800000 && !c && !d)
        return State::Moves;
    // The third and fourth fields vary while experience and result text animates.
    if (a == 0x3f800000 && b == 0x40400000)
        return State::Animation;
    if ((a == 0x43a4ffff && b == 0x3f48c8ca && !c && !d) ||
        (a == 0x42a60000 && b == 0x3ec8c8ca && c == 0x41e00000 && d == 0x43840000))
        return State::Party;
    if (a == 0xc2920000 && b == 0x3f800000 && c == 0x42200000 && d == 0x41a00000)
        return State::Pokedex;
    if (a == 0x42a60000 && b == 0x3ec8c8ca && c == 0x41800000 && d == 0x43a70000)
        return State::Bag; // Battle inventory pages
    if (!a && b == 0x3f800000 && c == 0x43c00000 && d == 0x41800000)
        return State::Options;
    if (b == 0x3f800000 && c == 0x43980000 && d == 0x41800000) {
        if (a == 0x42ba0000)
            return State::Trainer;
        if (a == 0x42c80000)
            return State::Bag;
        if (!a || a == 0x3f800000)
            return State::Pokedex;
    }
    return State::Unknown;
}

constexpr bool BagCategory(u32 x, u32 y) {
    // Category grid, Last Item and Back.
    return (x == 0xc3020000u && (y == 0x42b40000u || y == 0x40800000u)) ||
           (x == 0x41f00000u && (y == 0x42b40000u || y == 0x40a00000u)) ||
           ((x == 0xc20c0000u || x == 0x430c0000u) && y == 0xc2aa0000u);
}

// Only within a live battle. The menu cursor and list geometry are independent
// of the layer count and the first UI parameter used by the exact classifier.
constexpr State BattleList(const std::array<u32, 5>& words, u32 x, u32 y) {
    const bool list = words[1] == 0x3ec8c8ca;
    if ((list && words[2] == 0x41e00000 && words[3] == 0x43840000) ||
        (x == 0xc3050000 && y == 0x42c60000))
        return State::Party;
    if ((list && words[2] == 0x41800000 && words[3] == 0x43a70000) ||
        (x == 0xc2a00000 && y == 0x42c80000) || BagCategory(x, y))
        return State::Bag;
    return State::Unknown;
}

struct Detector {
    const Profile* profile = nullptr;
    State current = State::Unknown;
    State pending = State::Unknown;
    unsigned stable = 0;
    unsigned responsive_frames = 0;

    bool ShouldSample(bool regular) {
        if (menu_input.load() && menu_input.exchange(false))
            responsive_frames = 36;
        if (!responsive_frames)
            return regular;
        --responsive_frames;
        return true;
    }

    u32 battle{};

    static constexpr bool HeapPointer(u32 address) {
        return !(address & 3) && address >= 0x08000000 && address < 0x08dff000;
    }

    // Y build above: heap directory -> battle heap -> first allocation.
    // Both battler lists point back to this context. Never retain a guest pointer
    // for a later read, even when the allocator reuses a previous battle's address.
    template <typename Read>
    static u32 BattleContext(Read& read) {
        const u32 owner = read(0x08000140).value_or(0);
        if (!HeapPointer(owner))
            return 0;
        const u32 block = read(owner + 0x50).value_or(0);
        if (!HeapPointer(block))
            return 0;
        const u32 context = block + 0x30;
        if (read(context) != owner || read(context + 0x88) != context ||
            read(context + 0x428) != context)
            return 0;
        return context;
    }

    // Resolve the player slot independently in each list. The two records
    // must agree before publishing ID, remaining PP and capacity.
    template <typename Read>
    bool ReadMoves(Read& read, u32 context) {
        if (!context)
            return false;
        const u32 player = read(context + 0x10c).value_or(0);
        const u32 mirror = read(context + 0x4ac).value_or(0);
        if (!HeapPointer(player) || !HeapPointer(mirror) || player == mirror)
            return false;
        std::array<u32, 4> result{};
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
            const auto value = record(player + 0x116 + i * 14);
            if (!value || value != record(mirror + 0x116 + i * 14))
                return false;
            const u32 id = *value & 65535, pp = (*value >> 16) & 255, max_pp = *value >> 24;
            if (*value && (!id || id > last_move || !max_pp || max_pp > 64 || pp > max_pp))
                return false;
            result[i] = *value;
        }
        if (!result[0])
            return false;
        for (unsigned i = 0; i < result.size(); ++i)
            if (move_slots[i].load() != result[i])
                move_slots[i] = result[i];
        return true;
    }

    // Only replace the observed six-entry arrangement. The allocation moves
    // when a submenu returns. Other counts and invalid pointers use original UI.
    template <typename Read>
    bool SixCommands(Read& read) const {
        const auto valid = [](u32 address) {
            return !(address & 3) && address >= 0x08000000 && address < 0x08dfff00;
        };
        const auto owner = read(0x824cadc).value_or(0);
        if (!valid(owner))
            return false;
        const auto list = read(owner + 0x6c).value_or(0);
        if (!valid(list) || read(list + 16).value_or(0) != 6)
            return false;
        const auto cursor = read(list + 20).value_or(~0u);
        return (cursor & 255) < 6 && ((cursor >> 8) & 255) < 6 && (cursor >> 16) == 0x300 &&
               read(list + 24).value_or(0) == ~0u;
    }

    // Sample every third VBlank. A manual toggle lasts until
    // the next stable scene change, even when the same scene is sampled again.
    template <typename Read>
    bool Tick(Read read, bool regular = true) {
        if (!profile)
            return false;
        std::array<u32, 5> words{};
        for (std::size_t i = 0; i < words.size(); ++i) {
            const auto value = read(profile->addresses[i]);
            if (!value) {
                words = {};
                break;
            }
            words[i] = *value;
        }
        State next = Classify(words);
        if (next == State::Menu && SixCommands(read))
            next = State::NativeMenu;
        const u32 context = BattleContext(read);
        const bool changed_battle = context != battle;
        if (changed_battle) {
            battle = context;
            stable = 0;
            for (auto& slot : move_slots)
                slot = 0;
            if (current == State::BattleActions || current == State::Moves) {
                current = pending = State::Unknown;
                focus = 0;
                return true;
            }
        }

        if (next == State::BattleActions || next == State::Moves ||
            (context && next == State::Unknown)) {
            const auto x = read(0x623890);
            const auto y = read(0x6238a0);
            // Reacquire from the live cursor even if the layer count or UI
            // parameters differ. Do not infer battle controls from a heap alone.
            if (context && next == State::Unknown && x && y) {
                if ((*x == 0x421c0000 && *y == 0x41400000) ||
                    (*x == 0xc3000000 && *y == 0xc28c0000) ||
                    (*x == 0x43000000 && *y == 0xc28a0000) ||
                    (!*x && *y == 0xc2a40000)) {
                    next = State::BattleActions;
                } else if ((*x == 0xc2be0000 || *x == 0x42be0000) &&
                           (*y == 0x42860000 || *y == 0x40e00000)) {
                    next = State::Moves;
                } else {
                    next = BattleList(words, *x, *y);
                }
            }
            if ((next == State::BattleActions || next == State::Moves) &&
                (!x || !y || (!*x && !*y))) {
                // Fight removes the command cursor for about 250 ms before
                // the move grid arrives. Longer gaps include the Run refusal.
                next = next == State::BattleActions ? State::CommandGap : State::Animation;
            } else if (next == State::Moves) {
                // Bag categories share the move layout signature.
                // The cursor exits to (-125,155) after a confirmed move.
                if (*x == 0xc2fa0000u && *y == 0x431b0000u) {
                    next = State::Animation;
                } else if ((*x != 0xc2be0000u && *x != 0x42be0000u) ||
                           (*y != 0x42860000u && *y != 0x40e00000u)) {
                    next = context ? BattleList(words, *x, *y)
                                   : (BagCategory(*x, *y) ? State::Bag : State::Unknown);
                } else if (!ReadMoves(read, context)) {
                    // Keep the original move grid usable when data is unavailable.
                    next = State::Menu;
                }
            }
        }
        // Resolve both inventory pages and the category grid before debouncing.
        // The live battle context also covers forced switches without a button press.
        if (context && next == State::Bag)
            next = State::BattleBag;
        if (context && next == State::Party)
            next = State::BattleParty;
        if (pending != next) {
            pending = next;
            stable = 0;
        }
        // Extra samples accelerate verified UI transitions only. Keep the
        // original fade, command-gap and ambiguous menu debounce in real time.
        if (!regular && (next == State::Unknown || next == State::CommandGap ||
                         next == State::Menu))
            return false;
        // Ignore short gaps during fades and the transient move graphics
        // the game draws when entering and leaving the action menu.
        const bool bag = next == State::Bag || next == State::BattleBag;
        const unsigned threshold = next == State::Field        ? 5
                                   : next == State::Menu       ? 5
                                   : next == State::CommandGap ? 9
                                   : next == State::Unknown    ? 7
                                   : bag                       ? 6
                                   : next == State::Moves      ? 3
                                                               : 2;
        if (current == next || ++stable < threshold)
            return false;
        focus = 0;
        current = next;
        return true;
    }
};

inline Detector detector;
inline Navigation navigation;

inline void ClearPresentation() {
    original = Original::Overlay;
    panel = Panel::Full;
    displayed = Panel::Full;
    focus = 0;
    navigation = {};
    pressed_slot = -1;
    menu_input = false;
    for (auto& record : move_slots)
        record = 0;
}

inline u32 process_id{};
inline bool refresh{};
inline std::atomic_bool active{};
} // namespace Mono3DS
