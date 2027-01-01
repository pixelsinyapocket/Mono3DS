// Mono3DS contributors, GPLv3 or later. See LICENSE.txt.
#pragma once

#include <string_view>

#include "core/frontend/mono_panel.h"

namespace Mono3DS::Sun {
enum class Scene { Unknown, Keyboard, Starter, Field, Pause, Bag, Party, Actions, Moves, Attack, Dex, Loading, Capture, Nickname, CombatMenu, CommandGap, FieldTransfer, Care, SavePrompt, FieldSummary, SaveResult };
inline auto& enabled = sun_input;
inline std::atomic<Scene> scene{Scene::Unknown};

constexpr Screens LayoutFor(Scene value) {
    switch (value) {
    case Scene::Unknown:
        return Screens::Dual;
    case Scene::Loading:
    case Scene::Capture:
    case Scene::Field:
    case Scene::CommandGap:
    case Scene::Attack:
        return Screens::Top;
    default:
        return Screens::Overlay;
    }
}

// The Android renderer may have created its layout before title verification.
inline void BeginPresentation() {
    scene = Scene::Loading;
    detected = LayoutFor(Scene::Loading);
    layout_dirty = true;
}

// Scene identity may change without affecting geometry or touch routing.
constexpr bool SamePresentation(Scene a, Scene b) {
    if (a == b)
        return true;
    if (LayoutFor(a) != LayoutFor(b))
        return false;
    const auto placement = [](Scene s) {
        if (s == Scene::Care)
            return 4;
        if (s == Scene::Bag)
            return 3;
        if (s == Scene::Keyboard)
            return 2;
        if (s == Scene::CombatMenu || s == Scene::Starter || s == Scene::Actions || s == Scene::Moves)
            return 1;
        return 0;
    };
    return placement(a) == placement(b);
}

// LoadCRO/UnloadCRO invalidate this snapshot. A state restore resets Detector.
// Keep module identities, never pointers into guest memory.
enum class Module { Unresolved, Other, None, Title, Setup, Bag, Dex, Field, Battle };
inline std::atomic_bool modules_changed{};

template <typename Read>
Module Resolve(Read& read) {
    if (read(0x869080) != 0x304f5243u)
        return Module::Unresolved;
    const auto head = read(0x869088);
    if (!head)
        return Module::Unresolved;
    if (!*head)
        return Module::None;
    if (*head == 0x864000 && read(0x864088) == 0x84c000u &&
        read(0x84c088) == 0x6ac000u && read(0x6ac088) == 0x7f1000u)
        return Module::Battle;
    if (*head != 0x6ac000)
        return Module::Other;
    const auto second = read(0x6ac088);
    if (second == 0u && read(0x6ac0c0) == 0x6b2000u &&
        read(0x6b2000) == 0x6c746954u && read(0x6b2004) == 0x6e654d65u)
        return Module::Title;
    if (second == 0x6bf000u)
        return Module::Setup;
    if (second == 0x6cd000u)
        return Module::Bag;
    if (second == 0x6fa000u && read(0x6fa088) == 0x705000u)
        return Module::Dex;
    if (second == 0x7b8000u)
        return Module::Field;
    return Module::Other;
}

template <typename Read>
Scene Classify(Module module, Read& read) {
    const auto layers = read(0x63dd68);
    if (!layers)
        return Scene::Unknown;
    const auto pair = [&](u32 addr, u32 x, u32 y) {
        return read(addr) == x && read(addr + 0x10) == y;
    };
    if (module == Module::Title)
        return Scene::Loading;
    if (module == Module::Setup && *layers == 3 &&
        pair(0x67297c, 0xc2c60000, 0x42b80000) && read(0x672a5c) == 0x43460000u)
        return Scene::Keyboard;
    if (module == Module::Bag && *layers == 7 &&
        pair(0x67297c, 0xc2e40000, 0x426c0000) && read(0x672a0c) == 0x42740000u)
        return Scene::Bag;
    if (module == Module::Bag && *layers == 7 &&
        pair(0x67293c, 0xc3000000, 0xc2c20000) && pair(0x672a3c, 0xc30b0000, 0xc2d60000))
        return Scene::Bag;
    if (module == Module::Bag && *layers == 7) {
        // Bag action sheet. The list cursor at 672a7c changes by row.
        // ReadBag validates the live command table before routing input.
        if (pair(0x6729ac, 0x431a0000, 0xc2ce0000) &&
            pair(0x6729dc, 0, 0xc2c20000) && pair(0x67295c, 0x3f800000, 0x3f800000))
            return Scene::Bag;
        // Item actions, party target and healing result share the item description.
        if ((pair(0x6729ac, 0x431a0000, 0xc2ce0000) && pair(0x672a3c, 0xc30b0000, 0xc2d60000)) ||
            (pair(0x6729ac, 0xc30e0000, 0xc2d00000) && pair(0x6729dc, 0xc3000000, 0xc2c20000)))
            return Scene::Bag;
    }
    if (module == Module::Dex) {
        if (*layers == 15 && pair(0x67293c, 0x3f800000, 0x3f800000) &&
            (pair(0x6729ac, 0xc38f58ea, 0x4348beee) ||
             (pair(0x672a4c, 0x40400000, 0x42b20000) && read(0x6729fc) == 0u)))
            return Scene::Capture;
        // Both naming branches leave the same non-interactive backdrop.
        if ((*layers == 16 || *layers == 17) &&
            pair(0x67293c, 0x3f800000, 0x3f800000) &&
            pair(0x6729ac, 0xc38f58ea, 0x4348beee))
            return Scene::Capture;
        // The keyboard rotates three glyph groups on character entry.
        if (*layers == 17) {
            const auto row = [&](u32 a) {
                return pair(a, 0x43460000, 0x429c0000) ||
                       pair(a, 0x43580000, 0x429c0000) ||
                       pair(a, 0x42d80000, 0x429c0000);
            };
            if (row(0x6729ec) && (row(0x67297c) || row(0x672a5c)))
                return Scene::Keyboard;
        }
        if (*layers == 17 && pair(0x6729ac, 0xbf800000, 0xc1f00000) &&
            pair(0x672a1c, 0xbf800000, 0x41f00000) && read(0x672a5c) == 0xc2840000u)
            return Scene::Nickname;
        // Capture registration shares Zukan and the generic 1,1 transform
        // with the interactive dex. Only show controls on positive matches.
        if (*layers == 15 && pair(0x672a3c, 0xc30f0000, 0xc2b80000) &&
            pair(0x672a6c, 0xc3120000, 0xc2b40000))
            return Scene::Capture;
        if ((*layers == 15 && pair(0x67293c, 0x430f0000, 0xc2d40000) &&
             pair(0x6729ac, 0x430c0000, 0xc2ce0000)) ||
            (*layers == 17 && pair(0x6729ac, 0xbf800000, 0xc1f00000)))
            return Scene::Dex;
    } else if (module == Module::Field) {
        // FieldRo and FieldMenu are resident in all three of these captures.
        if (*layers == 9 && pair(0x6729bc, 0x41a00000, 0xc2a00000) &&
            pair(0x672a2c, 0x41a00000, 0xc2c80000))
            return Scene::Starter;
        if (*layers == 8 && pair(0x67293c, 0x42900000, 0x428e0000) &&
            pair(0x6729cc, 0xc2900000, 0x428e0000))
            return Scene::Field;
        // The animated selection inserts a transform ahead of the right icon.
        // Track the fixed frame and paired row heights, not the cursor's X.
        if ((*layers == 8 || *layers == 6) && pair(0x67296c, 0x43120000, 0x42d20000)) {
            if (read(0x6729dc) == 0x42c40000u ||
                (read(0x6729ac) == 0x42c40000u && read(0x672a0c) == 0x42c40000u))
                return Scene::Pause;
        }
    } else if (module == Module::None && *layers == 17 &&
               pair(0x67297c, 0xc30e0000, 0xc2d00000) &&
               pair(0x6729ac, 0xc3000000, 0xc2c20000) &&
               pair(0x6729dc, 0x43200000, 0xc2d40000) &&
               pair(0x672a8c, 0xc3200000, 0x42a60000)) {
        return Scene::Party; // Held-item source and destination pages.
    } else if (module == Module::None && *layers == 17 &&
               pair(0x6729ac, 0x431f0000, 0xc2c40000) &&
               pair(0x6729dc, 0, 0xc2c20000) && pair(0x672a8c, 0xc3200000, 0x42a60000)) {
        return Scene::Party; // Selected member's action list, not Summary.
    } else if (module == Module::None && *layers == 17 &&
               pair(0x6729ac, 0xc30e0000, 0xc2d00000) &&
               pair(0x6729dc, 0xc3000000, 0xc2c20000) &&
               pair(0x672a8c, 0xc3200000, 0x42a60000)) {
        return Scene::Party; // Result message after Take. Keep guest text.
    } else if (module == Module::None && *layers == 17 && pair(0x67293c, 0xc30b0000, 0xc2d60000) &&
               pair(0x6729ac, 0xc30e0000, 0xc2d00000) &&
               pair(0x672a2c, 0x42a00000, 0xc2d40000)) {
        return Scene::Party;
    } else if (module == Module::Battle) {
        if (*layers == 4 && pair(0x67293c, 0x3f800000, 0x3f800000) &&
            pair(0x6729ac, 0, 0x42b80000))
            return Scene::Capture;
        // Command icons insert transforms before the action row. Match
        // the row relative to its colour group, including the status marker
        // seen after a stat change, instead of binding it to one turn.
        if (*layers == 8 && pair(0x67293c, 0, 0x43110000)) {
            const auto row = read(0x6729bc);
            if (pair(0x67296c, 0x3ed0d0d2, 0x3ed0d0d2)) {
                if (row == 0xc2280000u && read(0x672a5c) == 0x40000000u)
                    return Scene::Actions;
                if (row == 0xc2c00000u) {
                    const bool marker = pair(0x6729dc, 0xc2ee0000, 0xc2340000);
                    const u32 command = marker ? 0x672a4c : 0x672a1c;
                    if (pair(command, 0xc2f40000, 0xc2280000) &&
                        read(command + 0x30) == 0x42fa0000u)
                        return Scene::Actions;
                }
            }
            // Neither native grid accepts input while the command panel
            // retracts or the attack banner slides back to the action row.
            if (row == 0x42b80000u || row == 0xc2c00000u || row == 0xc2bc0000u ||
                (row == 0xc2280000u && read(0x6729ac) == 0xc2f40000u))
                return Scene::CommandGap;
        }
        if (*layers == 7 && pair(0x6729ac, 0, 0x42b80000) &&
            pair(0x672a4c, 0x40400000, 0x42b20000))
            return Scene::Care;
        if (*layers == 12 && pair(0x6729ac, 0xc30e0000, 0xc2d00000) &&
            pair(0x6729dc, 0xc3000000, 0xc2c20000))
            return Scene::CombatMenu; // Item target selection.
        if (*layers == 13 && pair(0x67297c, 0xc30e0000, 0xc2d00000) &&
            pair(0x6729ac, 0xc3000000, 0xc2c20000))
            return Scene::CombatMenu; // Item confirmation.
        // The selected move can omit a leading group of three transforms.
        // Both variants retain the same label, highlight and Back button.
        if (*layers == 9) {
            const auto back = [&](u32 base) {
                return pair(base, 0xc30e0000, 0xc2d00000) &&
                       pair(base + 0x30, 0xc3000000, 0xc2c20000);
            };
            if (back(0x67297c) || back(0x6729dc) ||
                (pair(0x67293c, 0xc30b0000, 0xc2d60000) && back(0x6729ac)))
                return Scene::CombatMenu;
            const auto grid = [&](u32 base) {
                return pair(base, 0xc0000000, 0x42aa0000) &&
                       pair(base + 0x70, 0xc0a00000, 0x42b00000) &&
                       pair(base + 0xa0, 0xc30b0000, 0xc2d60000);
            };
            if (grid(0x67296c) || grid(0x67293c))
                return Scene::Moves;
        }
        if (*layers == 12 && pair(0x67293c, 0xc3000000, 0xc2c20000) &&
            pair(0x672a3c, 0xc30b0000, 0xc2d60000))
            return Scene::CombatMenu;
        if (*layers == 7 && pair(0x6729ac, 0, 0x42b80000) &&
            pair(0x672a4c, 0x40400000, 0x43190000))
            return Scene::Attack;
    }
    return Scene::Unknown;
}

// Resolve the expandable heap on entry. Refuse stale or
// unsupported records instead of indexing beyond the local move catalogue.
template <typename Read>
bool LiveMoves(Read& read) {
    const auto valid = [](u32 ptr) {
        return ptr >= 0x30000000 && ptr < 0x342db000 && !(ptr & 3);
    };
    const auto owner = read(0x08000220).value_or(0);
    if (!valid(owner) || read(owner + 0x38) != 0x45585048u)
        return false;
    const auto block = read(owner + 0x50).value_or(0);
    if (!valid(block) || block <= owner || read(block - 4) != owner ||
        read(block) != 0x5544u || read(block + 4) != 0x360u)
        return false;
    const auto table = block + 0x30;
    const auto player = read(table + 4).value_or(0);
    // Switching reorders the battle list, but leaves party order intact.
    // Validate membership once per grid, without scanning the heap.
    const auto count = read(table + 0x1c).value_or(0);
    if (!valid(player) || count == 0 || count > 6)
        return false;
    for (u32 i = 0; i < count; ++i) {
        if (read(table + 0x84 + i * 4) == player)
            return PublishMoves(read, player + 0x1fc, player + 0x202, last_move);
    }
    return false;
}

// The combat UI heap contains a short list of active views. Only its last
// view before the sentinel owns input. Never retain a guest pointer across fades.
inline bool Linear(u32 p) {
    return p >= 0x30000000 && p < 0x342da000 && !(p & 3);
}

template <typename Read>
u32 CombatView(Read& read) {
    const auto heap = read(0x080002f8).value_or(0);
    if (!Linear(heap) || read(heap + 0x38) != 0x45585048u)
        return 0;
    auto node = read(heap + 0x50).value_or(0);
    for (unsigned i = 0; i < 10 && Linear(node); ++i) {
        if (read(node) != 0x5544u)
            break;
        const auto next = read(node + 12).value_or(0);
        if (!Linear(next) || read(next + 8) != node)
            break;
        if (read(next + 12) == 0u && read(next + 4) == 0x34u)
            return node;
        node = next;
    }
    return 0;
}

// Read the game's own UTF-16 labels, including the quantity actually on
// screen. Unsupported locales or partial text during a fade stay original.
template <typename Read, std::size_t N>
bool Label(Read& read, u32 box, std::array<char, N>& out) {
    if (!Linear(box) || read(box) != 0x616168u)
        return false;
    const u32 n = read(box + 0xcc).value_or(0) >> 16;
    const auto text = read(box + 0xa4).value_or(0);
    if (!Linear(text) || !n || n >= N)
        return false;
    for (unsigned i = 0; i < n; ++i) {
        u16 c = static_cast<u16>(read(text + 4 * (i / 2)).value_or(0) >> (16 * (i % 2)));
        if (c >= 0xff10 && c <= 0xff19)
            c -= 0xfee0;
        if constexpr (N > 25) {
            if (c == 0x2019)
                c = 39;
            if (c == '?' || c == 10 || c == 39 || c == '.' || c == ',' || c == ':' || c == '/') {
                out[i] = static_cast<char>(c);
                continue;
            }
        }
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
              (c >= '0' && c <= '9') || c == 0xe9 || c == ' ' || c == '-' || c == '!'))
            return false;
        out[i] = static_cast<char>(c);
    }
    return true;
}

