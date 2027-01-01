// Mono3DS contributors, GPLv3 or later. See LICENSE.txt.
#pragma once

#include "common/common_types.h"

namespace Mono3DS {
// Capture identities do not imply native compatibility. Never dispatch the
// Kalos/Hoenn detector on the basis of a title or code fingerprint alone.
struct CaptureBuild {
    u64 title;
    u32 text_size;
    u64 text_id;
};

inline constexpr u64 SunTitle = 0x0004000000164800ULL;
inline constexpr CaptureBuild capture_builds[] = {
    {SunTitle, 0x4957a0, 0xac1940c8ea7992a6ULL}, // Sun
    {0x00040000001b5000ULL, 0x4b99f0, 0x7a4dc9bf0027610aULL}, // Ultra Sun
    {0x00040000001b5100ULL, 0x4b99f8, 0x45553d47b4218845ULL}, // Ultra Moon
    {0x000400000011c400ULL, 0x479604, 0x466920f849b94e6eULL}, // Omega Ruby
};

constexpr const CaptureBuild* FindCaptureBuild(u64 title) {
    for (const auto& build : capture_builds)
        if (build.title == title)
            return &build;
    return nullptr;
}
constexpr bool MatchesSun(u64 title, u32 revision, u64 text) {
    return title == SunTitle && revision == 0 && text == FindCaptureBuild(SunTitle)->text_id;
}
} // namespace Mono3DS
