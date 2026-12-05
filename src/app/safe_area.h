//
// Horizontal safe-area layout helpers for Android.
//

#ifndef PPLAY_SAFE_AREA_H
#define PPLAY_SAFE_AREA_H

#include <algorithm>

namespace pplay::SafeArea {

    struct Layout {
        float offsetX = 0.0f;
        float width = 0.0f;
    };

    // Preserve the interface's original scale. Only reduce the logical width
    // and move its origin; vertical geometry and font sizes remain unchanged.
    inline Layout horizontal(float fullWidth, float left, float right) {
        if (fullWidth <= 0.0f) return {};
        left = std::clamp(left, 0.0f, fullWidth * 0.45f);
        right = std::clamp(right, 0.0f, fullWidth * 0.45f);
        return {left, std::max(1.0f, fullWidth - left - right)};
    }

    // SDL pointer coordinates are in full-screen logical space. Convert them
    // into the horizontally inset Main coordinate space.
    inline float toLogicalX(float x, const Layout &layout) {
        return x - layout.offsetX;
    }

} // namespace pplay::SafeArea

#endif // PPLAY_SAFE_AREA_H