template <typename Read>
unsigned Number(Read& read, u32 box);

template <typename Read>
Panel ItemTargets(Read& read, u32 list) {
    const auto rows = read(list + 0x7c).value_or(0);
    const auto owner = read(list + 0x2c).value_or(0);
    if (!Linear(rows) || read(rows) != 0x80fc50u || !Linear(owner) ||
        read(owner) != 0x6183bcu || read(rows + 0x84) != owner)
        return Panel::Full;
    const auto count = read(rows + 0x98).value_or(0);
    if (!count || count > 6)
        return Panel::Full;
    std::array<Member, 6> members{};
    for (unsigned i = 0; i < count; ++i) {
        const auto member = read(owner + 0x84 + 4 * i).value_or(0);
        const auto row = rows + 0x28 * i;
        auto& m = members[i];
        if (!Linear(member) || !Label(read, read(row + 0xb0).value_or(0), m.name))
            return Panel::Full;
        m.level = static_cast<u8>(read(member + 24).value_or(0));
        m.hp = static_cast<u16>(read(member + 16).value_or(~0u));
        m.max_hp = static_cast<u16>(read(member + 12).value_or(0) >> 16);
        if (!m.level || m.level > 100 || !m.max_hp || m.hp > m.max_hp ||
            Number(read, read(row + 0xb8).value_or(0)) != m.level)
            return Panel::Full;
    }
    team = members;
    team_count = static_cast<int>(count);
    return Panel::TargetParty;
}

