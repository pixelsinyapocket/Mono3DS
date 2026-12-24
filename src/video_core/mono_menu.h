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

struct MenuKey {
    Panel kind{};
    int selected{};
    bool pressed{};
    std::array<u32, 4> records{};
    int rows{};
    bool details{};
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

    bool Update(Panel kind) {
        const int selected = focus.load();
        MenuKey next{kind, selected, pressed_slot.load() == selected, {}};
        next.details = kind == Panel::Moves && move_details.load();
        if (kind == Panel::Pause)
            next.rows = pause_rows.load();
        if (kind == Panel::Moves)
            for (int i = 0; i < 4; ++i)
                next.records[i] = move_slots[i].load();
        if (key == next)
            return false;
        key = next;
        width = kind == Panel::Pause ? 416 : 640;
        height = kind == Panel::Pause ? PauseHeight(key.rows)
                                     : key.details ? DetailHeight : GridHeight;
        pixels.assign(width * height, 0);
        Round(0, 0, width, height, 22, 0x525c65, 0x434c56);
        Round(3, 3, width - 6, height - 6, 19, 0xf9fbfc, 0xc4cbd0);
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
        if (key.details && selected >= 0 && selected < 4) {
            const auto id = key.records[selected] & 0xffff;
            if (id && id < std::size(base_stats)) {
                const auto [power, accuracy] = base_stats[id];
                constexpr u32 ink = 0x35414a;
                Text(font22, "BASE", 89, 238, 62, ink);
                Text(font22, "POWER", 164, 238, 86, ink);
                Text(font22, "ACCURACY", 398, 238, 142, ink);
                if (power)
                    Text(font28, std::to_string(power), 247, 240, 65, ink);
                else
                    Round(237, 229, 20, 3, 1, ink, ink);
                if (accuracy)
                    Text(font28, std::to_string(accuracy) + "/100", 536, 240, 135, ink);
                else
                    Round(526, 229, 20, 3, 1, ink, ink);
            }
        }
        return true;
    }

private:
    MenuKey key{};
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
        std::array<const Glyph*, 32> line{};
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
        constexpr u32 colors[] = {0xda4948, 0xd79d2b, 0x50a960, 0x438ccb};
        Button(i, x, y, 306, labels[i], colors[i]);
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
        const u32 border = selected ? (key.pressed ? 0x125285 : 0x258bd1) : 0x858d91;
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
