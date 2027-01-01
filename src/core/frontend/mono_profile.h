// Mono3DS contributors, GPLv3 or later. See LICENSE.txt.
#pragma once

#include <array>
#include <atomic>
#include <optional>
#include <span>
#include <string_view>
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
    BattleParty,
    PauseSubmenu,
    OriginalMoves,
    OptionsWithHelp,
    Summary,
    Pockets,
    Inventory,
    Use,
    Team,
    MemberActions,
    RestoreItems, NextMember, FieldGrid, FieldOrder, FieldSwap, FieldTransfer, FieldCommands, FieldItems, FieldSource, SummaryCard, ItemDialog, QuantityDialog, ConfirmDialog, FieldBag, FieldReceipt
};

enum class Original { Overlay, Primary, Both, BattleOverlay, Centered, Keyboard, AboveHelp, Badges };
inline std::atomic<Original> original{Original::Overlay};

constexpr Original Presentation(State state) {
    switch (state) {
    case State::Summary:
        return Original::Both;
    case State::OptionsWithHelp:
        return Original::AboveHelp;
    case State::BattleBag:
    case State::BattleParty:
    case State::OriginalMoves:
    case State::NextMember:
    case State::RestoreItems:
    case State::MemberActions:
    case State::Pockets:
    case State::Inventory:
    case State::Use:
    case State::Team:
        return Original::BattleOverlay;
    case State::FieldReceipt:
    case State::FieldBag:
    case State::FieldSource:
    case State::ItemDialog:
    case State::QuantityDialog:
    case State::ConfirmDialog:
    case State::SummaryCard:
    case State::FieldGrid:
    case State::FieldOrder:
    case State::FieldSwap:
    case State::FieldTransfer:
    case State::FieldCommands:
    case State::FieldItems:
    case State::PauseSubmenu:
    case State::Party:
    case State::Bag:
    case State::Confirmation:
    case State::Options:
    case State::Pokedex:
        return Original::Centered;
    case State::Trainer:
        return Original::Badges;
    case State::Keyboard:
        return Original::Keyboard;
    default:
        return Original::Overlay;
    }
}