template <typename Read>
Panel CombatPanel(Read& read, u32 view, u32 layers) {
    const auto type = read(view + 0x30);
    if (type == 0x7b0978u && layers == 8 && read(view + 0x48) == 0x7b09a4u)
        return Panel::Choice;
    if (type == 0x7b0b48u && (layers == 9 || layers == 8)) {
        const auto selection = read(view + 0x4c).value_or(0);
        const auto screen = read(view + 0x58).value_or(0);
        if (!Linear(selection) || !Linear(screen))
            return Panel::Full;
        const auto member = read(selection + 0x38).value_or(0);
        const auto slot = read(selection + 0x40).value_or(6);
        const auto sheet = read(screen + 20).value_or(0);
        if (!Linear(member) || !Linear(sheet) || read(sheet) != 0x7b1640u ||
            !slot || slot >= team.size() ||
            read(member) != read(selection + 0x24))
            return Panel::Full;
        const auto buttons = read(sheet + 4).value_or(0);
        const auto page_id = read(view + 0x84);
        const bool summary = Linear(buttons) && read(buttons) == 0x7b1b08u &&
                             page_id == 2u;
        if (!Linear(buttons) || (!summary && (read(buttons) != 0x7b1b6cu ||
                                              (page_id != 0xffu && page_id != 3u))))
            return Panel::Full;
        constexpr std::string_view expected[] = {"Switch", "Restore", "Summary"};
        for (unsigned i = 0; !summary && i < 3; ++i) {
            std::array<char, 13> caption{};
            if (!Label(read, read(buttons + 0x34 + i * 16).value_or(0), caption) ||
                expected[i] != caption.data())
                return Panel::Full;
        }
        // Reacquire from the current party and visible caption even on
        // direct restores. The grid itself has been freed at this point.
        const auto owner = read(0x08000220).value_or(0);
        if (!Linear(owner) || read(owner + 56) != 0x45585048u) return Panel::Full;
        const auto block = read(owner + 80).value_or(0);
        if (!Linear(block) || read(block - 4) != owner || read(block+4) != 0x360u)
            return Panel::Full;
        const auto table = block + 48;
        const auto count = read(table + 28).value_or(0);
        const auto lead = read(table + 4).value_or(0);
        const auto page = screen + 0xf4 + slot * 0x84;
        if (count > team.size() || slot >= count || read(table + 4 + slot*4) != member ||
            read(page) != member || !Linear(lead) ||
            (layers == 8 && (read(lead+16).value_or(~0u) & 65535)))
            return Panel::Full;
        Member row{};
        row.hp = static_cast<u16>(read(member+16).value_or(0));
        row.max_hp = static_cast<u16>(read(member+12).value_or(0) >> 16);
        row.level = static_cast<u8>(read(member+24).value_or(0));
        if (!row.hp || row.hp > row.max_hp || !row.level || row.level > 100)
            return Panel::Full;
        if (layers == 8) {
            auto sibling = read(page+8).value_or(0);
            // The view reserves panes for unused slots too. Stop at
            // the caption widget, irrespective of the live party count.
            for (unsigned i=0; i<team.size(); ++i) {
                if (!Linear(sibling) || read(sibling) != 0x615fc8u) break;
                sibling = read(sibling+4).value_or(0)-4;
            }
            if (!Label(read, sibling, row.name)) return Panel::Full;
        } else {
            if (slot >= static_cast<unsigned>(team_count.load()) ||
                row.hp != team[slot].hp || row.max_hp != team[slot].max_hp ||
                row.level != team[slot].level) return Panel::Full;
            row.name = team[slot].name;
        }
        if (summary) {
            // Summary uses the selected party record and its own display
            // strings. Never infer the PokÃƒÂ©mon from its position or species.

            SummaryData card{};
            std::copy_n(row.name.begin(), std::min(row.name.size(), card.nickname.size()-1), card.nickname.begin());
            card.hp = row.hp;
            card.max_hp = row.max_hp;
            card.level = row.level;
            const auto stats = read(member + 0x1d8).value_or(0);
            if (!(stats & 65535) || (stats & 65535) != (read(member+12).value_or(0) & 65535))
                return Panel::Full;
            for (unsigned i = 0; i < 5; ++i) {
                card.stats[i] = (read(member + 0x1d8 + 4*((i+1)/2)).value_or(0) >> (i%2 ? 0 : 16)) & 65535;
                if (!card.stats[i] || card.stats[i] > 999) return Panel::Full;
            }
            auto caption = [&](u32 box, auto& dest) {
                if (!Linear(box) || read(box) != 0x61a2d4u) return false;
                auto ptr = read(box+4).value_or(0);
                auto len = read(box+8).value_or(0) >> 16;
                if (!Linear(ptr) || !len || len >= dest.size()) return false;
                for (unsigned j=0; j<len; ++j) {
                    const u16 c = static_cast<u16>(read(ptr+4*(j/2)).value_or(0) >> (16*(j%2)));
                    if (c<32 || (c>126 && c!=233)) return false;
                    dest[j]=static_cast<char>(c);
                }
                return true;
            };
            if (!caption(read(page+12).value_or(0), card.ability)) return Panel::Full;
            if (const auto held = read(page+16).value_or(~0u)) {
                if (!caption(held, card.item)) return Panel::Full;
            } else if ((read(member+16).value_or(~0u) >> 16) == 0) {
                std::copy_n("None", 4, card.item.begin());
            } else return Panel::Full;
            for (unsigned i=0; i<4; ++i) {
                const auto move = read(page+72+i*8).value_or(~0u);
                if (!move && i) continue;
                card.pp[i] = (move >> 16) & 255;
                card.max_pp[i] = move >> 24;
                if (!(move & 65535) || !card.max_pp[i] || card.max_pp[i] > 64 ||
                    card.pp[i] > card.max_pp[i] ||
                    !caption(read(page+76+i*8).value_or(0), card.moves[i]))
                    return Panel::Full;
            }
            summary_data = card;
            summary_details = false;
            ++summary_revision;
            return Panel::SummaryCard;
        }
        team[slot] = row;
        team_count = static_cast<int>(count);
        member_slot = static_cast<int>(slot);
        return Panel::MemberActions;
    }
    if (type == 0x7b0dacu && (layers == 9 || layers == 13)) {
        const auto sheet = read(view + 0x58).value_or(0);
        ItemSheet info{};
        std::array<char, 13> amount{};
        if (!Linear(sheet) || read(sheet) != 0x7b13bcu ||
            !Label(read, read(sheet + 0xb8).value_or(0), info.name) ||
            !Label(read, read(sheet + 0xbc).value_or(0), amount) ||
            !Label(read, read(sheet + 0xc0).value_or(0), info.description))
            return Panel::Full;
        unsigned lines = 1, length = 0;
        for (char c : std::string_view{info.description.data()}) {
            if (c == 10) {
                ++lines;
                length = 0;
            } else if (++length > 60) {
                return Panel::Full;
            }
        }
        for (char c : std::string_view{amount.data()}) {
            if (c < '0' || c > '9' || info.count > 99)
                return Panel::Full;
            info.count = info.count * 10 + c - '0';
        }
        if (!info.count || lines > 4)
            return Panel::Full;
        sheet_data = info;
        ++sheet_revision;
        return Panel::Use;
    }
    // Keep scrolling and empty pockets in the game.
    if (type == 0x80fe74u && layers == 12) {
        const auto list = view + 0x30;
        const auto pane = read(list + 0x70).value_or(0);
        if (!Linear(pane) || read(pane) != 0x80fd68u)
            return Panel::Full;
        if (read(pane + 0xe4) == 256u)
            return ItemTargets(read, list);
        if (read(pane + 0xe4) != 0u)
            return Panel::Full;
        ItemSheet info{};
        info.pocket = read(pane + 0xd8).value_or(4);
        if (info.pocket >= 4 || read(list + 0xd0 + info.pocket * 4) != 1u)
            return Panel::Full;
        const auto rows = read(pane + 0xd0).value_or(0);
        const auto slot = read(list + 0xb4 + info.pocket * 4).value_or(0);
        if (!Linear(rows) || !Linear(slot))
            return Panel::Full;
        const auto data = read(slot).value_or(0);
        if (!Linear(data))
            return Panel::Full;
        const auto record = read(data).value_or(0);
        info.count = (record >> 10) & 1023;
        if (!(record & 1023) || !info.count ||
            !Label(read, read(rows + 0x24).value_or(0), info.name))
            return Panel::Full;
        sheet_data = info;
        ++sheet_revision;
        focus = 0;
        return Panel::Pockets;
    }
    if (type != 0x6176c8u || (layers != 9 && layers != 8))
        return Panel::Full;
    const auto pane = read(view + 0x78).value_or(0);
    const auto owner = read(0x08000220).value_or(0);
    if (!Linear(pane) || read(pane) != 0x617624u || read(pane + 0x80) != 0x6176a4u ||
        !Linear(owner) || read(owner + 0x38) != 0x45585048u)
        return Panel::Full;
    const auto block = read(owner + 0x50).value_or(0);
    if (!Linear(block) || read(block - 4) != owner || read(block) != 0x5544u ||
        read(block + 4) != 0x360u)
        return Panel::Full;
    const auto table = block + 0x30;
    const auto count = read(table + 28).value_or(0);
    if (!count || count > 6 || read(pane + 0xdc) != count)
        return Panel::Full;
    std::array<Member, 6> rows{};
    for (unsigned i = 0; i < count; ++i) {
        const auto member = read(table + 4 + 4 * i).value_or(0);
        const auto row = read(pane + 0xb0 + 4 * i).value_or(0);
        if (!Linear(member) || !Linear(row) ||
            !Label(read, read(row + 0x84).value_or(0), rows[i].name))
            return Panel::Full;
        const auto tag = read(member + 24).value_or(0);
        const auto slot = (tag >> 8) & 255;
        rows[i].level = static_cast<u8>(tag);
        rows[i].hp = static_cast<u16>(read(member + 16).value_or(~0u));
        rows[i].max_hp = static_cast<u16>(read(member + 12).value_or(0) >> 16);
        // Sun battle roster only. Both the status widget and guest
        // condition must agree. The duration byte changes between naps.
        rows[i].asleep = rows[i].hp && read(row + 0x68) == i &&
                         (read(member + 0x30).value_or(0) & 0xffu) == 0x62u;
        if (slot >= count || read(table + 0x84 + 4 * slot) != member ||
            !rows[i].level || rows[i].level > 100 || !rows[i].max_hp || rows[i].hp > rows[i].max_hp)
            return Panel::Full;
    }
    if (layers == 8 && rows[0].hp) return Panel::Full;
    team = rows;
    team_count = static_cast<int>(count);
    return Panel::Team;
}

