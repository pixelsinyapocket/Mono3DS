// Mono3DS contributors, GPLv3 or later. See LICENSE.txt.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <string_view>
#include <vector>
#include "core/frontend/mono_panel.h"

namespace Mono3DS {
struct Move {
    std::string_view name, type;
};
inline constexpr Move metadata[] = {
#include "core/frontend/mono_moves.inc"
};
static_assert(std::size(metadata) == last_move + 1);
struct BaseStats {
    u8 power, accuracy;
};
inline constexpr BaseStats base_stats[] = {
#include "core/frontend/mono_move_stats.inc"
};
static_assert(std::size(base_stats) == std::size(metadata));

struct Glyph {
    int code, advance, x, y, width, height;
    const char* runs;
};
#include "video_core/mono_glyphs.inc"

enum class RegionStyle { Kalos, Hoenn, Alola };

inline BaseStats MoveStats(unsigned id, RegionStyle style) {
    auto stats = base_stats[id];
    if (style == RegionStyle::Alola && metadata[id].name == "TACKLE")
        stats.power = 40;
    return stats;
}
struct MenuPalette {
    u32 rim, highlight, base, focus;
    std::array<u32, 4> actions;
};
inline constexpr MenuPalette palettes[] = {
    {0x434c56, 0xf9fbfc, 0xc4cbd0, 0x258bd1, {0xda4948, 0xd79d2b, 0x50a960, 0x438ccb}},
    {0x143f77, 0xe3fbff, 0x83c4e9, 0x006eaf, {0xc63649, 0xca8118, 0x148a70, 0x266cc0}},
    {0x155b5a, 0xfff6cf, 0xffbe60, 0x008577, {0xe44b28, 0xc87510, 0x229646, 0x1689a5}},
};

struct MenuKey {
    Panel kind{};
    int selected{};
    bool pressed{};
    std::array<u32, 4> records{};
    int rows{};
    bool details{};
    bool ball_shortcut{};
    RegionStyle style{};
    std::array<Member, 6> members{};
    bool operator==(const MenuKey&) const = default;
};

// A small UI-only surface. Regenerate and upload only when the key changes.
class MenuImage {
public:
    static constexpr u32 max_width = 640, max_height = 624;
    int width{}, height{};
    u32 Bytes() const {
        return static_cast<u32>(pixels.size() * sizeof(u32));
    }
    std::vector<u32> pixels;

    static std::string SummaryMove(unsigned i) {
        const auto id = summary_data.ids[i];
        if (!id) return summary_data.moves[i].data();
        std::string result(metadata[id].name);
        for (size_t j = 1; j < result.size(); ++j)
            if (result[j-1] != ' ' && result[j-1] != '-' && result[j] >= 'A' && result[j] <= 'Z')
                result[j] += 'a' - 'A';
        return result;
    }