constexpr bool ShowTouch(State state) {
    // Boot, loading and unmatched screens always start unobstructed.
    switch (state) {
    case State::BattleActions:
    case State::Moves:
    case State::OriginalMoves:
    case State::OptionsWithHelp:
    case State::Summary:
    case State::NativeMenu:
    case State::NextMember:
    case State::RestoreItems:
    case State::MemberActions:
    case State::Pockets:
    case State::Inventory:
    case State::Use:
    case State::Team:
    case State::FieldReceipt:
    case State::FieldBag:
    case State::FieldSource:
    case State::ItemDialog:
    case State::QuantityDialog:
    case State::ConfirmDialog:
    case State::SummaryCard:
    case State::FieldGrid:
    case State::FieldOrder:
    case State::FieldSwap:
    case State::FieldTransfer:
    case State::FieldCommands:
    case State::FieldItems:
    case State::PauseSubmenu:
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
enum class Interface { Kalos, Hoenn };

struct Profile {
    u64 title;
    u32 text_size;
    u64 text_id;
    std::array<u32, 5> addresses;
    u32 cursor;
    u32 max_move;
    Interface ui;
};

inline constexpr Profile pokemon_y{0x0004000000055E00ULL,
                                   0x43bedc,
                                   0x44aaed65f8bc70c9ULL,
                                   {0x623900, 0x623700, 0x623ae4, 0x623b04, 0x5d111c},
                                   0x623890, 617, Interface::Kalos};
inline constexpr Profile alpha_sapphire{0x000400000011C500ULL,
                                        0x4795fc,
                                        0x0f6e39f8e8aa1b4fULL,
                                        {0x66f5f0, 0x66f3f0, 0x66f7d4, 0x66f7f4, 0x617434},
                                        0x66f580, 621, Interface::Hoenn};

constexpr const Profile* FindProfile(u64 title) {
    for (auto* candidate : {&pokemon_y, &alpha_sapphire})
        if (candidate->title == title)
            return candidate;
    return nullptr;
}

// FNV-1a build identifier, computed once on load. No game bytes are stored.
inline u64 TextId(std::span<const u8> code) {
    u64 id = 14695981039346656037ULL;
    for (const auto byte : code)
        id = (id ^ byte) * 1099511628211ULL;
    return id;
}

// Guest UI parameters sampled in the English opening sequence, Aquacorde Town
// and Shauna battle. Match combinations: individual values recur across menus.
constexpr State ClassifyY(const std::array<u32, 5>& words) {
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
    // Kalos summary needs the upper stats and the touch move list together.
    if (a == 0x41400000 && b == 0x41880000 && c == 0x43c80000 && d == 0x40800000)
        return State::Summary;
    // Registration's Yes/No page shares the Dex layout. Keep the question
    // below the controls, including while the original cursor moves.
    if (a == 0x3f800000 && b == a && c == 0x43980000 && d == 0x41800000)
        return State::OptionsWithHelp;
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
        if (!a)
            return State::Pokedex;
    }
    return State::Unknown;
}

// Alpha Sapphire's field Bag shares Y's Pokedex parameters. Battle commands
// use the live cursor below, since the move grid and Bag categories coincide.
constexpr State ClassifySapphire(const std::array<u32, 5>& words) {
    const auto [a, b, c, d, layers] = words;
    if (layers == 4 && b == 0x3f800000) {
        if (a == 0xc3aa8000 && c == 0x43070000 && d == 0x41c80000)
            return State::Field; // Route 102 DexNav
        // Route 102 returns one ULP below 137 after saving.
        if ((a == 0x43090000 || a == 0x4308ffff) && c == 0x43860000 && d == 0x42000000)
            return State::Field;
        if (a == 0xc2d20000 && c == 0x43020000 && d == 0x41a00000)
            return State::Menu;
    }
    if (layers != 3)
        return State::Unknown;
    // AreaNav Options keeps its explanation on the lower quarter of the top LCD.
    if (a == 0x431b0000 && b == 0x3f800000 && c == 0x43c00000 && d == 0x41800000)
        return State::OptionsWithHelp;
    // Base stats and Check Moves, including restoration without a CRO load event.
    if (a == 0x43480000 &&
        ((b == 0x40400000 && c == 0x40e8f5c2 && d == 0x40200000) ||
         (b == 0x3f800000 && c == 0x43840000 && d == 0x41800000)))
        return State::Summary;
    if (a == 0x3f800000 && b == 0x3f800000 && c == 0x43980000 && d == 0x41800000)
        return State::Bag;
    if (a == 0x43a4ffff && b == 0x3f48c8ca && !c && !d)
        return State::Party;
    if (a == 0x3f800000 && b == 0x40400000)
        return State::Animation;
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

// Hoenn's starter picker matches the field Bag signature. The original
// input modules own their controls until unload, including nested text entry.
inline std::atomic_bool text_input{}, starter_picker{};
inline constexpr unsigned ReportPage = 4u;
inline constexpr unsigned StatusPage = 8u;
inline constexpr unsigned MailPage = 16u, TrainerPage = 32u, ConfigPage = 64u, MapPage = 128u, DexPage = 256u;
inline std::atomic_uint hoenn_pages{}, kalos_pages{};

static_assert(ClassifySapphire({0x4308ffff, 0x3f800000, 0x43860000, 0x42000000, 4}) == State::Field);

struct Detector {
    bool report_open{};
    u64 field_order{};
    unsigned summary_attempts{};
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

    // Both verified builds: heap directory -> battle heap -> first allocation.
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
        // The two battle orders swap on switch. Party order stays fixed.
        const u32 player = read(context + 0x8c).value_or(0);
        const u32 mirror = read(context + 0x42c).value_or(0);
        if (!HeapPointer(player) || !HeapPointer(mirror) || player == mirror)
            return false;
        const auto count = read(context + 0xa4).value_or(0);
        if (!count || count > 6 || read(context + 0x444) != count)
            return false;
        for (u32 i = 0; i < count; ++i) {
            if (read(context + 0x10c + i * 4) == player &&
                read(context + 0x4ac + i * 4) == mirror)
                return PublishMoves(read, player + 0x116, mirror + 0x116, profile->max_move);
        }
        return false;
    }

    // Battle Bag owns one counted list per category. Render only unambiguous
    // single-item pages. Sorting and eligibility stay with the original UI.
    template <typename Read>
    State ItemPage(Read& read, bool hoenn, bool use) {
        const auto heap = read(0x080001f8).value_or(0);
        if (!HeapPointer(heap) || read(heap + 0x38) != 0x45585048u)
            return State::BattleBag;
        const auto page = read(heap + 0x54).value_or(0);
        if (!HeapPointer(page) || read(page) != 0x5544u || read(page + 4) != 0x330u ||
            read(page + 0x30) != (hoenn ? 0x7d8ebcu : 0x780608u) ||
            read(page + 0x110) != (use ? 1u : 2u))
            return State::BattleBag;
        const auto pocket = read(page + 0x104);
        if (pocket != 0u && pocket != 2u)
            return State::BattleBag;
        const u32 list = page + (*pocket ? 0x230 : 0x128);
        const u32 id = *pocket ? 4 : 17;
        const auto record = read(list + 4).value_or(0);
        if (read(list) != 1u || (record & 65535) != id || !(record >> 16) ||
            (record >> 16) > 999 || (use && read(page + 0x114) != id))
            return State::BattleBag;
        if (item_record != record)
            item_record = record;
        return use ? State::Use : State::Inventory;
    }

    template <typename Read>
    bool ReadTeam(Read& read, u32 context, bool hoenn) {
        const auto count = read(context + 0xa4).value_or(0);
        const u32 heap = read(0x08000158).value_or(0);
        if (!HeapPointer(heap) || read(heap + 0x38) != 0x45585048u ||
            !count || count > 6 || read(context + 0x444) != count)
            return false;
        // The HUD strings are in original party order. The two battler
        // arrays are in current switch order. Resolve the permutation first.
        const auto head = heap + (hoenn ? 0x368 : 0x364);
        if (read(head - 4) != count + 2)
            return false; // No doubles, multi battles or unfamiliar rosters.
        auto link = read(head).value_or(0);
        std::array<Member, 6> rows{};
        std::array<unsigned, 6> order{};
        unsigned seen = 0;
        for (unsigned i = 0; i < count; ++i) {
            const auto p = read(context + 0x8c + i * 4).value_or(0);
            const auto m = read(context + 0x42c + i * 4).value_or(0);
            if (!HeapPointer(p) || !HeapPointer(m) || p == m || !HeapPointer(link) ||
                link < 0x08000018 || link == head)
                return false;
            const auto info = read(p + 12).value_or(0);
            const auto hp = read(p + 16);
            const auto tag = read(p + 24).value_or(0);
            const auto slot = (tag >> 8) & 255;
            if (!hp || !info || !(info >> 16) || (*hp & 65535) > (info >> 16) ||
                !(tag & 255) || (tag & 255) > 100 || slot >= count || (seen & (1u << slot)) ||
                read(context + 0x10c + slot * 4) != p || read(context + 0x4ac + slot * 4) != m ||
                read(m + 12) != info || read(m + 16) != hp || read(m + 24) != tag)
                return false;
            seen |= 1u << slot;
            order[i] = slot;
            rows[i].hp = static_cast<u16>(*hp);
            rows[i].max_hp = static_cast<u16>(info >> 16);
            rows[i].level = static_cast<u8>(tag);
            const auto label = read(link - 24).value_or(0);
            if (!HeapPointer(label) || read(label) != (hoenn ? 0x5de1ccu : 0x598570u))
                return false;
            auto str = read(label + 4).value_or(0);
            const auto len = read(label + 8).value_or(0) >> 16;
            if (!HeapPointer(str) || !len || len > 13)
                return false;
            for (unsigned j = 0; j < len; ++j) {
                const u16 c = static_cast<u16>(read(str + (j / 2) * 4).value_or(0) >> (16 * (j % 2)));
                if (j + 1 == len && (c == 0x2640 || c == 0x2642))
                    break;
                if (j >= 12 || !((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                                 c == ' ' || c == '-' || c == 0xe9 || c == '!'))
                    return false;
                rows[i].name[j] = static_cast<char>(c);
            }
            link = read(link).value_or(0);
        }
        for (unsigned i = 0; i < count; ++i) {
            const auto slot = order[i];
            if (slot >= count || !rows[slot].name[0])
                return false;
            team[i] = rows[i];
            team[i].name = rows[slot].name;
        }
        team_count = static_cast<int>(count);
        return true;
    }

    // Resolve the current Hoenn modal from its owning heap, active widgets
    // and visible English command labels. The game owns all mutations.
    template <typename Read>
    State FieldPrompt(Read& read, bool saving, bool counting, bool listing = false, bool empty_only = false) {
        constexpr auto fallback = State::PauseSubmenu;
        const bool kalos = profile->ui == Interface::Kalos;
        const auto owner = read(saving ? 0x080002e0 : 0x080000b0).value_or(0);
        if (!HeapPointer(owner) || read(owner + 56) != 0x45585048u)
            return fallback;
        const auto base = saving ? owner : read(owner + 72).value_or(0) - 56;
        if (!HeapPointer(base) || read(base + 56) != 0x45585048u ||
            (!saving && read(base + 4) != (kalos ? 0xcau : 0xccu)))
            return fallback;
        auto text = [&](u32 box, auto& dest) {
            const auto addr = read(box + 212).value_or(0);
            const auto len = read(box + 248).value_or(0) >> 16;
            if (!HeapPointer(addr) || read(box) != (kalos ? 0x596148u : 0x5dbe58u) || !len || len >= dest.size())
                return false;
            for (unsigned j = 0; j < len; ++j) {
                const u16 ch = static_cast<u16>(read(addr + j/2*4).value_or(0) >> (16*(j%2)));
                if (ch == 0x2019) { dest[j] = '\''; continue; }
                if (ch != 10 && (ch < 32 || (ch > 126 && ch != 233))) return false;
                dest[j] = static_cast<char>(ch);
            }
            return true;
        };
        if (counting && !saving && !listing) {
            // The Bag keeps the previous receipt text even while choosing another
            // target. Both line owners and the hidden picker must agree.
            const u32 box = base + (kalos ? 0xbb9ec : 0xc5218);
            const u32 panel_type = kalos ? 0x596028u : 0x5dbd38u;
            const u32 parent = read(box + 12).value_or(0);
            const u32 picker = read(box + 0xa164 + 12).value_or(0);
            if (HeapPointer(parent) && HeapPointer(picker) && read(parent) == panel_type &&
                read(picker) == panel_type && read(box + 0x4eb8 + 12) == parent &&
                (read(parent + 180).value_or(0) & 0x1000000u) &&
                !(read(picker + 180).value_or(~0u) & 0x1000000u)) {
                ResultNotice result{};
                if (text(box, result.first) && text(box + 0x4eb8, result.second)) {
                    const std::string_view a(result.first.data()), b(result.second.data());
                    if (b.ends_with('.') &&
                        ((a == "The Pok\351mon is now holding" && b.starts_with("the ")) ||
                         (a.ends_with("'s HP was restored") && b.starts_with("by ") &&
                          (b.ends_with(" points.") || b.ends_with(" point."))))) {
                        if (notice != result) {
                            notice = result;
                            ++dialog_revision;
                        }
                        return State::FieldReceipt;
                    }
                }
            }
        }
        if (listing) {
            // A closed command sheet can leave its strings (and old pocket rows)
            // behind. Only expose rows owned by the live list and selected widget.
            const auto list = read(base + 0x124).value_or(0);
            if (!HeapPointer(list) || read(list) != base || read(list + 12) != 9u ||
                read(base + 0x130) != 0u || read(base + 0x134) != 0u)
                return fallback;
            const auto n = read(list + 16).value_or(7);
            const auto selected = read(list + 24).value_or(7);
            auto tab = read(base + 0x170).value_or(255) & 255;
            // Returning from a Kalos key item can reset the tab index without
            // changing either the visible header or the selected item list.
            if (kalos && !tab && n) {
                std::array<char, 16> heading{};
                if (text(base + 0x4bc9c, heading) && std::string_view(heading.data()) == "KEY ITEMS")
                    tab = 4;
            }
            if ((empty_only && n) || tab > 4 || n > bag_rows.size() || read(list + 20) != n ||
                read(list + 28) != 0u || (n ? selected >= n : selected != 0))
                return fallback;
            decltype(bag_rows) rows{};
            for (unsigned i = 0; i < n; ++i)
                if (!text(base + (kalos ? 0x74228 : 0x7d664) + i * 0x2c44, rows[i].name))
                    return fallback;
            if (n) {
                const auto item = read(base + 0x110).value_or(0);
                if (!HeapPointer(item)) return fallback;
                const auto value = read(item + 16).value_or(0);
                const auto stock = value >> 16;
                std::array<char, 25> title{};
                if (!(value & 65535) || !stock || stock > 999 ||
                    !text(base + (kalos ? 0x4f220 : 0x540f8), title) || title != rows[selected].name)
                    return fallback;
                rows[selected].record = stock << 10;
            }
            if (bag_rows != rows || bag_pocket != tab || bag_cursor != int(selected) || bag_count != int(n)) {
                bag_rows = rows;
                bag_pocket = tab;
                bag_cursor = int(selected);
                bag_count = int(n);
                ++bag_revision;
            }
            return State::FieldBag;
        }
        // Action sheets are rebuilt after item targeting. Each command owns
        // one string and one label allocation at the end of this scene heap.
        u32 labels = 0, count = 0;
        if (!saving && !counting) {
            auto tail = read(base + 0x68).value_or(0);
            for (unsigned step = 0; step <= 9 && HeapPointer(tail); ++step) {
                // EXPHeap records the allocation direction in bit 31. The
                // command table can sit at the opposite end from its strings.
                if ((read(tail).value_or(0) & 0x7fffffffu) != 0x5544u) break;
                const auto table = tail + 48;
                if (read(tail + 4) == 0x5cu && read(table) == (kalos ? 0x5970e0u : 0x5dce74u)) {
                    count = read(table + 36).value_or(0);
                    labels = read(table + 32).value_or(0);
                    break;
                }
                tail = read(tail + 8).value_or(0);
            }
            if (!HeapPointer(labels) || count < 2 || count > 4)
                return fallback;
        }
        // Report text moves by three words on re-entry. Require its self-pointer,
        // complete question and both associated command labels.
        const u32 first_question = kalos ? 0x7010u : 0x71dcu;
        const u32 question_offset = saving && read(base + first_question - 60) == base + first_question
                                        ? first_question : first_question + 12;
        auto command = [&](unsigned i, std::string_view expected) {
            if (saving) {
                std::array<char, 16> caption{};
                return text(base + question_offset + 0xeac + i * 0x2af8, caption) && expected == caption.data();
            }
            if (i >= count) return false;
            const auto box = read(labels + 28*i + 20).value_or(0);
            if (!HeapPointer(box) || read(box) != (kalos ? 0x598570u : 0x5de1ccu) ||
                (read(box + 8).value_or(0) >> 16) != expected.size())
                return false;
            const auto str = read(box + 4).value_or(0);
            if (!HeapPointer(str)) return false;
            for (unsigned j = 0; j < expected.size(); ++j)
                if (static_cast<u16>(read(str + j/2*4).value_or(0) >> (16*(j%2))) != expected[j])
                    return false;
            return true;
        };
        FieldDialog dialog{};
        State kind = State::ConfirmDialog;
        if (saving) {
            const std::string_view question = kalos ? "Would you like to save your adventure so far?"
                                                    : "Would you like to save the game?";
            if (read(base + question_offset - 60) != base + question_offset)
                return fallback;
            for (unsigned i = 0; i < question.size(); i += 2)
                if (read(base + question_offset + 2*i) != (u32(question[i]) | (u32(i + 1 < question.size() ? question[i+1] : 0) << 16)))
                    return fallback;
            if (!command(0, "YES") || !command(1, "NO")) return fallback;
            dialog.saving = true;
        } else {
            const auto entry = read(base + 0x15c).value_or(0);
            const auto amount = read(base + 0x160).value_or(0);
            dialog.available = entry >> 16;
            if (!(entry & 65535) || !dialog.available || dialog.available > 999)
                return fallback;
            std::array<char, 68> message{};
            if (!text(base + (kalos ? 0xcadfc : 0xd4628), message)) return fallback;
            std::string_view subject(message.data());
            if (counting) {
                constexpr std::string_view prefix = "Throw away how many\n";
                if (!subject.starts_with(prefix) || !subject.ends_with("?") ||
                    !amount || amount > dialog.available)
                    return fallback;
                subject.remove_prefix(prefix.size());
                subject.remove_suffix(1);
                std::array<char, 4> digits{};
                if (!text(base + (kalos ? 0xb8fd8 : 0xc2804), digits)) return fallback;
                unsigned shown = 0;
                for (char ch : digits) {
                    if (!ch) break;
                    if (ch < '0' || ch > '9') return fallback;
                    shown = 10 * shown + ch - '0';
                }
                if (shown != amount) return fallback;
                dialog.quantity = amount;
                kind = State::QuantityDialog;
            } else if (kalos && count == 2 && command(0, "GIVE") && command(1, "CANCEL") &&
                       subject.starts_with("Do what with the ") && subject.ends_with("?")) {
                constexpr auto prefix_size = std::string_view("Do what with the ").size();
                subject.remove_prefix(prefix_size);
                subject.remove_suffix(1);
                const auto split = subject.find("\non ");
                if (!split || split == subject.npos || split + 4 >= subject.size()) return fallback;
                message[prefix_size + split] = ' ';
                dialog.giving = true;
            } else if (subject.ends_with(" selected.")) {
                subject.remove_suffix(10);
                const unsigned first = command(0, "USE") ? 1 : 0;
                if (kalos && count == 3 && first && command(2, "CANCEL") &&
                    (command(1, "REGISTER") || command(1, "DESELECT")))
                    dialog.registration = command(1, "REGISTER") ? 1 : 2;
                else if (count != first + 3 || !command(first, "GIVE") || !command(first+1, "DISCARD") ||
                    !command(first+2, "CANCEL"))
                    return fallback;
                dialog.can_use = first != 0 && !dialog.registration;
                kind = State::ItemDialog;
            } else {
                constexpr std::string_view prefix = "Is it OK to throw away\n";
                if (count != 2 || !subject.starts_with(prefix) || !subject.ends_with("?") ||
                    !command(0, "YES") || !command(1, "NO"))
                    return fallback;
                subject.remove_prefix(prefix.size());
                subject.remove_suffix(1);
            }
            if (subject.empty() || subject.size() >= dialog.subject.size()) return fallback;
            std::copy(subject.begin(), subject.end(), dialog.subject.begin());
        }
        if (field_dialog != dialog) {
            field_dialog = dialog;
            dialog_has_use = dialog.can_use;
            dialog_give = dialog.giving;
            ++dialog_revision;
        }
        return kind;
    }

    // Kalos battle Summary owns a linked tree in the linear UI heap.
    // Decode displayed fields on entry only. Do not infer which member is
    // being inspected from the party button (paging can change it).
    template <typename Read>
    bool ReadKalosSummary(Read& read, u32 context) {
        const auto heap = read(0x080001d0).value_or(0);
        if (heap < 0x14000000 || heap >= 0x17f00000 || (heap & 3) ||
            read(heap + 0x38) != 0x45585048u)
            return false;
        const auto root = heap + 0x2f36c;
        if (read(root) != 0x595f24u)
            return false;
        auto node = heap + 0x315f4;
        SummaryData data{};
        for (unsigned i = 0; i <= 30; ++i) {
            if (node < heap || node >= heap + 0x120000 || (node & 3) || read(node + 12) != root)
                return false;
            const auto label = [&](auto& dest) {
                if (read(node) != 0x596148u)
                    return false;
                const auto addr = read(node + 212).value_or(0);
                const auto len = read(node + 248).value_or(0) >> 16;
                if (addr < heap || addr >= heap + 0x120000 || (addr & 3) || !len || len >= dest.size())
                    return false;
                for (unsigned j = 0; j < len; ++j) {
                    const u16 ch = static_cast<u16>(read(addr + 4*(j/2)).value_or(0) >> (16*(j%2)));
                    if (ch < 32 || (ch > 126 && ch != 233))
                        return false;
                    dest[j] = static_cast<char>(ch);
                }
                return true;
            };
            if (i == 18 || i == 28 || i == 30) {
                if (!label(i == 18 ? data.nickname : i == 28 ? data.ability : data.item))
                    return false;
            } else if (i == 2 || i == 3 || i == 25 || (i >= 5 && i <= 13 && i % 2)) {
                std::array<char, 5> digits{};
                if (!label(digits))
                    return false;
                unsigned value = 0;
                for (char ch : digits) {
                    if (!ch) break;
                    if (ch == ' ' && !value) continue;
                    if (ch < '0' || ch > '9') return false;
                    value = value * 10 + ch - '0';
                }
                if (i == 2) data.hp = value;
                else if (i == 3) data.max_hp = value;
                else if (i == 25) data.level = value;
                else data.stats[(i-5)/2] = value;
            }
            node = read(node + 4).value_or(0) - 4;
        }
        if (!ReadTeam(read, context, false))
            return false;
        int match = -1;
        for (int i = 0; i < team_count; ++i) {
            if (std::string_view(team[i].name.data()) != data.nickname.data() ||
                team[i].hp != data.hp || team[i].max_hp != data.max_hp || team[i].level != data.level)
                continue;
            if (match >= 0) return false;
            match = i;
        }
        if (match < 0)
            return false;
        const auto first = read(context + 0x8c + 4 * match).value_or(0);
        const auto second = read(context + 0x42c + 4 * match).value_or(0);
        std::array<u32, 4> summary_records{};
        if (!HeapPointer(first) || !HeapPointer(second) ||
            !ReadMovePairs(read, first + 0x116, second + 0x116, profile->max_move, summary_records))
            return false;
        for (unsigned i = 0; i < 4; ++i) {
            data.ids[i] = summary_records[i] & 65535;
            data.pp[i] = (summary_records[i] >> 16) & 255;
            data.max_pp[i] = summary_records[i] >> 24;
        }
        summary_data = data;
        summary_details = false;
        ++summary_revision;
        return true;
    }

    template <typename Read>
    bool ReadSummary(Read& read) {
        const auto child = [&](u32 base, u32 offset) {
            if (!HeapPointer(base))
                return 0u;
            const auto address = read(base + offset).value_or(0);
            return HeapPointer(address) ? address : 0u;
        };
        // DllStatus uses the same stats, journal and move row layout in
        // both field profiles. Kalos omits one pane before the identity page.
        const bool kalos = profile->ui == Interface::Kalos;
        const u32 text_widget = kalos ? 0x596148u : 0x5dbe58u;
        const auto owner = child(0x08000000, kalos ? 0x358 : 0x368);
        const auto first = child(owner, 80);
        const auto root = child(first, 12);
        const auto manager = child(root, 48 + 96);
        if (!manager || read(manager) != (kalos ? 0x597d48u : 0x5dda18u))
            return false;
        const auto group = child(child(manager, 188), 0);
        if (!group)
            return false;
        const auto fields = [&](u32 offset) {
            const auto pane = child(group, offset);
            return child(pane, 0xc8);
        };
        const auto stats = fields(4), identity = fields(kalos ? 20 : 28), moves = fields(kalos ? 28 : 36);
        if (!stats || !identity || !moves)
            return false;
        const auto label = [&](u32 address, auto& dest) {
            const auto box = child(address, 0);
            if (!box || read(box) != text_widget)
                return false;
            const auto len = read(box + 248).value_or(0) >> 16;
            const auto str = child(box, 212);
            if (!str || !len || len >= dest.size())
                return false;
            for (unsigned j = 0; j < len; ++j) {
                const u16 c = static_cast<u16>(read(str + j / 2 * 4).value_or(0) >> (16 * (j % 2)));
                if (c < 32 || (c > 126 && c != 233))
                    return false;
                dest[j] = static_cast<char>(c);
            }
            return true;
        };
        const auto number = [&](u32 address) {
            std::array<char, 4> digits{};
            if (!label(address, digits))
                return 1000u;
            unsigned value = 0;
            for (char c : digits) {
                if (!c) break;
                if (c < '0' || c > '9') return 1000u;
                value = value * 10 + c - '0';
            }
            return value;
        };
        SummaryData data{};
        if (!label(identity, data.nickname) || !label(identity + 32, data.item) ||
            !label(stats + 112, data.species) || !label(stats + 152, data.ability))
            return false;
        // The journal is already populated when the first page opens.
        const auto journal = child(fields(12), 0);
        if (journal && read(journal) == text_widget) {
            const auto line = child(journal, 212);
            if (line && read(line) == 0x0061004eu && read(line+4) == 0x00750074u &&
                read(line+8) == 0x00650072u && read(line+12) == 0x0020003au &&
                read(line+16) == 0x00020010u && read(line+20) == 0x0002ff00u) {
                std::array<char, 16> nature{};
                for (unsigned i = 0; i < nature.size(); ++i) {
                    const auto ch = (read(line + 24 + 4*(i/2)).value_or(0) >> (16*(i%2))) & 65535;
                    if (ch == 16 && i) { data.nature = nature; break; }
                    if (ch < 'A' || ch > 'z') break;
                    nature[i] = static_cast<char>(ch);
                }
            }
        }
        data.level = number(identity + 24);
        data.hp = number(stats + 16);
        data.max_hp = number(stats + 24);
        if (!data.level || data.level > 100 || data.hp > data.max_hp || !data.max_hp || data.max_hp > 999)
            return false;
        for (unsigned i = 0; i < 5; ++i) {
            data.stats[i] = number(stats + 40 + 16 * i);
            if (!data.stats[i] || data.stats[i] > 999)
                return false;
        }
        for (unsigned i = 0; i < 4; ++i) {
            const auto row = moves + 64 * i + (i ? 8 : 0);
            data.pp[i] = number(row + 24);
            data.max_pp[i] = number(row + 32);
            if (data.pp[i] > data.max_pp[i] || data.max_pp[i] > 64 ||
                (data.max_pp[i] && !label(row, data.moves[i])))
                return false;
        }
        if (!data.max_pp[0])
            return false;
        summary_data = data;
        ++summary_revision;
        return true;
    }

    // Generation VI field party. Resolve the scene-owned widget chain once on
    // entry. No scan of the party save, and no guest pointers in input code.
    template <typename Read>
    State FieldRoster(Read& read, bool actions) {
        constexpr auto fallback = State::PauseSubmenu;
        const auto ptr = [&](u32 address) {
            const auto value = read(address).value_or(0);
            return HeapPointer(value) ? value : 0u;
        };
        const bool kalos = profile->ui == Interface::Kalos;
        const auto owner = ptr(kalos ? 0x08000348u : 0x08000358u);
        if (!owner || read(owner + 56) != 0x45585048u)
            return fallback;
        const auto first = ptr(owner + 80);
        if (!first || read(first + 48) != (kalos ? 0x5987c0u : 0x5de41cu))
            return fallback;
        const auto root = ptr(first + 12) + 48;
        if (root == 48 || read(root) != (kalos ? 0x6b7bb4u : 0x705be4u))
            return fallback;
        auto node = ptr(root + 224);
        if (!node || read(node) != (kalos ? 0x5970e0u : 0x5dce74u))
            return fallback;
        node -= 48;
        for (unsigned i = 0; i < 8; ++i) {
            const auto following = ptr(node + 12);
            if (!following || read(following + 8) != node)
                return fallback;
            node = following;
        }
        const u32 host = node + 48;
        if (read(host) != (kalos ? 0x6b7b04u : 0x705b34u) || read(host + 8) != root || read(host + 28) != owner)
            return fallback;
        State kind = fallback;
        const u32 mode = read(host + 76).value_or(~0u);
        if (!actions && read(host + 72) == 0u) {
            // One byte per selected slot. The value describes the operation.
            u32 operation = mode;
            while (operation && !(operation & 255))
                operation >>= 8;
            if (operation == 1 && read(host + 80) == 0u)
                kind = State::FieldGrid;
            if (operation == 2 && read(host + 80) == 0x1000000u) {
                const auto prompt = ptr(host + 24);
                if (prompt && read(prompt) == (kalos ? 0x598570u : 0x5de1ccu)) {
                    const auto len = read(prompt + 8).value_or(0) >> 16;
                    if (len == 16) kind = State::FieldSource;
                    if (len == 19) kind = State::FieldOrder;
                }
            }
            if (operation == 3 && read(host + 80) == 0x1010000u)
                kind = State::FieldTransfer;
        } else if (actions && read(host + 72) == 1u) {
            const auto sheet = ptr(host + 52);
            if (!sheet)
                return fallback;
            const auto table = ptr(sheet + 20);
            if (!table || read(table) != (kalos ? 0x5970e0u : 0x5dce74u))
                return fallback;
            const auto count = read(table + 36).value_or(0);
            const auto labels = ptr(table + 32);
            if (!labels || (count != 4 && count != 5))
                return fallback;
            kind = count == 5 ? State::FieldCommands : State::FieldItems;
            if (current == kind)
                return kind;
            constexpr std::string_view commands[] = {"SUMMARY","RESTORE","ITEM","SWITCH","BACK"};
            constexpr std::string_view items[] = {"USE/GIVE","TAKE","MOVE","BACK"};
            for (unsigned i = 0; i < count; ++i) {
                const auto box = ptr(labels + i * 28 + 20);
                const auto expected = count == 5 ? commands[i] : items[i];
                if (!box || read(box) != (kalos ? 0x598570u : 0x5de1ccu) ||
                    (read(box + 8).value_or(0) >> 16) != expected.size())
                    return fallback;
                const auto text = ptr(box + 4);
                if (!text)
                    return fallback;
                for (unsigned j = 0; j < expected.size(); ++j)
                    if (static_cast<u16>(read(text + (j / 2) * 4).value_or(0) >> (16 * (j % 2))) != expected[j])
                        return fallback;
            }
            int slot = -1;
            for (int i = 0; i < 6; ++i)
                if (read(root + (count == 5 ? 12 : 20) + i * 36) == table)
                    slot = i;
            if (slot < 0)
                return fallback;
            member_slot = slot;
        }
        if (kind == fallback)
            return kind;
        // The slot map changes when the game moves existing party widgets.
        u64 order_key = 0;
        if (!actions) {
            const auto roster_model = ptr(host + 4);
            if (!roster_model)
                return fallback;
            order_key = (read(roster_model + 64).value_or(~0u) >> 24) |
                        (u64(read(roster_model + 68).value_or(~0u)) << 8) |
                        (u64(read(roster_model + 72).value_or(~0u) & 255) << 40);
            if (kind == State::FieldGrid) {
                // The roster resumes before the Take receipt closes. The guest
                // keeps its text, so check visibility independently of the buffer.
                const auto window = ptr(host + 68);
                const auto box = window ? ptr(window - 0x100) : 0u;
                const auto parent = box ? ptr(box + 12) : 0u;
                if (parent && read(box) == (kalos ? 0x596148u : 0x5dbe58u) &&
                    read(parent) == (kalos ? 0x596028u : 0x5dbd38u) &&
                    (read(parent + 180).value_or(0) & 0x1000000u)) {
                    ResultNotice result{};
                    unsigned line = 0, column = 0;
                    for (unsigned j = 0; j < 96; ++j) {
                        const auto word = read(host + 212 + j / 2 * 4);
                        if (!word) return fallback;
                        const u16 c = static_cast<u16>(*word >> (16 * (j % 2)));
                        if (!c) break;
                        if (c == '\n' && !line) {
                            ++line;
                            column = 0;
                            continue;
                        }
                        auto& dest = line ? result.second : result.first;
                        if (column + 1 >= dest.size() || c < 32 || (c > 126 && c != 233))
                            return fallback;
                        dest[column++] = static_cast<char>(c);
                    }
                    if (!std::string_view(result.first.data()).starts_with("Received ") ||
                        !std::string_view(result.second.data()).starts_with("from ") ||
                        !std::string_view(result.second.data()).ends_with('.'))
                        return fallback;
                    if (notice != result) {
                        notice = result;
                        ++dialog_revision;
                    }
                    return State::FieldReceipt;
                }
            }
            if (current == kind && field_order == order_key)
                return kind;
        }
        u32 path = host;
        for (u32 offset : {44u, 0u, 20u, 0u, 4u, 0xc8u}) {
            path = ptr(path + offset);
            if (!path)
                return fallback;
        }
        const auto text = [&](u32 address, auto& dest) {
            const auto box = ptr(address);
            if (!box || read(box) != (kalos ? 0x596148u : 0x5dbe58u))
                return false;
            const auto len = read(box + 0xf8).value_or(0) >> 16;
            const auto str = ptr(box + 0xd4);
            if (!str || !len || len >= dest.size())
                return false;
            for (unsigned j = 0; j < len; ++j) {
                const u16 c = static_cast<u16>(read(str + j / 2 * 4).value_or(0) >> (16 * (j % 2)));
                if (c < 32 || (c > 126 && c != 233))
                    return false;
                dest[j] = static_cast<char>(c);
            }
            return true;
        };
        const auto number = [&](u32 address) {
            std::array<char, 4> digits{};
            if (!text(address, digits))
                return 1000u;
            unsigned value = 0;
            for (auto c : digits) {
                if (!c) break;
                if (c < '0' || c > '9') return 1000u;
                value = value * 10 + c - '0';
            }
            return value;
        };
        std::array<Member, 6> rows{};
        int used = 0;
        for (int i = 0; i < 6; ++i) {
            const auto row = path + i * 52;
            const auto box = ptr(row + 4);
            if (!box || read(box) != (kalos ? 0x596148u : 0x5dbe58u))
                return fallback;
            // Unoccupied panes use a full-width numeric design placeholder.
            const auto name = ptr(box + 0xd4);
            if (name && read(name) == 0xff12ff11u)
                continue;
            auto& entry = rows[i];
            if (used != i || !text(row + 4, entry.name) ||
                !text(path + 0x388 + 16 * i + (i ? 8 : 0), entry.held))
                return fallback;
            // Take leaves the name allocated after the icon disappears.
            const auto icon = ptr(path + 0x180 + 8 * i);
            if (std::string_view(entry.held.data()) == "None" ||
                (icon && read(icon) == (kalos ? 0x5960bcu : 0x5dbdccu) &&
                 read(icon + 180) == 0x14ffffu))
                entry.held = {};
            auto level = number(row + 20);
            const auto hp = number(row + 28);
            const auto maximum = number(row + (i ? 44 : 36));
            // The status ribbon replaces the level on fainted Kalos rows.
            if (kalos && !hp && level == 999)
                level = 0;
            else if (!level || level > 100)
                return fallback;
            if (!maximum || maximum > 999 || hp > maximum)
                return fallback;
            entry.level = static_cast<u8>(level);
            entry.hp = static_cast<u16>(hp);
            entry.max_hp = static_cast<u16>(maximum);
            ++used;
        }
        if (!used || (actions && member_slot >= used))
            return fallback;
        if (actions)
            selected_has_item = rows[member_slot.load()].held[0] != 0;
        else {
            const auto by_widget = rows;
            unsigned seen = 0;
            for (int i = 0; i < used; ++i) {
                const auto index = (order_key >> (i * 8)) & 255;
                if (index >= static_cast<unsigned>(used) || (seen & (1u << index)))
                    return fallback;
                seen |= 1u << index;
                rows[i] = by_widget[index];
            }
            field_order = order_key;
        }
        team = rows;
        team_count = used;
        return kind;
    }

    // Reacquire the command list on each return. Sapphire's early menu has
    // six cells but bit 5 clear (empty lower right). Other layouts stay original.
    template <typename Read>
    bool KnownCommands(Read& read) const {
        const auto valid = [](u32 address) {
            return !(address & 3) && address >= 0x08000000 && address < 0x08dfff00;
        };
        const bool hoenn = profile->ui == Interface::Hoenn;
        const auto owner = read(hoenn ? 0x08000768 : 0x824cadc).value_or(0);
        if (!valid(owner) || (hoenn && owner < 0x08000160))
            return false;
        // Returning from Report can relocate the command owner link.
        u32 link_offset = 0x160;
        if (hoenn && read(owner - link_offset) != owner && owner >= 0x08000f48 &&
            read(owner - 0xf48) == owner)
            link_offset = 0xf48;
        const auto list = read(hoenn ? owner - link_offset + 64 : owner + 0x6c).value_or(0);
        if (!valid(list) || read(list + 16).value_or(0) != 6)
            return false;
        if (hoenn && (read(owner - link_offset) != owner || read(list) != owner))
            return false;
        const auto cursor = read(list + 20).value_or(~0u);
        const auto mask = read(list + 24).value_or(0);
        const unsigned rows = hoenn && mask == 0xffffffdfu ? 5 : 6;
        if ((rows == 6 && mask != ~0u) || (cursor & 255) >= rows ||
            ((cursor >> 8) & 255) >= rows || (cursor >> 16) != 0x300)
            return false;
        if (pause_rows != static_cast<int>(rows))
            pause_rows = rows;
        return true;
    }

    // Sample every third VBlank. A manual toggle lasts until
    // the next stable scene change, even when the same scene is sampled again.
    template <typename Read>
    bool Tick(Read read, bool regular = true) {
        if (!profile || text_input || starter_picker)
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
        const bool hoenn = profile->ui == Interface::Hoenn;
        State next = hoenn ? ClassifySapphire(words) : ClassifyY(words);
        if (next == State::Menu && KnownCommands(read))
            next = State::NativeMenu;
        // Still check for battle exit and every ambiguous or transitional state.
        const u32 context = !battle && next == State::Field ? 0 : BattleContext(read);
        const bool changed_battle = context != battle;
        if (changed_battle) {
            member_slot = -1;
            battle = context;
            stable = 0;
            for (auto& slot : move_slots)
                slot = 0;
            if (current == State::BattleActions || current == State::Moves ||
                current == State::OriginalMoves || current == State::Team ||
                current == State::Inventory || current == State::Use || current == State::RestoreItems ||
                current == State::NextMember || current == State::MemberActions || current == State::Pockets) {
                current = pending = State::Unknown;
                focus = 0;
                return true;
            }
        }

        // A forced switch can leave the previous animation header behind.
        // Only promote a live move cursor with matching paired records.
        if (context && hoenn && next == State::Animation && !words[2] && !words[3]) {
            const auto x = read(profile->cursor), y = read(profile->cursor + 16);
            if ((x == 0xc2be0000u || x == 0x42be0000u) &&
                (y == 0x42860000u || y == 0x40e00000u))
                next = State::Moves;
        }
        if (next == State::BattleActions || next == State::Moves ||
            (context && next == State::Unknown)) {
            const auto x = read(profile->cursor);
            const auto y = read(profile->cursor + 0x10);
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
                    next = State::OriginalMoves;
                }
            }
        }
        // The move selector shares this transform in Hoenn. Require the
        // pocket cursor as well as the loaded battle and live grid.
        if (context && words == std::array<u32, 5>{0xc2600000, 0x3f800000, 0, 0, 3}) {
            const auto x = read(profile->cursor), y = read(profile->cursor + 0x10);
            if (x && y && (BagCategory(*x, *y) ||
                (hoenn && ((*x == 0xc3030000 && *y == 0x42900000) ||
                           (*x == 0xc3020000 && *y == 0x40000000) ||
                           (*x == 0x42400000 && (*y == 0x42640000 || *y == 0xc1500000))))))
                next = State::Pockets;
        }
        // Resolve both inventory pages and the category grid before debouncing.
        // The live battle context also covers forced switches without a button press.
        if (context && next == State::Bag)
            next = State::BattleBag;
        if (context && next == State::Party)
            next = State::BattleParty;
        if (context && words[4] == 3) {
            if (words[0] == 0xc2600000 && words[1] == 0x3ec8c8ca &&
                words[2] == 0x41800000 && words[3] == 0x43a70000) {
                const bool use = read(profile->cursor) == 0xc1f00000u &&
                                 read(profile->cursor + 16) == 0xc2b00000u;
                next = ItemPage(read, hoenn, use);
            } else if (hoenn && words[0] == 0x3faaaa80 && words[1] == 0x3f70f0f2 &&
                       words[2] == 0x43a00000 && words[3] == 0x41a00000) {
                next = ItemPage(read, true, true);
            } else if (words[0] == 0xc2600000 && words[1] == 0x3ec8c8ca &&
                       (words[2] == 0x41e00000 || words[2] == 0x41f00000) &&
                       words[3] == 0x43840000) {
                // Team selection is modal. Refresh on each entry, including
                // after an attack or switch, never walk labels every frame.
                if (!changed_battle && (current == State::Team || pending == State::Team))
                    next = State::Team;
                else
                    next = ReadTeam(read, context, hoenn) ? State::Team : State::BattleParty;
            }
        }
        // The party action sheet follows a fade (Animation), including
        // returns with the cursor still on Restore or Summary.
        if (context && words == std::array<u32, 5>{0xc2600000, 0x3f800000,
                                                   hoenn ? 0u : 0x41e00000u, 0, 3}) {
            const auto x = read(profile->cursor);
            const auto y = read(profile->cursor + 16);
            if ((x == 0u && y == (hoenn ? 0x42820000u : 0x428a0000u)) ||
                (x == 0xc2c00000u && y == 0xc2a60000u) ||
                (x == 0x41f00000u && y == 0xc2a60000u) ||
                (x == 0xc2040000u && y == 0xc2400000u))
                next = State::BattleParty;
        }
        if (context && words == std::array<u32, 5>{0xc2600000,
                    hoenn ? 0x3f800000u : 0x3ec8c8cau, hoenn ? 0x41f00000u : 0x41e00000u,
                    0x43980001, 3})
            next = State::BattleParty; // Check Moves uses the original move detail pane.
        if (context && words == std::array<u32, 5>{0xc2600000, 0x3f169697,
                                                              0x41800000, 0x42f80000, 3}) {
            next = State::BattleParty;
            if (read(profile->cursor) == 0xc2040000u &&
                read(profile->cursor + 16) == 0xc2400000u)
                next = State::RestoreItems;
        }
        // The party sheet and pocket chooser share the Back cursor. Only
        // claim the sheet when both the live party widget and slot agree.
        if (context && words[0] == 0xc2600000 && words[1] == 0x3f800000 &&
            words[2] == (hoenn ? 0u : 0x41e00000u) && !words[3] && words[4] == 3) {
            const auto heap = read(0x08000198).value_or(0);
            if (HeapPointer(heap) && read(heap + 0x38) == 0x45585048u &&
                read(heap + 0x258c) == (hoenn ? 0x5dcf64u : 0x5971d0u) &&
                read(heap + 0x2660) == (hoenn ? 0x5dcfecu : 0x597258u)) {
                const auto slot = read(heap + 0x259c).value_or(6);
                if (next == State::Pockets)
                    next = State::BattleParty;
                // Summary and Check Moves allow paging to another member.
                // The widget still points to the entry slot on return. Leave
                // that sheet to the game instead of routing a stale Switch.
                const auto cursor = read(profile->cursor);
                const bool direct = cursor == 0u || cursor == 0xc2040000u;
                if (direct && slot < 6 && next == State::BattleParty &&
                    ((current == State::MemberActions && member_slot == static_cast<int>(slot)) ||
                     ReadTeam(read, context, hoenn)) && static_cast<int>(slot) < team_count &&
                    team[slot].hp) {
                    member_slot = static_cast<int>(slot);
                    next = State::MemberActions;
                }
            }
        }
        // Wild knockout. Kalos and Hoenn have distinct prompt headers
        // but both require zero HP in the two active battler copies.
        if (context && words[0] == 0x3f800000 && words[4] == 3 &&
            (words[1] == (hoenn ? 0x40400000u : 0x3f800000u) || words[1] == 0x3ec8c8ca ||
             (!hoenn && words[1] == 0x40400000 && words[2] == 0x40200000) ||
             (words[1] == 0x3f48c8ca && words[2] == 0x41800000))) {
            const auto a = read(context + 0x8c).value_or(0);
            const auto b = read(context + 0x42c).value_or(0);
            if (HeapPointer(a) && HeapPointer(b) && a != b &&
                !(read(a + 16).value_or(~0u) & 65535) && read(a + 16) == read(b + 16)) {
                const auto x = read(profile->cursor), y = read(profile->cursor + 16);
                const bool sheet = words[1] == (hoenn ? 0x40400000u : 0x3f800000u) &&
                                   words[2] == (hoenn ? 0u : 0x41e00000u) && !words[3];
                const bool prompt = hoenn ? sheet : words[1] == 0x3ec8c8ca &&
                                    words[2] == 0x41800000 && words[3] == 0x43a70000;
                // The original refusal dialog keeps the fainted member cursor.
                // Its opening frames otherwise match the animation header.
                const bool refusal = x == 0u && y == (hoenn ? 0x42820000u : 0x428a0000u) &&
                    words[3] == (hoenn ? 0x43a70000u : 0x43a20000u) &&
                    ((words[1] == 0x3f48c8ca && words[2] == 0x41800000) ||
                     (current == State::BattleParty && words[1] == 0x40400000 &&
                      words[2] == (hoenn ? 0x40e00000u : 0x40200000u)));
                if (refusal) {
                    next = State::BattleParty;
                } else if ((sheet || prompt) && x == 0u) {
                    if (prompt && y == 0x41a80000u)
                        next = State::NextMember;
                    else if (y && *y) {
                        next = State::BattleParty;
                        const auto heap = read(0x08000198).value_or(0);
                        if (sheet && *y == (hoenn ? 0x42820000u : 0x428a0000u) && HeapPointer(heap) &&
                            read(heap + 0x258c) == (hoenn ? 0x5dcf64u : 0x5971d0u) &&
                            read(heap + 0x2660) == (hoenn ? 0x5dcfecu : 0x597258u)) {
                            const auto slot = read(heap + 0x259c).value_or(6);
                            if (slot && slot < 6 &&
                                ((current == State::MemberActions && member_slot == int(slot)) ||
                                 ReadTeam(read, context, hoenn)) && int(slot) < team_count && team[slot].hp) {
                                member_slot = int(slot);
                                next = State::MemberActions;
                            }
                        }
                    }
                } else if (words[1] == 0x3ec8c8ca && words[2] == (hoenn ? 0x41f00000u : 0x41e00000u) &&
                           words[3] == 0x43840000) {
                    next = current == State::Team || pending == State::Team ||
                           ReadTeam(read, context, hoenn) ? State::Team : State::BattleParty;
                }
            }
        }
        // Kalos changes the cursor after paging through a knockout Summary.
        // The command owner retains the entry index. Resolve the active
        // nickname on the live Switch pane, rejecting duplicate names.
        if (context && !hoenn &&
            words == std::array<u32, 5>{0x3f800000, 0x3f800000, 0x41e00000, 0, 3} &&
            (read(profile->cursor) == 0x41f00000u || read(profile->cursor) == 0xc2c00000u) &&
            read(profile->cursor+16) == 0xc2a60000u) {
            const auto heap = read(0x080001b0).value_or(0);
            const auto matches = [&](u32 offset, std::string_view value) {
                const auto box = heap + offset;
                if (value.empty() || read(box) != 0x596148u || read(box+212) != box+312 ||
                    read(box+248).value_or(0) >> 16 != value.size()) return false;
                for (unsigned j=0; j<value.size(); ++j)
                    if (static_cast<u16>(read(box+312+j/2*4).value_or(0) >> (16*(j%2))) !=
                        static_cast<unsigned char>(value[j])) return false;
                return true;
            };
            if (heap >= 0x14000000u && heap < 0x17f00000u && !(heap & 3) &&
                read(heap+56) == 0x45585048u && matches(0x24e4c, "SWITCH") &&
                matches(0x2fb58, "SUMMARY") && matches(0x31c80, "CHECK MOVES") &&
                read(heap+0x27b80) == heap+0x24580 &&
                (current == State::MemberActions || pending == State::MemberActions ||
                 ReadTeam(read, context, false)) && team_count > 1 && !team[0].hp) {
                int match = -1;
                for (int i=0; i<team_count; ++i) {
                    if (!matches(0x27b74, team[i].name.data())) continue;
                    if (match >= 0) { match = -1; break; }
                    match = i;
                }
                if (match > 0 && team[match].hp) {
                    member_slot = match;
                    next = State::MemberActions;
                }
            }
        }
        // Hoenn can unload the field before the list becomes recognisable.
        // A loaded field submodule also covers nested pages and save prompts.
        if (hoenn) {
            const auto pages = hoenn_pages.load();
            // A confirmed report unload ends the submenu even if the
            // returning navigation app has an unrecognised transform.
            if (pages & ReportPage)
                report_open = true;
            else if (report_open && !pages && !context) {
                if (next == State::Unknown)
                    next = State::Field;
                if (next == current || next != State::Field)
                    report_open = false;
            }
            if ((pages & StatusPage) && (pages & 2u)) {
                // DllStatus loads while the previous Hoenn command sheet is still
                // on screen. Keep the original touch surface until the page changes.
                const bool opening = hoenn && !context && words == std::array<u32, 5>{
                    0x43a4ffffu, 0x3f800000u, 0x428c0000u, 0x41a00000u, 3};
                // The first status transform still belongs to the outgoing command
                // page. Do not flash Both before the final card transform arrives.
                const bool transition = !context && words[1] == 0x40400000 && words[4] == 3 &&
                    ((words[0] == 0x3f800000 && words[2] == 0x40e8f5c2) ||
                     (words[0] == 0x43480000 && words[2] == 0x40d00000));
                next = opening || transition ? State::PauseSubmenu : State::Summary;
            }
            else if (!context && pages && next != State::NativeMenu && next != State::Summary && next != State::OptionsWithHelp)
                next = State::PauseSubmenu;
        }
        if (!context && hoenn && next == State::Field && words[0] == 0xc3aa8000 &&
            words[2] == 0x43070000 && words[3] == 0x41c80000) {
            // DexNav keeps the result text allocated after dismissal. Only the
            // enclosing modal group changes visibility, not its text widgets.
            const u32 owner = read(0x080000b0).value_or(0);
            if (HeapPointer(owner) && read(owner + 4) == 0x16u) {
                const u32 heap = read(owner + 72).value_or(0) - 56;
                if (HeapPointer(heap) && read(heap + 4) == 0x5bu && read(heap + 56) == 0x45585048u) {
                    const auto linear = [](u32 a) { return a >= 0x14000000 && a < 0x17f00000 && !(a & 3); };
                    const u32 view = read(heap + 0x1328).value_or(0);
                    if (linear(view) && read(view) == 0x5dbce8u && read(view + 4) == 59u) {
                        const u32 list = read(view + 52).value_or(0);
                        const u32 group = linear(list) ? read(list + 56).value_or(0) : 0;
                        if (linear(group) && read(group) == 0x5dbc30u &&
                            (read(group + 180).value_or(0) & 0x1000000u))
                            next = State::PauseSubmenu;
                    }
                }
            }
        }
        const State observed = next;
        // A list may open without an observable parent (e.g. a short X menu).
        // Retain the confirmed list across unclassified item and summary pages
        // only for the same live battle. Commands and animations end the chain.
        if (context && !changed_battle &&
            (current == State::Team || current == State::Use || current == State::Inventory) &&
            next == State::Unknown)
            next = current == State::Team ? State::BattleParty : State::BattleBag;
        if (context && !changed_battle &&
            (current == State::BattleBag || current == State::BattleParty) &&
            (next == State::Unknown || next == State::Menu || next == State::Confirmation))
            next = current;
        const bool field_page = next == State::Bag || next == State::Party ||
            next == State::Trainer || next == State::Confirmation || next == State::Options ||
            next == State::Pokedex;
        const bool in_pause = current == State::NativeMenu || current == State::PauseSubmenu ||
                              current == State::Menu || current == State::FieldBag ||
                              (current == State::ConfirmDialog && field_dialog.saving);
        if (!context && (field_page || (in_pause && (next == State::Unknown || next == State::Menu))))
            next = State::PauseSubmenu;
        if (!context && (hoenn || words[4] == 3) && next != State::Summary && !(hoenn && next == State::PauseSubmenu && (hoenn_pages.load() & StatusPage)) && words[0] == 0x43a4ffffu &&
            ((words[1] == 0x3f48c8ca && !words[2] && !words[3]) ||
             (words[1] == 0x3f800000 && words[2] == 0x428c0000 && words[3] == 0x41a00000)))
            next = FieldRoster(read, words[1] == 0x3f800000);
        if (!context && !hoenn && words == std::array<u32, 5>{0x3f800000, 0x3f800000, 0x428c0000, 0x41a00000, 4})
            next = FieldPrompt(read, true, false);
        if (!context && hoenn && words[0] == 0x3f800000 && words[1] == 0x3f800000) {
            if (words[2] == 0x428c0000 && words[3] == 0x41a00000 &&
                (words[4] == 3 || words[4] == 4))
                next = FieldPrompt(read, words[4] == 4, false);
        }
        if (!context && words[4] == 3 && words[0] == (hoenn ? 0x3f800000u : 0x42c80000u) &&
            words[1] == 0x3f800000u) {
            if (!hoenn && words[2] == 0x428c0000 && words[3] == 0x41a00000)
                next = FieldPrompt(read, false, false);
            else if (read(profile->cursor) == 0xc32f0000u && read(profile->cursor + 16) == 0x42fa0000u) {
                if (words[2] == 0x43020000 && words[3] == 0x41a00000)
                    next = FieldPrompt(read, false, false, true);
                else if (words[2] == 0x43980000 && words[3] == 0x41800000) {
                    // Empty pockets and the discard stepper share geometry.
                    // A nonempty list must never cover an unresolved modal.
                    next = FieldPrompt(read, false, true);
                    if (next != State::QuantityDialog && next != State::FieldReceipt)
                        next = FieldPrompt(read, false, false, true, true);
                }
            }
        }
        const bool kalos_summary = context && !hoenn &&
            words == std::array<u32, 5>{0xc2b40000, 0x3ec8c8ca, 0x42480000, 0x42dc0000, 3};
        if (context && !hoenn && next != State::MemberActions &&
            (words == std::array<u32, 5>{0x3f800000, 0x3ec8c8ca, 0x41e00000, 0x43980001, 3} ||
             words == std::array<u32, 5>{0x3f800000, 0x3f800000, 0x41e00000, 0, 3}))
            next = State::BattleParty;
        const bool kalos_field_card = !context && !hoenn && next == State::Summary;
        if (kalos_summary || kalos_field_card || (!context && hoenn && words[0] == 0x43480000u && words[1] == 0x40400000u &&
            words[2] == 0x40e8f5c2u && words[4] == 3)) {
            if (peek_held || manual != Screens::Auto)
                original_summary = true;
            bool card_ready = current == State::SummaryCard || pending == State::SummaryCard;
            if (!original_summary && !card_ready && summary_attempts < 10) {
                ++summary_attempts;
                card_ready = kalos_summary ? ReadKalosSummary(read, context) : ReadSummary(read);
                if (card_ready) summary_details = false;
            }
            next = !original_summary && card_ready ? State::SummaryCard : kalos_summary ? State::BattleParty : State::Summary;
        } else {
            summary_attempts = 0;
            if (next != State::Summary && current != State::SummaryCard)
                original_summary = false;
        }
        if (!context && !hoenn) {
            const unsigned pages = kalos_pages.load();
            if ((pages & MailPage) && words == std::array<u32, 5>{0xc2a00000,0x3f800000,0x43910000,0x41a00000,3})
                next = State::PauseSubmenu;
            else if ((pages & TrainerPage) && words == std::array<u32, 5>{0x42b80000,0x3f800000,0x43980000,0x41800000,3})
                next = State::Trainer;
            else if ((pages & (MapPage | DexPage)) == MapPage && observed == State::Pokedex)
                next = State::OptionsWithHelp;
            else if ((pages & ConfigPage) && observed == State::Options)
                next = State::OptionsWithHelp;
            else if ((pages & StatusPage) && words == std::array<u32, 5>{0x41400000,0x3f800000,0x43840000,0x41800000,3})
                next = State::Summary; // Original move description and reorder controls.
        }
        if (pending != next) {
            pending = next;
            stable = 0;
        }
        // Extra samples accelerate verified UI transitions only. Keep the
        // original fade, command-gap and ambiguous menu debounce in real time.
        if (!regular && (observed == State::Unknown || observed == State::CommandGap ||
                         observed == State::Menu))
            return false;
        // Ignore short gaps during fades and the transient move graphics
        // the game draws when entering and leaving the action menu.
        const bool bag = observed == State::Bag || observed == State::BattleBag;
        const unsigned threshold = next == State::OriginalMoves && current == State::Moves ? 1
                                   : next == State::Field        ? 5
                                   : observed == State::Menu   ? 5
                                   : next == State::CommandGap ? 9
                                   : observed == State::Unknown ? 7
                                   : bag                       ? 6
                                   : next == State::Moves      ? 3
                                                               : 2;
        if (current == next || ++stable < threshold)
            return false;
        focus = next == State::ConfirmDialog || (next == State::ItemDialog && !dialog_has_use) ||
                (next == State::MemberActions && member_slot == 0) ? 1 : 0;
        if (next == State::Team || next == State::MemberActions) {
            replacement = team_count > 0 && !team[0].hp;
            if (next == State::Team && replacement)
                for (int i = 1; i < team_count; ++i)
                    if (team[i].hp) { focus = i; break; }
        }
        current = next;
        return true;
    }
};