template <typename Read>
unsigned Number(Read& read, u32 box) {
    std::array<char, 13> digits{};
    if (!Label(read, box, digits))
        return 1000;
    unsigned result = 0;
    for (char c : std::string_view{digits.data()}) {
        if (c < '0' || c > '9' || result > 99)
            return 1000;
        result = result * 10 + c - '0';
    }
    return result;
}

// Field party pages share transforms with the held-item picker. Check the
// live prompt before consuming input. Source and destination use the same grid.
template <typename Read>
Panel FieldParty(Read& read, Panel previous, u32& previous_prompt_length) {
    const auto heap = read(0x08000208).value_or(0);
    if (!Linear(heap) || read(heap + 0x38) != 0x45585048u)
        return Panel::Full;
    auto node = read(heap + 0x50).value_or(0);
    for (u32 size : {0x44u, 0x38u}) {
        if (!Linear(node) || read(node) != 0x5544u || read(node + 4) != size)
            return Panel::Full;
        node = read(node + 12).value_or(0);
    }
    if (!Linear(node) || read(node + 0x30) != 0x617308u)
        return Panel::Full;
    const auto pane = read(node + 0x78).value_or(0);
    if (!Linear(pane) || read(pane) != 0x61725cu || read(pane + 0x44) != 13u)
        return Panel::Full;
    const auto footer = read(pane + 0xcc).value_or(0);
    if (!Linear(footer))
        return Panel::Full;
    const auto control = read(node + 0x74).value_or(0);
    const auto message = read(pane + 0xd0).value_or(0);
    if (!Linear(control) || !Linear(message) || read(message) != 0x617380u)
        return Panel::Full;
    const auto mode = read(control + 12);
    Panel kind = Panel::Full;
    if (mode == 0u && read(footer + 4) == 0u && read(message + 0x24) == 0u) {
        kind = Panel::FieldTeam;
    } else if (mode == 0x30000u && read(message + 0x24) == 6u) {
        const auto first = message - 0x32844;
        const auto second = message - 0x2e318;
        const auto parent = read(first + 12).value_or(0);
        ResultNotice result{};
        if (!Linear(parent) || read(parent) != 0x615f5cu || read(second + 12) != parent ||
            !(read(parent + 68).value_or(0) & 1) || !Label(read, first, result.first) ||
            !Label(read, second, result.second) ||
            !std::string_view(result.first.data()).starts_with("You received ") ||
            !std::string_view(result.second.data()).starts_with("from ") ||
            !std::string_view(result.second.data()).ends_with('.'))
            return Panel::Full;
        if (notice != result) {
            notice = result;
            ++dialog_revision;
        }
        return Panel::Notice;
    } else if (mode == 0x30000u && read(message + 0x24) == 3u) {
        const auto box = read(message + 0x48).value_or(0);
        if (!Linear(box))
            return Panel::Full;
        const auto size = read(box + 0xcc).value_or(0) >> 16;
        if (FieldActions(previous) && size == previous_prompt_length)
            return previous;
        std::array<char, 112> prompt{};
        if (!Label(read, box, prompt))
            return Panel::Full;
        const std::string_view text{prompt.data()};
        if (text.starts_with("What would you like to do\nwith ") && text.ends_with("?"))
            kind = Panel::FieldActions;
        else if (text == "You can choose an item in the Bag and use it or\ngive it to a Pok\351mon.")
            kind = Panel::HeldActions;
        else
            return Panel::Full;
        previous_prompt_length = size;
    } else if ((mode == 0x10000u || mode == 0x20000u) && read(footer + 4) == 1u) {
        const bool order = mode == 0x10000u;
        const auto box = read(footer + 20).value_or(0);
        if (!Linear(box))
            return Panel::Full;
        const auto length = read(box + 0xcc).value_or(0) >> 16;
        if (length == 32)
            kind = order ? Panel::OrderTarget : Panel::HeldTarget;
        else if (length == (order ? 34u : 31u))
            kind = order ? Panel::OrderSource : Panel::HeldSource;
        else
            return Panel::Full;
        if (previous != kind) {
            std::array<char, 42> prompt{};
            const std::string_view expected = length == 32 ? "Where do you want to move it to?"
                : order ? "Which Pok\351mon do you want to move?" : "Which item do you want to move?";
            if (!Label(read, box, prompt) || expected != prompt.data())
                return Panel::Full;
        }
    } else {
        return Panel::Full;
    }
    if (previous == kind && (!PickSource(kind) || held_request < 0))
        return kind;
    const auto count = read(pane + 0xdc).value_or(0);
    if ((PickSource(kind) || FieldActions(kind)) && count && count <= 6) {
        int cursor = -1;
        for (unsigned i = 0; i < count; ++i) {
            const auto row = read(pane + 0xb0 + i * 4).value_or(0);
            if (!Linear(row))
                return Panel::Full;
            const auto flags = read(row + 0x1a0).value_or(~0u);
            if ((flags & 255) != i)
                return Panel::Full;
            if (flags & 0x10000) {
                if (cursor >= 0)
                    return Panel::Full;
                cursor = static_cast<int>(i);
            }
        }
        if (FieldActions(kind)) {
            if (cursor < 0)
                return Panel::Full;
            member_slot = cursor;
        } else {
            held_cursor = cursor;
        }
        if (previous == kind)
            return kind;
    }
    if (!count || count > 6)
        return Panel::Full;
    std::array<Member, 6> rows{};
    for (unsigned i = 0; i < count; ++i) {
        const auto row = read(pane + 0xb0 + i * 4).value_or(0);
        if (!Linear(row) || !Label(read, read(row + 0x84).value_or(0), rows[i].name))
            return Panel::Full;
        const auto level = Number(read, read(row + 0x94).value_or(0));
        const auto hp = Number(read, read(row + 0xec).value_or(0));
        const auto max = Number(read, read(row + 0xf4).value_or(0));
        if (!level || level > 100 || !max || max > 999 || hp > max)
            return Panel::Full;
        rows[i].level = static_cast<u8>(level);
        rows[i].hp = static_cast<u16>(hp);
        rows[i].max_hp = static_cast<u16>(max);
        const auto item = read(row + 0x234);
        if (item != 0u && (item != 1u || !Label(read, read(row + 0x238).value_or(0), rows[i].held)))
            return Panel::Full;
    }
    if (FieldActions(kind)) {
        // The guest retains both item ID and text after Take. Check the
        // actual badge visibility before trusting that cached label.
        const auto badge = read(message + 0x40).value_or(0);
        const auto selected = static_cast<unsigned>(member_slot.load());
        if (!Linear(badge) || read(badge) != 0x615f5cu || selected >= count)
            return Panel::Full;
        const auto visible = read(badge + 0x44);
        if (visible != 0xffff00u && visible != 0xffff01u)
            return Panel::Full;
        if (visible == 0xffff01u && (!read(message + 0x54).value_or(0) ||
            !Label(read, read(message + 0x44).value_or(0), rows[selected].held)))
            return Panel::Full;
        selected_has_item = visible == 0xffff01u;
    }
    unsigned mask = 0;
    for (unsigned i = 0; i < count; ++i)
        if (kind == Panel::OrderSource || rows[i].held[0])
            mask |= 1u << i;
    held_mask = mask;
    team = rows;
    team_count = static_cast<int>(count);
    return kind;
}

