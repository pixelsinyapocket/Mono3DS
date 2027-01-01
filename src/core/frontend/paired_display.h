// Pixels inya pocket | GPL-3.0-or-later
#pragma once

#include <atomic>

namespace Frontend {
inline std::atomic_bool force_dual{false};
inline std::atomic_bool paired_display{false}, paired_layout_dirty{false};
}