inline Detector detector;
inline Navigation navigation;

inline void ClearPresentation() {
    original_summary = false;
    member_slot = -1;
    team_count = 0;
    text_input = starter_picker = false;
    hoenn_pages = kalos_pages = 0;
    hoenn_style = detector.profile && detector.profile->ui == Interface::Hoenn;
    pause_rows = hoenn_style ? 5 : 6;
    detected = Screens::Dual;
    manual = Screens::Auto;
    preset_mode = Screens::Auto;
    cursor_override = false;
    peek_held = cursor_active = cursor_visible = dragging = false;
    pointer_x = pointer_y = .5f;
    map_visible = watch_area_nav = false;
    area_nav_draws = 0;
    layout_dirty = true;
    original = Original::Overlay;
    panel = Panel::Full;
    displayed = Panel::Full;
    focus = 0;
    held_request = held_cursor = -1;
    navigation = {};
    pressed_slot = -1;
    menu_input = false;
    for (auto& record : move_slots)
        record = 0;
}

inline u32 process_id{};
inline bool refresh{};

inline void OnInterfaceModule(u32 pid, std::string_view name, bool loaded) {
    if (pid != process_id) return;
    if (detector.profile == &pokemon_y) {
        const unsigned bit = name == "DllHologramMail" ? MailPage : name == "DllTrainerCase" ? TrainerPage
                           : name == "DllConfig" ? ConfigPage : name == "DllStatus" ? StatusPage
                           : name == "DllTownmap" ? MapPage : name == "DllZukan" ? DexPage : 0u;
        if (bit && loaded) kalos_pages.fetch_or(bit);
        else if (bit) kalos_pages.fetch_and(~bit);
        return;
    }
    if (detector.profile != &alpha_sapphire)
        return;
    if (name == "DllStrInput")
        text_input = loaded;
    else if (name == "DllPoke3Select")
        starter_picker = loaded;
    else {
        const unsigned bit = name == "DllBag" ? 1u : name == "DllPokeList" ? 2u
                           : name == "DllReport" ? ReportPage : name == "DllStatus" ? StatusPage : 0u;
        if (!bit)
            return;
        if (loaded)
            hoenn_pages.fetch_or(bit);
        else
            hoenn_pages.fetch_and(~bit);
        return; // The regular scene sampler owns the transition.
    }
    layout_dirty = true;
}