// Alola field Bag. The ordered table contains pointers, not contiguous
// inventory records. Sorting and pocket changes can replace it in place.
struct FieldList {
    u32 view{}, labels{}, order{}, size{}, selected{}, command{}, pocket{};
    std::array<u32, 6> records{};
    bool operator==(const FieldList&) const = default;
};

// Result labels outlive the modal, including on the next command sheet.
// Require the live modal, closed action menu and visible text parent together.
template <typename Read>
bool BagResult(Read& read, u32 view, u32 widget, u32 tab, bool* active) {
    if (read(tab + 0x54) != 1u || read(widget + 0x2c) != 0x1000000u) return false;
    const auto menu = read(view + 0x80).value_or(0);
    const auto picker = read(view + 104).value_or(0);
    if (!Linear(menu) || read(menu) != 0x617a50u || read(menu + 0xc0) != 0x101u ||
        !Linear(picker) || read(picker) != 0x6d11e8u) return false;
    const auto box = picker - 0x43fec;
    const auto parent = read(box + 12).value_or(0);
    ResultNotice result{};
    if (!Linear(parent) || read(parent) != 0x615f5cu ||
        !(read(parent + 68).value_or(0) & 1)) return false;
    if (active) *active = true; // Text may still be printing. Leave it interactive.
    if (!Label(read, box, result.first) ||
        !Label(read, picker - 0x3fac0, result.second)) return false;
    const std::string_view a{result.first.data()}, b{result.second.data()};
    if (!((a == "Your Pok\351mon is now holding" && b.ends_with('!')) ||
          (a.ends_with(" HP was restored") && b.starts_with("by ") &&
           (b.ends_with(" points.") || b.ends_with(" point."))) ||
          (a.ends_with(" was moved to the") && b == "Free Space.") ||
          (a.ends_with(" was returned to the") && b.ends_with(" Pocket!"))))
        return false;
    if (notice != result) {
        notice = result;
        ++dialog_revision;
    }
    return true;
}

