// Mono3DS contributors, GPL-3.0-or-later
#pragma once

#include <atomic>
#include <cstdint>

namespace MonoInput {
// Evidence of an actionable interface, not a guest CPU sleep detector.
// Only an explicit prompt may own controls. Neither a static screen nor
// repeated reads of the input device establish a wait.
enum class Wait : unsigned char { Unknown, Choice, Moves, Keyboard, Touch, Possible };
inline const char* Name(Wait w) {
    constexpr const char* names[]{"unknown","choice","moves","keyboard","touch","possible"};
    return names[static_cast<unsigned>(w)];
}
struct Tracker {
    Wait current{};
    std::uint32_t previous{}, origin{}, destination{};
    unsigned stable{}, budget{};
    bool tracking{}, last_down{}, pair{};
    // Look for a reversible selection response. Require a settled panel before
    // each edge and a return to the same panel on another input. No history
    // survives an unsolicited change. This is diagnostic evidence only.
    Wait Observe(Wait prompt, std::uint32_t panel, bool input, bool touch, bool visible) {
        const bool edge = input && !last_down;
        last_down = input;
        if (!visible || prompt != Wait::Unknown) {
            tracking = pair = false;
            stable = budget = 0;
            return current = prompt;
        }
        if (tracking && edge && stable >= 3)
            budget = 8;
        if (!tracking || panel != previous) {
            if (tracking && budget) {
                const bool reverse = pair && destination == previous && origin == panel;
                origin = previous;
                destination = panel;
                pair = true;
                current = reverse ? Wait::Possible : Wait::Unknown;
            } else {
                pair = false;
                current = Wait::Unknown;
            }
            tracking = true;
            previous = panel;
            stable = budget = 0;
        } else if (stable < 3) {
            ++stable;
        }
        if (budget)
            --budget;
        if (touch)
            current = Wait::Touch;
        else if (current == Wait::Touch)
            current = Wait::Unknown;
        return current;
    }
};
// 3DS HID and presentation can run on different threads.
inline std::atomic_bool touching{}, cancel_move{};
inline std::atomic_uint edges{};
inline std::atomic<Wait> observed{};
} // namespace MonoInput
