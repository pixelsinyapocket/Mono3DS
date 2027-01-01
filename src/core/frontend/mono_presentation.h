// Mono3DS contributors, GPLv3 or later. See LICENSE.txt.
#pragma once

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include "common/mono_settings.h"

namespace Mono3DS {
struct BuildId {
    u64 title{};
    u32 revision{};
    u64 text{};
    bool operator==(const BuildId&) const = default;
};

struct PresentationProfile {
    std::string name, author, version;
    std::vector<BuildId> builds;
    std::array<int, Count> values{};
    std::array<int, 4> crop{0, 0, 320, 240};
    unsigned states = 15;
    bool community{};
    bool Supports(BuildId id) const;
    std::string Encode() const;
};

constexpr size_t MaxProfileBytes = 8192;
std::optional<PresentationProfile> ParseProfile(std::string_view data);
std::string ProfilePath(u64 title);
std::optional<PresentationProfile> ReadProfile(BuildId id);
void ActivateProfile(const PresentationProfile* profile);
inline BuildId running_build{};
inline std::atomic<u64> profile_crop{}, touch_crop{};
inline std::array<u32, 4> UnpackCrop(u64 packed) {
    return {static_cast<u32>(packed & 65535), static_cast<u32>((packed >> 16) & 65535),
            static_cast<u32>((packed >> 32) & 65535), static_cast<u32>(packed >> 48)};
}
} // namespace Mono3DS