template <typename Read>
Panel ReadBag(Read& read, FieldList& cached, bool* result_only = nullptr) {
    const auto heap = read(0x08000208).value_or(0);
    if (!Linear(heap) || read(heap + 0x38) != 0x45585048u)
        return Panel::Full;
    auto node = read(heap + 0x50).value_or(0);
    for (u32 size : {0x158u, 0x38u}) {
        if (!Linear(node) || read(node) != 0x5544u || read(node + 4) != size)
            return Panel::Full;
        node = read(node + 12).value_or(0);
    }
    if (!Linear(node) || read(node + 4) != 0x1b8u || read(node + 0x48) != 0x6c2ea8u)
        return Panel::Full;
    FieldList list{};
    const auto view = list.view = node + 0x48;
    const auto widget = read(view + 0x94).value_or(0);
    if (!Linear(widget) || read(widget) != 0x617b58u)
        return Panel::Full;
    const auto model = read(widget + 0x88).value_or(0);
    const auto tab = read(widget + 0x90).value_or(0);
    if (!Linear(model) || !Linear(tab) || read(tab) != 0x6c2e54u ||
        read(tab + 0x2c) != view || read(tab + 0x3c) != widget)
        return Panel::Full;
    if (BagResult(read, view, widget, tab, result_only)) return Panel::Notice;
    if (result_only) return Panel::Full;
    list.pocket = read(tab + 0x48).value_or(6);
    if (list.pocket >= 6 || read(view + 0x54) != list.pocket)
        return Panel::Full;
    list.size = read(model + 16).value_or(0);
    list.labels = read(model + 8).value_or(0);
    list.order = read(tab + 0x24).value_or(0);
    list.selected = read(view + 0x4c).value_or(0);
    // The previous action IDs remain allocated after Cancel and healing.
    // The live Back control separates the list from modal result text.
    // Party targeting shares the Back glyph with inventory browsing.
    // Do not cover the party picker or intercept a touch intended for it.
    const auto mode = read(tab + 0x54).value_or(~0u);
    if (mode == 0x100u) {
        const auto picker = read(view + 104).value_or(0);
        std::array<char, 64> question{};
        if (!Linear(picker) || read(picker) != 0x6d11e8u ||
            read(picker + 44) != 0x1000100u || !Label(read, picker - 0x92020, question) ||
            (std::string_view{question.data()} != "Which Pok\351mon do you\nwant to use this item on?" &&
             std::string_view{question.data()} != "Which Pok\351mon do you\nwant to give this item to?"))
            return Panel::Full;
        std::array<Member, 6> rows{};
        int selected = -1;
        int count = 0;
        for (int i = 0; i < 6; ++i) {
            const auto name = picker - 0x882d8 + i * 0x9d50;
            const auto owner = read(name + 12).value_or(0);
            if (!Linear(owner)) return Panel::Full;
            const auto row = read(owner + 12).value_or(0);
            if (!Linear(row)) return Panel::Full;
            if (!(read(row + 68).value_or(0) & 1)) continue;
            auto& member = rows[i];
            if (count != i || !Label(read, name, member.name)) return Panel::Full;
            const auto level = Number(read, name - 0x40f8);
            const auto hp = Number(read, name - 0x2b48);
            const auto max = Number(read, name - 0x2498);
            if (!level || level > 100 || !max || max > 999 || hp > max) return Panel::Full;
            member.level = static_cast<u8>(level);
            member.hp = static_cast<u16>(hp);
            member.max_hp = static_cast<u16>(max);
            if (read(name + 68).value_or(0) & 1) {
                if (selected >= 0) return Panel::Full;
                selected = i;
            }
            ++count;
        }
        if (selected < 0) return Panel::Full;
        team = rows;
        team_count = count;
        target_highlight = selected;
        return Panel::TargetParty;
    }
    if (mode > 1 || read(widget + 0x2c) != (mode ? 0x1000000u : 0x1000100u))
        return Panel::Full;
    const bool browsing = mode == 0;
    if (browsing && !((read(0x67293c) == 0xc30b0000u && read(0x67294c) == 0xc2d60000u) ||
                      (read(0x672a3c) == 0xc30b0000u && read(0x672a4c) == 0xc2d60000u)))
        return Panel::Full;
    if (!browsing && (read(0x6729ac) != 0x431a0000u || read(0x6729bc) != 0xc2ce0000u))
        return Panel::Full;
    list.command = browsing ? 0 : read(view + 0x84).value_or(~0u);
    if (!browsing && !list.command)
        return Panel::Full;
    if (browsing && !list.size && read(model + 16) == 0u && read(model + 20) == 0u &&
        read(tab + 0x28) == 0u && read(model + 12) == 9u && read(model + 24) == 0u) {
        if (list != cached) {
            bag_count = bag_cursor = bag_actions = 0;
            bag_pocket = list.pocket;
            ++bag_revision;
            cached = list;
        }
        return Panel::BagRows;
    }
    if (!list.size || list.size > list.records.size() || !Linear(list.labels) ||
        !Linear(list.order) || read(tab + 0x28) != list.size || read(tab + 0x40) != list.labels ||
        read(model + 12) != 9u || read(model + 20) != list.size ||
        read(view + 0x3c) != 6u || !list.selected || list.selected > 1023)
        return Panel::Full;
    // The game's Cancel opcode terminates the byte list. Bytes after it
    // can belong to the preceding sheet (e.g. after switching pockets).
    const bool transfer_only = list.pocket != 5 && (list.command & 0xffff) == 0x1104u;
    const bool free_space = transfer_only || list.command == 0x11040300 ||
                            (list.command & 0xffffff) == (list.pocket == 5 ? 0x110503u : 0x110403u);
    const int action_count = transfer_only ? 2 : list.command == 0x11040300 ? 4 :
        free_space || (list.command & 0xffffff) == 0x110706 ? 3 :
        (list.command & 0xffff) == 0x1107 ? 2 : 0;
    if (list.command && !action_count)
        return Panel::Full;
    const auto cursor_row = read(model + 24).value_or(~0u);
    if (!action_count && cursor_row >= list.size)
        return Panel::Full;
    if (action_count) {
        const auto menu = read(view + 0x80).value_or(0);
        if (!Linear(menu) || read(menu) != 0x617a50u || read(menu + 0x80) != 0x617ab8u ||
            read(menu + 0xc0) != 0x10101u)
            return Panel::Full;
    }
    int selected = -1;
    for (u32 i = 0; i < list.size; ++i) {
        const auto ptr = read(list.order + i * 4).value_or(0);
        if (!Linear(ptr))
            return Panel::Full;
        const u32 value = read(ptr).value_or(0) & 0xfffffu;
        if (!(value & 1023) || !(value >> 10) || (value >> 10) > 999)
            return Panel::Full;
        list.records[i] = value;
        if ((value & 1023) == list.selected)
            selected = static_cast<int>(i);
    }
    if (selected < 0 || (!action_count && static_cast<u32>(selected) != cursor_row))
        return Panel::Full;
    if (list != cached) {
        std::array<ListItem, 6> entries{};
        for (u32 i = 0; i < list.size; ++i) {
            entries[i].record = list.records[i];
            if (!Label(read, read(list.labels + 0x24 + i * 32).value_or(0), entries[i].name))
                return Panel::Full;
        }
        bag_rows = entries;
        bag_cursor = selected;
        bag_pocket = list.pocket;
        bag_free_space = free_space;
        bag_actions = action_count;
        bag_count = static_cast<int>(list.size);
        ++bag_revision;
        cached = list;
    }
    return action_count ? Panel::BagOptions : Panel::BagRows;
}

// The two Summary pages share a display heap. Require both live owners,
// the visible stats page and matching names before replacing the guest UI.
template <typename Read>
bool FieldSummary(Read& read, u32 base) {
    const auto label = [&](u32 offset) { return base + offset; };
    SummaryData card{};
    // The upper LCD identifies the species. Only the lower one uses the nickname.
    if (!(read(label(0x38b3a0 + 68)).value_or(0) & 1) ||
        !(read(label(0x42dd1c + 68)).value_or(0) & 1) ||
        !Label(read, label(0x38b3a0), card.species) ||
        !Label(read, label(0x42dd1c), card.nickname) ||
        !Label(read, label(0x448460), card.ability))
        return false;
    card.level = Number(read, label(0x432cc0));
    card.hp = Number(read, label(0x3903a0));
    card.max_hp = Number(read, label(0x390a50));
    if (!card.level || card.level > 100 || !card.max_hp || card.max_hp > 999 ||
        card.hp > card.max_hp) return false;
    for (unsigned i = 0; i < 5; ++i) {
        card.stats[i] = Number(read, label(0x391100 + i * 0x6b0));
        if (!card.stats[i] || card.stats[i] > 999) return false;
    }
    if (read(label(0x44a3a8 + 68)).value_or(0) & 1) {
        if (!Label(read, label(0x44a3a8), card.item)) return false;
    }
    // Hidden rows retain the previous member's names and PP.
    for (unsigned i = 0; i < 4; ++i) {
        const auto offset = 0x434320 + 0x4590 * i;
        const auto box = label(offset - (i == 0 ? 4 : 0));
        auto owner = box;
        for (int j = 0; j < 3; ++j) {
            owner = read(owner + 12).value_or(0);
            if (!Linear(owner)) return false;
        }
        if (!(read(owner + 68).value_or(0) & 1)) continue;
        if (!Label(read, box, card.moves[i])) return false;
        card.pp[i] = Number(read, label(offset + 0x20e0));
        card.max_pp[i] = Number(read, label(offset + 0x2650));
        if (!card.max_pp[i] || card.max_pp[i] > 64 || card.pp[i] > card.max_pp[i])
            return false;
    }
    if (!card.max_pp[0]) return false;
    const auto text = read(label(0x3ba39c + 164)).value_or(0);
    if (Linear(text) && read(text) == 0x0061004eu && read(text+4) == 0x00750074u &&
        read(text+8) == 0x00650072u && read(text+12) == 0x0020003au &&
        read(text+16) == 0x00020010u && read(text+20) == 0x0002ff00u) {
        for (unsigned i = 0; i < card.nature.size(); ++i) {
            const auto c = (read(text + 24 + i/2*4).value_or(0) >> (16*(i%2))) & 65535;
            if (c == 16) break;
            if (i + 1 == card.nature.size() || c < 'A' || c > 'z') {
                card.nature = {};
                break;
            }
            card.nature[i] = static_cast<char>(c);
        }
    }
    summary_data = card;
    summary_details = false;
    ++summary_revision;
    return true;
}

