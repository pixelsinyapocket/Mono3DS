// Mono3DS contributors, GPLv3 or later. See LICENSE.txt.
#include <algorithm>
#include <charconv>
#include <set>
#include <fmt/format.h>
#include "common/file_util.h"
#include "core/frontend/mono_panel.h"
#include "core/frontend/mono_presentation.h"

namespace Mono3DS {
namespace {
using View = std::string_view;
constexpr std::array<View, 4> modes{"auto", "primary", "overlay", "dual"};
constexpr std::array<int, Count> low{0, 0, 40, 20, 70, 0, 0, 0, 0, 0, 18, 30, 0, 0};
constexpr std::array<int, Count> high{3, 5, 100, 100, 130, 5, 2, 4, 1, 3, 42, 100, 1, 1};

View Take(View& text, char delimiter) {
    const auto end = text.find(delimiter);
    const auto part = text.substr(0, end);
    text = end == View::npos ? View{} : text.substr(end + 1);
    return part;
}

template <typename T>
bool Number(View text, T& out, int radix = 10) {
    if (text.empty() || text.front() == '-' || (radix == 16 && text.size() != 16))
        return false;
    const auto last = text.data() + text.size();
    const auto result = std::from_chars(text.data(), last, out, radix);
    return result.ec == std::errc{} && result.ptr == last;
}
} // namespace

bool PresentationProfile::Supports(BuildId id) const {
    return std::find(builds.begin(), builds.end(), id) != builds.end();
}

std::optional<PresentationProfile> ParseProfile(View data) {
    if (data.empty() || data.size() > MaxProfileBytes)
        return {};
    PresentationProfile p;
    for (int i = 0; i < Count; ++i)
        p.values[i] = options[i].GetDefault();
    std::set<View> seen;
    while (!data.empty()) {
        auto value = Take(data, '\n');
        if (value.ends_with('\r'))
            value.remove_suffix(1);
        if (value.empty())
            continue;
        if (value.size() > 160 || value.back() == ',' ||
            !std::all_of(value.begin(), value.end(), [](char ch) { return ch >= 32 && ch <= 126; }))
            return {};
        const auto key = Take(value, '=');
        if (value.empty() || value.front() == ' ' || value.back() == ' ' ||
            (key != "build" && !seen.insert(key).second))
            return {};
        if (key == "format") {
            if (value != "Mono3DS-1")
                return {};
        } else if (key == "name" || key == "author" || key == "version") {
            if (value.size() > 64)
                return {};
            (key == "name" ? p.name : key == "author" ? p.author : p.version) = value;
        } else if (key == "build") {
            BuildId id;
            if (p.builds.size() >= 16 || !Number(Take(value, ','), id.title, 16) ||
                !Number(Take(value, ','), id.revision) || id.revision > 65535 ||
                !Number(value, id.text, 16) || !id.title || !id.text || p.Supports(id))
                return {};
            p.builds.push_back(id);
        } else if (key == "states") {
            p.states = 0;
            while (!value.empty()) {
                auto mode = Take(value, ',');
                auto it = std::find(modes.begin(), modes.end(), mode);
                if (it == modes.end())
                    return {};
                const unsigned bit = 1u << (it - modes.begin());
                if (p.states & bit)
                    return {};
                p.states |= bit;
            }
        } else if (key == "crop") {
            for (int& part : p.crop)
                if (!Number(Take(value, ','), part) || part > 320)
                    return {};
            const auto [x, y, w, h] = p.crop;
            if (!value.empty() || w < 8 || h < 8 || x + w > 320 || y + h > 240)
                return {};
        } else {
            int i = 0;
            while (i < Count && options[i].GetLabel() != key)
                ++i;
            if (i == Count || !Number(value, p.values[i]) || p.values[i] < low[i] ||
                p.values[i] > high[i])
                return {};
        }
    }
    constexpr int conflict[]{-1, -1, 4, 1, 0, 3};
    if (!seen.contains("format") || !seen.contains("mono_mode") || !seen.contains("states") ||
        p.name.empty() || p.author.empty() || p.version.empty() || p.builds.empty() ||
        !(p.states & (1u << p.values[Mode])) || p.values[Press] == conflict[p.values[Peek]])
        return {};
    return p;
}

std::string PresentationProfile::Encode() const {
    std::string out =
        fmt::format("format=Mono3DS-1\nname={}\nauthor={}\nversion={}\n", name, author, version);
    for (const auto& id : builds)
        out += fmt::format("build={:016X},{},{:016X}\n", id.title, id.revision, id.text);
    out += "states=";
    for (size_t i = 0; i < modes.size(); ++i)
        if (states & (1u << i)) {
            if (out.back() != '=')
                out += ',';
            out += modes[i];
        }
    out += fmt::format("\ncrop={},{},{},{}\n", crop[0], crop[1], crop[2], crop[3]);
    for (int i = 0; i < Count; ++i)
        out += fmt::format("{}={}\n", options[i].GetLabel(), values[i]);
    return out;
}

std::string ProfilePath(u64 title) {
    return fmt::format("{}custom/{:016X}.mono",
                       FileUtil::GetUserPath(FileUtil::UserPath::ConfigDir), title);
}

std::optional<PresentationProfile> ReadProfile(BuildId id) {
    if (!id.title || !id.text)
        return {};
    FileUtil::IOFile file(ProfilePath(id.title), "rb");
    if (!file.IsOpen())
        return {};
    const auto size = file.GetSize();
    if (!size || size > MaxProfileBytes + 10)
        return {};
    std::string data(static_cast<size_t>(size), '\0');
    if (file.ReadBytes(data.data(), data.size()) != data.size())
        return {};
    View body = data;
    const auto origin = Take(body, '\n');
    if (origin != "community" && origin != "custom")
        return {};
    auto p = ParseProfile(body);
    if (!p || !p->Supports(id))
        return {};
    p->community = origin == "community";
    return p;
}

void ActivateProfile(const PresentationProfile* profile) {
    external_active = false;
    profile_crop = 0;
    if (!profile) {
        layout_dirty = true;
        return;
    }
    for (int i = 0; i < Count; ++i)
        external_values[i] = profile->values[i];
    const auto [x, y, w, h] = profile->crop;
    if (w != 320 || h != 240)
        profile_crop = u64(x) | (u64(y) << 16) | (u64(w) << 32) | (u64(h) << 48);
    external_active = true;
    layout_dirty = true;
}
} // namespace Mono3DS