// LoadState doesn't replay LoadCRO. Revisit only the live CRS list once on
// restore. Never follow unaligned, unmapped or out-of-image guest links.
template <typename Read>
void RestoreFieldModules(Read& read) {
    const bool kalos = detector.profile == &pokemon_y;
    if (!kalos && detector.profile != &alpha_sapphire) return;
    const u32 root = kalos ? 0x012b6000u : 0x01307000u;
    const u32 first = kalos ? 0x006a5000u : 0x006f3000u;
    if (read(root + 0x80) != 0x304f5243u) return;
    u32 node = read(root + 0x88).value_or(0);
    for (unsigned count = 0; count < 16 && node; ++count) {
        if (node < first || node >= root || (node & 4095) ||
            read(node + 0x80) != 0x44584946u)
            break;
        const u32 addr = read(node + 0xc0).value_or(0);
        const u32 size = read(node + 0xc4).value_or(0);
        if (addr >= node && addr < root && !(addr & 3) && size > 1 && size <= 16) {
            std::array<char, 16> name{};
            for (unsigned i = 0; i < size; i += 4) {
                const u32 value = read(addr + i).value_or(0);
                for (unsigned j = 0; j < 4; ++j)
                    name[i + j] = static_cast<char>(value >> (j * 8));
            }
            if (!name[size - 1])
                OnInterfaceModule(process_id, std::string_view{name.data(), size - 1}, true);
        }
        node = read(node + 0x88).value_or(0);
    }
}
} // namespace Mono3DS