struct Detector {
    bool field_page{}, field_ready{};
    u32 summary_base{};
    unsigned card_attempts{};
    FieldList field_list{};
    Module module{};
    Scene candidate{};
    u32 previous_prompt_length{}, last_view{}, last_layers{}, last_tab{};
    Panel sheet_panel{Panel::Full};
    std::optional<bool> moves_valid;
    unsigned samples{};
    unsigned transfer_samples{};
    u32 sampled_view{};

    template <typename Read>
    Scene Sample(Read& read) {
        sampled_view = 0;
        const auto previous_module = module;
        const bool changed = modules_changed.load() && modules_changed.exchange(false);
        if (module == Module::Unresolved || changed) {
            module = Resolve(read);
            moves_valid.reset();
        }
        auto next = Classify(module, read);
        if (module == Module::Bag && next == Scene::Unknown) {
            bool message_active = false;
            ReadBag(read, field_list, &message_active);
            if (message_active) next = Scene::Bag;
        }
        // The glyph rows rotate out during typing. Keep both screens accessible
        // at keyboard scale only inside the same naming layer stack.
        if (next == Scene::Unknown && module == Module::Dex && !changed &&
            scene == Scene::Keyboard && read(0x63dd68) == 17u)
            next = Scene::Keyboard;
        const auto page_heap = module == Module::Other && next == Scene::Unknown &&
            read(0x63dd68) == 8u && read(0x6729ac) == 0xc2000000u && read(0x6729bc) == 0x42e40000u
            ? read(0x08000208).value_or(0) : 0u;
        const auto base = page_heap - 0x258u;
        if (Linear(page_heap) && read(page_heap + 56) == 0x45585048u &&
            read(base + 0x498034) == base + 0x4224f0 && read(base + 0x4224f0) == 0x6cb05cu &&
            read(base + 0x4a9260) == base + 0x37aca0 && read(base + 0x37aca0) == 0x6b6108u &&
            (read(base + 0x39a4e0 + 68).value_or(0) & 1)) {
            if (!field_page || summary_base != base) {
                original_summary = false;
                field_ready = false;
                summary_base = base;
                card_attempts = 0;
                field_page = true;
            }
            if (!field_ready && !original_summary && card_attempts < 10) {
                ++card_attempts;
                field_ready = FieldSummary(read, base);
            }
            if (manual != Screens::Auto || peek_held) original_summary = true;
            if (field_ready && !original_summary) next = Scene::FieldSummary;
        } else {
            field_page = false;
        }
        // Forced replacement has no Back layer on the roster. Verify the
        // live battle view as well as the underlying battle module.
        if (module == Module::Battle && next == Scene::Unknown && read(0x63dd68) == 8u) {
            const auto view = CombatView(read);
            sampled_view = view;
            if (view) {
                const auto type = read(view + 0x30);
                if (type == 0x6176c8u || type == 0x7b0b48u ||
                    (type == 0x7b0978u && read(0x6729ac) == 0xc0000000u &&
                     read(0x6729bc) == 0xc2000000u))
                    next = Scene::CombatMenu;
            }
        }
        // Match the save page and both visible options, not a generic
        // Yes/No cursor. Unrecognised/localised prompts retain the guest UI.
        if (module == Module::Field && next == Scene::Unknown &&
            read(0x63dd68) == 7u && read(0x6729ac) == 0x43160000u &&
            read(0x6729bc) == 0x41d00000u) {
            const auto heap = read(0x08000448).value_or(0);
            std::array<char, 64> question{};
            std::array<char, 8> yes{}, no{};
            if (Linear(heap) && read(heap + 56) == 0x45585048u &&
                Label(read, heap + 0xf14b8, yes) && std::string_view(yes.data()) == "Yes" &&
                Label(read, heap + 0xf4c8c, no) && std::string_view(no.data()) == "No" &&
                Label(read, heap + 0xd1f94, question) &&
                std::string_view(question.data()) == "Would you like to save your adventure so far?")
                next = Scene::SavePrompt;
        }
        const auto current = scene.load();
        // A save result uses the field message layer. Keep it readable
        // without retaining the preceding native Yes/No input handler.
        if ((current == Scene::SavePrompt || current == Scene::SaveResult) && next == Scene::Unknown && module == Module::Field &&
            read(0x63dd68) == 8u && read(0x6729ac) == 0xc3000000u && read(0x6729bc) == 0x41000000u &&
            read(0x67293c) == 0u && read(0x67294c) == 0x80000000u)
            next = Scene::SaveResult;
        // Intro movies and early field transitions can span multiple CROs.
        // Only bridge gaps from startup or setup, never a gameplay submenu.
        if (next == Scene::Unknown && current == Scene::Field && module == Module::Field &&
            read(0x63dd68) == 0u)
            next = Scene::Field;
        if (next == Scene::Unknown &&
            (current == Scene::Loading || current == Scene::Starter ||
             (current == Scene::Keyboard &&
              (previous_module == Module::Setup || candidate == Scene::Loading))) &&
            module != Module::Battle && module != Module::Bag && module != Module::Dex) {
            next = Scene::Loading;
        }
        // Only carry the original, non-intercepting field overlay over the
        // observed unload/load transforms. Never carry a native controller.
        if (next == Scene::Unknown &&
            (current == Scene::Pause || current == Scene::Bag ||
             current == Scene::Party || current == Scene::FieldTransfer)) {
            const auto layers = read(0x63dd68);
            // CRO order varies with individual frame timing. Once the
            // transfer starts, its identity transform survives the swaps.
            const bool transferring = current == Scene::FieldTransfer || transfer_samples != 0;
            const bool field_stack = module == Module::Field || module == Module::None ||
                                     module == Module::Other || module == Module::Bag;
            const bool anchored = read(0x67293c) == 0x3f800000u && read(0x67294c) == 0x3f800000u;
            // Menus reset different rows before the CRO swap. Retain only
            // an original touch surface and only on the outgoing stack.
            const auto row = read(0x6729ac);
            const auto y = read(0x6729bc);
            const bool closing_bag = current == Scene::Bag && module == Module::Bag &&
                                     layers == 7u && row == 0x3f800000u && y == 0x3f800000u;
            const bool closing_party = current == Scene::Party && module == Module::None &&
                                       row == 0xc30e0000u && y == 0xc2d00000u;
            const bool opening = (module == Module::Field && (layers == 4u || layers == 6u) &&
                                  row == 0x42c40000u) ||
                                 (module == Module::None && (layers == 16u || layers == 2u)) ||
                                 (layers == 3u && row == 0x42c40000u && y == 0xbf800000u);
            if (anchored && field_stack && layers && *layers &&
                (transferring || closing_bag || closing_party || opening))
                next = Scene::FieldTransfer;
        }
        // Bound the whole handoff in emulated samples, even if the host
        // stalls. Any positively identified successor bypasses this bound.
        if (next == Scene::FieldTransfer) {
            if (transfer_samples < 32)
                ++transfer_samples;
            else
                next = Scene::Unknown;
        } else if (next != Scene::Unknown || current == Scene::Unknown) {
            transfer_samples = 0;
        }
        // Keep the same touch rectangle until a verified successor takes over.
        if (next == Scene::FieldTransfer && current == Scene::Bag)
            next = Scene::Bag;
        if (next == Scene::CommandGap && current != Scene::Attack &&
            current != Scene::Actions && current != Scene::Moves &&
            current != Scene::CommandGap && current != Scene::CombatMenu)
            next = Scene::Unknown;
        if (next != Scene::Moves)
            moves_valid.reset();
        if (candidate != next) {
            candidate = next;
            samples = 0;
        }
        // Require positive frame evidence to bridge a moving pause row.
        // A changed layer stack, module or a different known UI ends the hold.
        if (next == Scene::Unknown && scene == Scene::Pause && module == Module::Field &&
            (read(0x63dd68) == 8u || read(0x63dd68) == 6u) && read(0x67296c) == 0x43120000u &&
            read(0x67297c) == 0x42d20000u)
            return Scene::Pause;
        // Allow a short ambiguous gap only within a stable module. Never
        // keep intercepting commands through a module teardown.
        if (module != previous_module && panel != Panel::Full && next != current)
            return next;
        // Release controls as soon as a positively identified transition
        // starts. The recorded command fade spanned up to 16 samples at
        // 20 Hz. Cap only that ambiguous evidence, never a confirmed change.
        if (next == Scene::CommandGap) {
            constexpr unsigned max_gap_samples = 16 + 4;
            if (samples < max_gap_samples) {
                ++samples;
                return next;
            }
            return Scene::Unknown;
        }
        // On switch-in the command fade can lose its transforms for five
        // samples. Bridge only that non-interactive gap in the battle CRO.
        const bool fading = current == Scene::CommandGap && module == Module::Battle;
        unsigned threshold = next == Scene::Unknown ? (fading ? 6 : 4) : 2;
        // Only bridge known non-interactive transforms. Bound the observed
        // 4s encounter load and 3s registration handoff at the 20 Hz sample rate.
        if (next == Scene::Unknown && (current == Scene::Field || current == Scene::Capture)) {
            const auto layers = read(0x63dd68).value_or(0);
            const auto x = read(0x6729ac), y = read(0x6729bc);
            if (current == Scene::Field && layers >= 2 && layers <= 8 &&
                (((module == Module::Field || module == Module::Other) &&
                  x == 0x428e0000u && y == 0xbf800000u) ||
                 (module == Module::Other && layers == 7 && x == 0u &&
                  y == 0x42b80000u && read(0x67294c) == 0x43110000u)))
                threshold = 100;
            const auto fade = current == Scene::Capture && module == Module::Field &&
                layers == 5 && x == 0u && y == 0x42b80000u ? read(0x67293c).value_or(~0u) : ~0u;
            if (current == Scene::Capture &&
                // Battle teardown retains its backdrop after the CRO unloads.
                // Use the existing bounded handoff only for this exact stack.
                ((fade <= 0x3f800000u && read(0x67294c) == fade) ||
                 ((module == Module::None || module == Module::Other || module == Module::Field) &&
                  (layers == 2 || (module == Module::Field && (layers == 4 || layers == 5))) &&
                  x == 0u && y == 0x42b80000u &&
                  read(0x67293c) == 0x3f800000u && read(0x67294c) == 0x3f800000u) ||
                 (layers >= 2 && layers <= 8 && x == 0xc38f58eau && y == 0x4348beeeu &&
                  (module == Module::Dex || module == Module::None ||
                   module == Module::Other || module == Module::Field)) ||
                 (module == Module::Dex && layers >= 14 && layers <= 17 &&
                  read(0x67293c) == 0x3f800000u && read(0x67294c) == 0x3f800000u)))
                threshold = 70;
        }
        if (samples < threshold)
            ++samples;
        return samples >= threshold ? next : scene.load();
    }

