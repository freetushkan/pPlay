#pragma once

#include <algorithm>
#include <cmath>

namespace pplay::MenuLayout {

inline constexpr float kBottomPadding = 16.0f;

// fit() rounds the panel height and first row position to whole logical pixels.
// Account for at most one pixel of combined rounding when deciding whether the
// last row fits; otherwise a compact menu can incorrectly lose one visible slot.
inline int visibleSlots(float available, float itemHeight) {
    if (!std::isfinite(available) || !std::isfinite(itemHeight) || itemHeight <= 0.0f) {
        return 1;
    }

    const float lastRowCenter = available - itemHeight / 2.0f;
    const int slots = (int) std::floor((lastRowCenter + 1.0f) / itemHeight) + 1;
    return std::max(1, slots);
}

} // namespace pplay::MenuLayout
