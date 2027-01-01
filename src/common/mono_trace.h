// Pixels inya pocket | GPL-3.0-or-later
#pragma once

#include <cstdlib>

namespace Mono3DS {
inline bool TraceState() {
    static const bool enabled = [] {
        const char* value = std::getenv("MONO_STATE_TRACE");
        return value && value[0] == '1' && value[1] == 0;
    }();
    return enabled;
}
} // namespace Mono3DS