    template <typename Read>
    Panel PanelFor(Scene next, Read& read) {
        if (next == Scene::FieldSummary && candidate == next && field_page && !original_summary)
            return Panel::SummaryCard;
        if (next == Scene::Bag && candidate == next && module == Module::Bag) {
            if (panel != Panel::BagRows && panel != Panel::BagOptions)
                field_list = {};
            return ReadBag(read, field_list);
        }
        field_list.view = 0;
        if (next == Scene::CombatMenu && candidate == next) {
            const auto layers = read(0x63dd68).value_or(0);
            const auto view = layers == 8 ? sampled_view :
                (layers == 9 || layers == 12 || layers == 13) ? CombatView(read) : 0;
            u32 tab = 0;
            if (view && layers == 12 && read(view + 0x30) == 0x80fe74u) {
                const auto pane = read(view + 0xa0).value_or(0);
                if (Linear(pane))
                    tab = read(pane + 0xd8).value_or(4) | read(pane + 0xe4).value_or(256);
            }
            // Summary and member commands share their parent view.
            if (view && (layers == 8 || layers == 9)) {
                tab = read(view + 0x30).value_or(0);
                if (tab == 0x7b0b48u) {
                    // Page index changes before its controls become active.
                    const auto screen = read(view + 0x58).value_or(0);
                    const auto sheet = Linear(screen) ? read(screen + 20).value_or(0) : 0;
                    const auto buttons = Linear(sheet) ? read(sheet + 4).value_or(0) : 0;
                    tab = Linear(buttons) ? read(buttons).value_or(0) : 0;
                    const auto page_id = read(view + 0x84).value_or(~0u);
                    tab ^= page_id << 24;
                    const auto selection = read(view + 0x4c).value_or(0);
                    if (Linear(selection)) tab ^= read(selection + 0x40).value_or(0);
                }
            }
            if (last_view != view || last_layers != layers || tab != last_tab) {
                last_tab = tab;
                last_view = view;
                last_layers = layers;
                original_summary = false;
                sheet_panel = view ? CombatPanel(read, view, layers) : Panel::Full;
            }
            replacement = layers == 8;
            if (sheet_panel == Panel::SummaryCard && original_summary) return Panel::Full;
            if (sheet_panel == Panel::TargetParty) {
                const auto rows = read(view + 0xac).value_or(0);
                if (!Linear(rows))
                    return Panel::Full;
                const auto cursor = read(rows + 0x1c4).value_or(~0u) >> 16;
                if (cursor >= static_cast<u32>(team_count.load()))
                    return Panel::Full;
                if (target_highlight != static_cast<int>(cursor))
                    target_highlight = static_cast<int>(cursor);
            }
            return sheet_panel;
        }
        replacement = false;
        last_view = last_layers = 0;
        if (next == Scene::Party && candidate == next && module == Module::None)
            return FieldParty(read, panel.load(), previous_prompt_length);
        // PP changes during a turn, outside the grid. Re-read on re-entry,
        // including after a restore, and never retain an emulated address.
        if (next == Scene::Moves) {
            if (candidate != next)
                return panel.load();
            if (!moves_valid.has_value())
                moves_valid = LiveMoves(read);
            return *moves_valid ? Panel::Moves : Panel::Full;
        }
        if (next == Scene::SavePrompt && candidate == next) {
            if (panel != Panel::ConfirmDialog) {
                field_dialog = {};
                field_dialog.saving = true;
                ++dialog_revision;
            }
            return Panel::ConfirmDialog;
        }
        if (next == Scene::Nickname)
            return Panel::Choice;
        return next == Scene::Actions ? Panel::Actions : Panel::Full;
    }
};
inline Detector detector;
} // namespace Mono3DS::Sun