    bool Update(Panel kind) {
        const int selected = focus.load();
        MenuKey next{kind, selected, pressed_slot.load() == selected, {}};
        next.style = sun_input ? RegionStyle::Alola
                               : hoenn_style ? RegionStyle::Hoenn : RegionStyle::Kalos;
        next.ball_shortcut = kind == Panel::Actions && next.style == RegionStyle::Alola;
        next.details = kind == Panel::Moves && move_details.load();
        if (kind == Panel::SummaryCard) {
            next.records[0] = summary_revision;
            next.details = summary_details.load();
        }
        if (FieldModal(kind)) next.records[0] = dialog_revision;
        if (BagPanel(kind))
            next.records[0] = bag_revision;
        if (kind == Panel::Team || kind == Panel::MemberActions || (kind == Panel::Choice && sun_input))
            next.records[2] = replacement;
        if (kind == Panel::Pause)
            next.rows = pause_rows.load();
        if (kind == Panel::Inventory || kind == Panel::Use)
            next.records[0] = item_record.load();
        if (next.style == RegionStyle::Alola && (kind == Panel::Use || kind == Panel::Pockets))
            next.records[0] = sheet_revision;
        if (kind == Panel::MemberActions || FieldActions(kind)) {
            const int slot = member_slot.load();
            next.records[1] = static_cast<u32>(slot);
            if (slot >= 0 && slot < team_count)
                next.members[0] = team[slot];
        }
        if (Roster(kind)) {
            if (kind == Panel::TargetParty)
                next.records[0] = target_highlight.load();
            next.members = team;
            next.rows = team_count.load();
        }
        if (kind == Panel::Moves)
            for (int i = 0; i < 4; ++i)
                next.records[i] = move_slots[i].load();
        if (key == next)
            return false;
        key = next;
        width = kind == Panel::Pause ? 416 : 640;
        height = FieldModal(kind) ? (kind == Panel::ConfirmDialog ? 236 : 320) : kind == Panel::SummaryCard ? 480 : BagPanel(kind) ? 320 : kind == Panel::Pause ? PauseHeight(key.rows)
                                     : kind == Panel::TargetParty || kind == Panel::Team ? TargetHeight
                                     : HeldItems(kind) ? HeldHeight
                                     : FieldActions(kind) || (kind == Panel::Use && key.style == RegionStyle::Alola) || kind == Panel::MemberActions || kind == Panel::Pockets ? PocketHeight
                                     : kind == Panel::Choice ? 114
                                     : (kind == Panel::Moves || key.ball_shortcut) ? DetailHeight : GridHeight;
        pixels.assign(width * height, 0);
        const auto& theme = Palette();
        Round(0, 0, width, height, 22, Mix(theme.rim, 0xffffff, 24), theme.rim);
        Round(3, 3, width - 6, height - 6, 19, theme.highlight, theme.base);
        if (kind == Panel::Notice) {
            Text(font40, notice.first.data(), 320, 92, 592, theme.rim);
            Text(font40, notice.second.data(), 320, 155, 592, 0x173952);
            Round(132, 207, 376, 87, 16, theme.rim, 0x245772);
            Text(font40, "Continue", 320, 265, 340, 0xffffff);
            return true;
        }
        if (FieldModal(kind)) {
            const auto& dialog = field_dialog;
            const bool confirm = kind == Panel::ConfirmDialog;
            const bool quantity = kind == Panel::QuantityDialog;
            const auto heading = dialog.saving ? "Save game?" : dialog.giving ? "Give held item?" : confirm ? "Discard these items?" :
                                 quantity ? "Discard quantity" : "Bag";
            Text(font40, heading, 320, 52, 595, theme.rim);
            std::string line = dialog.saving ? "Save your current progress" : dialog.subject.data();
            if (quantity)
                line += "   " + std::to_string(dialog.quantity) + " / " + std::to_string(dialog.available);
            else if (!confirm)
                line += "   x" + std::to_string(dialog.available);
            Text(font28, line, 320, 98, 590, 0x173952);
            if (confirm) {
                Button(0, 10, 128, 306, dialog.giving ? "Give" : "Yes", theme.actions[0]);
                Button(1, 324, 128, 306, dialog.giving ? "Cancel" : "No", theme.actions[3]);
            } else {
                if (quantity || dialog.can_use)
                    Button(0, 10, 112, 306, quantity ? "Less" : "Use", theme.actions[2]);
                else
                    DisabledButton(10, 112, dialog.registration ? "Key item" : "Use");
                Button(1, 324, 112, 306, quantity ? "More" : dialog.registration ? "Use" : "Give", theme.actions[1]);
                Button(2, 10, 214, 306, quantity ? "Next" : dialog.registration == 1 ? "Register" : dialog.registration == 2 ? "Deselect" : "Discard", theme.actions[0]);
                Button(3, 324, 214, 306, "Cancel", theme.actions[3]);
            }
            return true;
        }
        if (kind == Panel::SummaryCard) {
            const auto& data = summary_data;
            Round(10, 9, 620, 76, 15, theme.actions[3], theme.rim);
            Text(font40, data.nickname.data(), 150, 58, 255, 0xffffff);
            Text(font28, next.details && data.nature[0] ? std::string(data.nature.data()) + " nature" :
                 !data.species[0] || data.species == data.nickname ? "Summary" : data.species.data(), 400, 55, 218, 0xffffff);
            Text(font28, "Lv " + std::to_string(data.level), 559, 55, 100, 0xffffff);
            if (next.details) {
                for (unsigned i = 0; i < 4; ++i) {
                    const int y = 93 + 70 * i;
                    Round(10, y, 620, 64, 13, 0xffffff, 0xe3edf2);
                    if (!data.max_pp[i]) continue;
                    const auto name = SummaryMove(i);
                    Text(font28, name, 132, y+40, 223, 0x173952);
                    Text(font28, std::to_string(data.pp[i]) + "/" + std::to_string(data.max_pp[i]),
                         561, y+40, 104, 0x17625b);
                    auto id = data.ids[i];
                    if (!id) {
                        std::string upper = name;
                        for (char& ch : upper)
                            if (ch >= 'a' && ch <= 'z') ch -= 'a' - 'A';
                        for (unsigned j = 1; j < std::size(metadata); ++j)
                            if (metadata[j].name == upper) { id = j; break; }
                    }
                    if (!id) continue;
                    const auto type = metadata[id].type;
                    Round(250, y+12, 128, 40, 16, TypeColor(type), TypeColor(type));
                    Text(font22, type, 314, y+40, 114, 0xffffff);
                    const auto [power, accuracy] = MoveStats(id, key.style);
                    if (power)
                        Text(font28, "Pow " + std::to_string(power), 441, y+(accuracy ? 26 : 40), 105, 0x254761);
                    if (accuracy)
                        Text(font28, "Acc " + std::to_string(accuracy), 441, y+(power ? 51 : 40), 105, 0x254761);
                }
            } else {
                Round(10, 92, 302, 278, 15, 0xffffff, 0xd9ebf4);
                constexpr const char* stats[] = {"Attack", "Defense", "Sp. Atk", "Sp. Def", "Speed"};
                Text(font28, "HP  " + std::to_string(data.hp) + "/" + std::to_string(data.max_hp),
                     160, 127, 264, 0x185b52);
                if (data.max_hp && data.hp <= data.max_hp) {
                    const int length = 264 * data.hp / data.max_hp;
                    Round(29, 135, 264, 9, 4, 0xb9c9d2, 0x99b0bd);
                    const u32 color = length < 53 ? 0xd94338 : length < 133 ? 0xe79b1b : 0x168558;
                    if (length) Round(29, 135, std::max(4, length), 9, 4, color, color);
                }
                for (int i = 0; i < 5; ++i) {
                    Text(font28, stats[i], 101, 170 + 44*i, 164, 0x254761);
                    Text(font28, std::to_string(data.stats[i]), 248, 170 + 44*i, 90, 0x163343);
                }
                for (int i = 0; i < 4; ++i) {
                    Round(320, 92 + i*51, 310, 47, 11, 0xffffff, 0xe3edf2);
                    if (!data.max_pp[i]) continue;
                    Text(font28, SummaryMove(i), 423, 124 + i*51, 190, 0x173952);
                    Text(font28, "PP " + std::to_string(data.pp[i]) + "/" + std::to_string(data.max_pp[i]),
                         572, 124 + i*51, 107, 0x17625b);
                }
                Text(font28, "Ability", 365, 320, 84, 0x193751);
                Text(font28, data.ability.data(), 516, 322, 205, 0x142b40);
                Text(font28, "Item", 365, 359, 84, 0x193751);
                Text(font28, data.item[0] ? data.item.data() : "Original", 516, 361, 205, 0x142b40);
            }
            constexpr std::string_view tabs[] = {"Stats", "Moves", "Original", "Back"};
            for (int i = 0; i < 4; ++i) {
                const int x = i*160 + 5;
                const bool current = i == int(next.details);
                const bool focused = selected == i;
                const u32 edge = focused ? theme.focus : theme.rim;
                const int inset = focused ? 5 : 2;
                Round(x, 404, 150, 65, 13, edge, edge);
                Round(x+inset, 404+inset, 150-2*inset, 65-2*inset, 10,
                      current ? theme.actions[3] : 0xffffff, current ? theme.rim : theme.base);
                Text(font28, tabs[i], x+75, 447, 127, current ? 0xffffff : 0x1f3646);
            }
            Text(font22, next.details ? "MOVES" : "STATS", 320, 395, 580, theme.rim);
            return true;
        }
        if (BagPanel(kind)) {
            const bool commands = kind == Panel::BagOptions;
            const int n = commands ? bag_actions.load() : bag_count.load();
            const bool sparse = !sun_input && !commands && n > 0 && n <= 2;
            if (sparse) {
                constexpr const char* pockets[] = {"Items", "Medicine", "TMs & HMs", "Berries", "Key Items"};
                Text(font40, pockets[bag_pocket], 320, 57, 590, theme.rim);
            }
            if (!commands && !n)
                Text(font40, "Empty pocket", 320, 132, 590, theme.rim);
            if (commands && n < 4)
                Text(font40, bag_rows[bag_cursor].name.data(), 320, 53, 590, 0x203747);
            for (int i = 0; i < n; ++i) {
                const int x = commands ? 10 : 10 + 314 * (i % 2);
                const int y = sparse ? 88 : 6 + 80 * (commands ? 4 - n + i : i / 2);
                const int w = commands || (sparse && n == 1) ? 620 : 306;
                const int h = sparse ? 138 : 68;
                const bool focused = (commands ? selected : bag_cursor) == i;
                const u32 edge = focused ? theme.rim : 0x7596a0;
                Round(x, y, w, h, 14, edge, edge);
                const int inset = focused ? 6 : 2;
                Round(x + inset, y + inset, w - 2*inset, h - 2*inset, 10,
                      focused ? 0xfffcdf : 0xffffff, focused ? 0xffd779 : 0xe2eff4);
                if (commands) {
                    constexpr const char* action_labels[] = {"Use this item", "Give to Pok\351mon", "Cancel"};
                    constexpr const char* field_labels[] = {"Use this item", "Give to Pok\351mon",
                                                            "Move to Free Space", "Cancel"};
                    const auto caption = bag_free_space ? field_labels[4 - n + i] : action_labels[3 - n + i];
                    Text(font40, bag_pocket == 5 && bag_free_space && i == n - 2
                                     ? "Return to Pocket" : caption, 320, y + 48, 570, 0x233344);
                } else {
                    const bool stock = bag_pocket != 4 && bag_pocket != 2 && (bag_rows[i].record >> 10);
                    const int space = stock ? (sparse ? 120 : 82) : 0;
                    auto draw_item = [&](const auto& font) {
                        Text(font, bag_rows[i].name.data(), x + (w - space) / 2,
                             y + (sparse ? 83 : 44), w - space - 20, 0x233344);
                        if (stock)
                            Text(font, "x" + std::to_string(bag_rows[i].record >> 10),
                                 x + w - space / 2 - 5, y + (sparse ? 83 : 44), space - 10, 0x126488);
                    };
                    if (sparse) draw_item(font40); else draw_item(font28);
                }
            }
            if (!commands) {
                constexpr const char* tabs[] = {"Med", "Items", "TMs", "Berries", "Key", "Free", "Back"};
                constexpr const char* gen6[] = {"Items", "Med", "TMs", "Berries", "Key", "Back"};
                if (!n) Text(font40, "Empty pocket", 320, 129, 580, 0x233344);
                const int pitch = sun_input ? 89 : 104;
                for (int i = 0; i < (sun_input ? 7 : 6); ++i) {
                    const int x = 8 + pitch * i;
                    const bool current = static_cast<u32>(i) == bag_pocket;
                    Round(x, 247, pitch - 3, 64, 11, current ? 0xfff0a8 : 0x397797,
                          current ? 0xf3b444 : 0x254a63);
                    Text(font28, sun_input ? tabs[i] : gen6[i], x + pitch / 2, 288, pitch - 9, current ? 0x233344 : 0xffffff);
                }
            }
            return true;
        }
        if (kind == Panel::Inventory || kind == Panel::Use) {
            if (kind == Panel::Use && key.style == RegionStyle::Alola) {
                Round(10, 9, 620, 196, 14, 0xffffff, 0xe8edf0);
                Text(font40, sheet_data.name.data(), 251, 51, 442, 0x233344);
                Text(font28, "x " + std::to_string(sheet_data.count), 548, 49, 115, 0x235460);
                std::string_view rest{sheet_data.description.data()};
                for (int y = 88; !rest.empty(); y += 33) {
                    const auto end = rest.find('\n');
                    Text(font28, rest.substr(0, end), 320, y, 586, 0x304858);
                    if (end == rest.npos)
                        break;
                    rest.remove_prefix(end + 1);
                }
                Button(0, 10, 213, 306, "Use", theme.actions[2]);
                Button(1, 324, 213, 306, "Back", theme.actions[3]);
                return true;
            }
            const bool ball = (key.records[0] & 65535) == 4;
            const u32 color = theme.actions[ball ? 0 : 2];
            Round(10, 9, 620, 95, 14, 0xffffff, 0xe8edf0);
            Text(font40, ball ? "Pok\351 Ball" : "Potion", 265, 51, 408, 0x233344);
            Text(font28, std::to_string(key.records[0] >> 16), 544, 49, 88, color);
            Text(font40, "x", 481, 48, 19, color);
            Text(font40, ball ? "Catch a wild Pok\351mon" : "Restore up to twenty HP",
                 320, 88, 535, 0x435362);
            Button(0, 10, 111, 306, kind == Panel::Use ? "Use" : "Select", color);
            Button(1, 324, 111, 306, "Back", theme.actions[3]);
            return true;
        }
        if (Roster(kind)) {
            const bool held = HeldItems(kind);
            if (kind == Panel::TargetParty || kind == Panel::Team) {
                Text(font28, kind == Panel::Team ? "Choose a Pok\351mon" : key.records[0] == static_cast<unsigned>(selected)
                                 ? "Confirm item target" : "Select item target",
                     237, 354, 435, 0x213749);
                if (!key.records[2]) {
                Round(480, 318, 148, 53, 12, 0x447896, 0x285570);
                Text(font28, "Back", 554, 354, 122, 0xffffff);
                }
            }
            if (held) {
                const char* title = kind == Panel::FieldTeam ? "Party" :
                                    kind == Panel::OrderSource ? "Move a Pok\351mon" :
                                    kind == Panel::OrderTarget ? "Switch places with" :
                                    kind == Panel::HeldSource ? "Move a held item" : sun_input ? "Move item to" : "Choose destination";
                Text(font40, title, 240, 46, 432, 0x24364a);
                Round(480, 7, 148, 49, 13, 0x50819c, 0x285570);
                Text(font28, "Back", 554, 41, 120, 0xffffff);
            }
            for (int i = 0; i < 6; ++i) {
                const int x = 10 + 314 * (i % 2);
                const int y = kind == Panel::FieldTeam ? 63 + 110 * (i / 2) : held ? 63 + 138 * (i / 2) : 9 + 102 * (i / 2);
                if (i >= key.rows) {
                    // Leave unused roster positions transparent to the panel background.
                    continue;
                }
                const auto& row = key.members[i];
                const auto border = i == selected ? theme.focus : theme.rim;
                Round(x, y, 306, 96, 14, border, border);
                const int k = i == selected ? 7 : 2;
                Round(x+k, y+k, 306-2*k, 96-2*k, 12, 0xffffff,
                      !row.hp ? 0xead1cc : !i && !held ? 0xd2efdf : 0xdce6ef);
                if (!held && !i)
                    Round(x + 13, y + 16, 9, 31, 4, theme.focus, theme.focus);
                Text(font28, row.name.data(), x+124, y+40, 192, 0x203746);
                if (row.level) {
                    Text(font22, "LV", x+245, y+40, 28, 0x415467);
                    Text(font28, std::to_string(row.level), x+275, y+40, 34, 0x263544);
                }
                if (held && kind != Panel::FieldTeam && row.held[0]) {
                    Round(x + 6, y + 95, 294, 37, 12, 0xfff0ab, 0xffdc72);
                    Text(font28, row.held.data(), x + 153, y + 124, 270, 0x35291c);
                }
                const int fill = 146 * row.hp / row.max_hp;
                if (row.asleep) {
                    Round(x + 15, y + 53, 150, 35, 12, 0x586ea3, 0x344579);
                    Text(font22, "ASLEEP", x + 89, y + 79, 142, 0xffffff);
                } else if (!row.hp) {
                    Round(x + 15, y + 53, 150, 35, 12, 0xb64348, 0x932d39);
                    Text(font22, "FAINTED", x + 89, y + 79, 142, 0xffffff);
                }
                else
                    Round(x+17, y+65, 146, 12, 5, 0x89959b, 0x677686);
                if (row.hp && !row.asleep)
                    Round(x+17, y+65, std::max(3, fill), 12, 4, fill < 30 ? 0xe35749 :
                          fill < 74 ? 0xe8aa2e : 0x31a567, fill < 30 ? 0xda4135 :
                          fill < 74 ? 0xe7991c : 0x188249);
                Text(font28, std::to_string(row.hp) + "/" + std::to_string(row.max_hp),
                     x+230, y+80, 120, 0x263544);
            }
            if (kind == Panel::FieldTeam) {
                Round(181, 390, 222, 79, 14, 0x328a93, 0x155664);
                Round(410, 390, 220, 79, 14, 0x5786a4, 0x254e70);
                Text(font28, sun_input ? "Y   Reorder" : "Reorder", 292, 440, 205, 0xffffff);
                Text(font28, sun_input ? "X   Held Item" : "Held Item", 520, 440, 205, 0xffffff);
            }
            return true;
        }
        if (kind == Panel::MemberActions || FieldActions(kind)) {
            const bool sun = key.style == RegionStyle::Alola;
            const auto& member = key.members[0];
            Round(10, 9, (sun || kind == Panel::HeldActions) ? 620 : 400, 96, 16, 0xffffff, 0xdce6ef);
            Text(font40, member.name.data(), (sun || kind == Panel::HeldActions) ? 320 : 210, 50, 355, 0x203448);
            const auto stats = (member.level ? "Lv " + std::to_string(member.level) + "    " : "") + "HP " +
                               std::to_string(member.hp) + "/" + std::to_string(member.max_hp);
            Text(font28, FieldActions(kind) && member.held[0] ? std::string(member.held.data()) : stats, (sun || kind == Panel::HeldActions) ? 320 : 210, 86, 350, 0x34475c);
            if (!sun && kind != Panel::HeldActions)
                Button(4, 418, 9, 212, "Back", theme.actions[3]);
            if (FieldActions(kind)) {
                const bool items = kind == Panel::HeldActions;
                Button(0, 10, 111, 306, items ? "Use/Give" : "Summary", theme.actions[2]);
                if (!items || member.held[0]) {
                    Button(1, 324, 111, 306, items ? "Take" : "Restore", theme.actions[1]);
                    Button(2, 10, 213, 306, items ? "Move" : "Held Item", theme.actions[3]);
                } else {
                    Round(324, 111, 306, 96, 16, theme.highlight, theme.base);
                    Round(10, 213, 306, 96, 16, theme.highlight, theme.base);
                    Text(font40, "Take", 477, 174, 270, 0x64717b);
                    Text(font40, "Move", 163, 276, 270, 0x64717b);
                }
                Button(3, 324, 213, 306, !sun && !items ? "Switch" : "Back", 0x536775);
                return true;
            }
            if (member_slot == 0) {
                Round(10, 111, 306, 96, 17, 0xe8eef2, 0xc9d6dd);
                Text(font40, "In battle", 163, 174, 260, 0x425563);
            } else
                Button(0, 10, 111, 306, "Switch", theme.actions[2]);
            if (!key.records[2])
                Button(1, 324, 111, 306, "Restore", theme.actions[1]);
            else
                DisabledButton(324, 111, "Restore");
            Button(2, 10, 213, 306, "Summary", theme.actions[3]);
            Button(3, 324, 213, 306, sun ? "Back" : "Check Moves", sun ? 0x536775 : theme.actions[0]);
            return true;
        }
        if (kind == Panel::Pockets) {
            if (key.style == RegionStyle::Alola) {
                constexpr std::string_view tabs[] = {"Recovery", "Status Restore", "Pok\351 Balls", "Battle Items"};
                Button(0, 10, 9, 306, sheet_data.name.data(), theme.actions[2]);
                Text(font28, "x" + std::to_string(sheet_data.count), 271, 88, 55, 0xffffff);
                Button(1, 324, 9, 306, "Back", 0x536775);
                for (unsigned i = 0; i < 4; ++i)
                    Button(i + 2, 10 + 314 * (i % 2), 111 + 102 * (i / 2), 306,
                           tabs[i], i == sheet_data.pocket ? 0x167967 : 0x455e78);
                return true;
            }
            constexpr std::string_view names[] = {"Recovery", "Pok\351 Balls", "Status Restore",
                                                  "Battle Items", "Last Used Item", "Back"};
            constexpr u32 kalos[] = {0x277aa8,0xc54c45,0x338462,0x8655ad,0x766244,0x526777};
            constexpr u32 hoenn[] = {0x398357,0xbc457c,0x4066b0,0xc65f29,0x52657c,0x1a5c94};
            for (int i = 0; i < 6; ++i)
                Button(i, 10 + 314 * (i % 2), 9 + 102 * (i / 2), 306, names[i],
                       key.style == RegionStyle::Hoenn ? hoenn[i] : kalos[i]);
            return true;
        }
        if (kind == Panel::RestoreItems) {
            Button(0, 10, 9, 306, "HP/PP", theme.actions[1]);
            Button(1, 324, 9, 306, "Status", theme.actions[3]);
            Button(2, 10, 111, 620, "Back", 0x536775);
            return true;
        }
        if (kind == Panel::Choice) {
            Button(0, 10, 9, 306, sun_input && !key.records[2] ? "Yes" : "Switch", 0x398755);
            Button(1, 324, 9, 306, sun_input && !key.records[2] ? "No" : "Run", 0x477da8);
            return true;
        }
        if (key.ball_shortcut) {
            Round(210, 217, 34, 30, 13, 0x3f586a, 0x2a4050);
            Text(font22, "Y", 227, 240, 28, 0xffffff);
            Text(font22, "POKE", 287, 240, 72, 0x273849);
            Text(font22, "BALLS", 373, 240, 91, 0x273849);
        }
        if (kind == Panel::Pause) {
            constexpr std::string_view names[] = {"Pok\351dex", "Pok\351mon", "Bag",
                                                  "Trainer",    "Save",       "Options"};
            constexpr u32 colors[] = {0xda4948, 0x50a960, 0xd79d2b, 0x438ccb, 0x7287aa, 0x808c93};
            for (int i = 0; i < key.rows; ++i) {
                const int entry = i + (6 - key.rows);
                Button(i, 10, 9 + i * 102, 396, names[entry], colors[entry]);
            }
            return true;
        }
        for (int i = 0; i < 4; ++i) {
            const int x = 10 + 314 * (i % 2), y = 9 + 102 * (i / 2);
            if (kind == Panel::Actions)
                Action(i, x, y);
            else
                Slot(i, x, y);
        }
        if (kind == Panel::Moves) {
            Round(480, 216, 150, 36, 12, theme.rim, theme.rim);
            Text(font28, "Back", 555, 241, 130, 0xffffff);
        }
        if (key.details && selected >= 0 && selected < 4) {
            const auto id = key.records[selected] & 0xffff;
            if (id && id < std::size(base_stats)) {
                const auto [power, accuracy] = MoveStats(id, key.style);
                constexpr u32 ink = 0x35414a;
                Text(font22, "BASE", 42, 238, 58, ink);
                Text(font22, "POWER", 115, 238, 82, ink);
                Text(font22, "ACCURACY", 284, 238, 118, ink);
                if (power)
                    Text(font28, std::to_string(power), 188, 240, 55, ink);
                else
                    Round(178, 229, 20, 3, 1, ink, ink);
                if (accuracy)
                    Text(font28, std::to_string(accuracy) + "/100", 407, 240, 112, ink);
                else
                    Round(397, 229, 20, 3, 1, ink, ink);
            }
        }
        return true;
    }

private:
    MenuKey key{};
    const MenuPalette& Palette() const {
        return palettes[static_cast<unsigned>(key.style)];
    }
    static u32 Mix(u32 a, u32 b, int t) {
        const auto channel = [&](int shift) {
            return ((((a >> shift) & 255) * (255 - t) + ((b >> shift) & 255) * t + 127) / 255)
                   << shift;
        };
        return channel(0) | channel(8) | channel(16);
    }
    void Put(int x, int y, u32 color, int alpha = 255) {
        if (x < 0 || x >= width || y < 0 || y >= height || alpha <= 0)
            return;
        auto& p = pixels[y * width + x];
        const u32 rgba = (color >> 16) | (color & 0xff00) | ((color & 255) << 16);
        if (!p && alpha < 128)
            return;
        p = 0xff000000 | (alpha == 255 ? rgba : Mix(p, rgba, alpha));
    }
    void Round(int x, int y, int w, int h, int r, u32 a, u32 b) {
        for (int j = 0; j < h; ++j) {
            const u32 color = Mix(a, b, j * 255 / (h - 1));
            const float dy = std::max(0.f, r - .5f - std::min(j, h - 1 - j));
            const float cut = r - std::sqrt(r * r - dy * dy);
            for (int i = 0; i < w; ++i) {
                const float coverage = std::clamp(std::min(i, w - 1 - i) + 1.f - cut, 0.f, 1.f);
                Put(x + i, y + j, color, static_cast<int>(255 * coverage));
            }
        }
    }
    template <size_t N>
    void Text(const Glyph (&font)[N], std::string_view label, int cx, int baseline, int limit,
              u32 color) {
        std::array<const Glyph*, 64> line{};
        int length = 0;
        size_t count = 0;
        for (unsigned char ch : label) {
            const auto it =
                std::find_if(font, font + N, [ch](const Glyph& g) { return g.code == ch; });
            if (it == font + N || count == line.size())
                continue;
            line[count++] = it;
            length += it->advance;
        }
        const float scale = std::min(1.f, static_cast<float>(limit) / std::max(1, length));
        int pen = 0;
        for (size_t k = 0; k < count; ++k) {
            const auto& g = *line[k];
            int pos = 0;
            for (auto run = g.runs; pos < g.width * g.height; ++run) {
                const auto byte = static_cast<u8>(*run);
                const int end = pos + 1 + (byte >> 4);
                const int alpha = (byte & 15) * 17;
                if (!alpha) {
                    pos = end;
                    continue;
                }
                for (; pos < end; ++pos) {
                    const int x = pen + g.x + pos % g.width;
                    Put(cx + static_cast<int>(std::round((x - length / 2) * scale)),
                        baseline + g.y + pos / g.width, color, alpha);
                }
            }
            pen += g.advance;
        }
    }
    void Action(int i, int x, int y) {
        constexpr std::string_view labels[] = {"Fight", "Bag", "Pok\351mon", "Run"};
        Button(i, x, y, 306, labels[i], Palette().actions[i]);
    }
    void DisabledButton(int x, int y, std::string_view label) {
        Round(x, y, 306, 96, 17, 0xa9bbc3, 0x91a6b1);
        Round(x+2, y+2, 302, 92, 15, 0xe8eff2, 0xd1dce1);
        Text(font40, label, x+153, y+61, 268, 0x526773);
    }
    void Button(int i, int x, int y, int w, std::string_view label, u32 c) {
        const u32 dark = Mix(c, 0x16202a, 65);
        Round(x, y, w, 96, 17, dark, dark);
        Round(x + 3, y + 3, w - 6, 90, 14, Mix(c, 0xffffff, 48), c);
        Round(x + 7, y + 6, w - 14, 40, 11, Mix(c, 0xffffff, 83), Mix(c, 0xffffff, 49));
        if (i == key.selected) {
            Round(x + 4, y + 4, w - 8, 88, 13, 0xffffff, 0xffffff);
            const u32 fill = key.pressed ? dark : c;
            Round(x + 8, y + 8, w - 16, 80, 10, Mix(fill, 0xffffff, 70), fill);
        }
        Text(font40, label, x + w / 2, y + 63, 268, Mix(dark, 0x000000, 70));
        Text(font40, label, x + w / 2, y + 61, 268, 0xffffff);
    }
    static u32 TypeColor(std::string_view type) {
        constexpr std::string_view types[] = {"NORMAL",  "FIRE",     "WATER",  "GRASS",  "ELECTRIC",
                                              "ICE",     "FIGHTING", "POISON", "GROUND", "FLYING",
                                              "PSYCHIC", "BUG",      "ROCK",   "GHOST",  "DRAGON",
                                              "DARK",    "STEEL",    "FAIRY"};
        constexpr u32 colors[] = {0x77796f, 0xd7461d, 0x3179c2, 0x46963b, 0xbb890f, 0x3299aa,
                                  0xad4131, 0x96469d, 0xad7938, 0x7579c4, 0xd74476, 0x899626,
                                  0x958448, 0x695393, 0x684ac7, 0x594b48, 0x687e92, 0xc76495};
        for (size_t i = 0; i < std::size(types); ++i)
            if (type == types[i])
                return colors[i];
        return colors[0];
    }
    void Slot(int i, int x, int y) {
        const auto record = key.records[i];
        const bool selected = i == key.selected;
        const u32 border = selected ? (key.pressed ? Palette().rim : Palette().focus) : 0x858d91;
        Round(x, y, 306, 96, 17, border, border);
        if (!record) {
            Round(x + 2, y + 2, 302, 92, 15, 0xc4c9cd, 0xb9bec2);
            Round(x + 139, y + 46, 28, 4, 2, 0x8d9499, 0x8d9499);
            return;
        }
        const auto& move = metadata[record & 65535];
        const u32 c = TypeColor(move.type);
        const int pad = selected ? 4 : 2;
        const auto tint = move.type == "NORMAL" ? 0x928f84u : c;
        Round(x + pad, y + pad, 306 - pad * 2, 96 - pad * 2, 17 - pad, Mix(0xffffff, tint, 17),
              Mix(0xffffff, tint, 95));
        if (selected) {
            for (int j = -9; j <= 9; ++j)
                for (int a = 0; a < 14 - std::abs(j) * 3 / 2; ++a)
                    Put(x + 13 + a, y + 28 + j, border);
        }
        std::string name(move.name);
        for (size_t j = 1; j < name.size(); ++j)
            if (name[j - 1] != ' ' && name[j - 1] != '-' && name[j] >= 'A' && name[j] <= 'Z')
                name[j] += 'a' - 'A';
        Text(font40, name, x + 153, y + 40, 246, 0x283139);
        Round(x + 14, y + 51, 132, 35, 16, 0xffffff, 0xffffff);
        Round(x + 16, y + 53, 128, 31, 15, Mix(c, 0xffffff, 17), c);
        Text(font22, move.type, x + 80, y + 76, 116, 0xffffff);
        const auto pp =
            "PP " + std::to_string((record >> 16) & 255) + "/" + std::to_string(record >> 24);
        Text(font28, pp, x + 220, y + 78, 138, 0x35414a);
    }
};
} // namespace Mono3DS
