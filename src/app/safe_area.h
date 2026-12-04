//
// Pure safe-area transform helpers shared by Android layout and regression tests.
//
#ifndef PPLAY_SAFE_AREA_H
#define PPLAY_SAFE_AREA_H

#include <algorithm>
#include <cmath>

namespace pplay::SafeArea {

    struct Insets {
        float left = 0.0f;
        float top = 0.0f;
        float right = 0.0f;
        float bottom = 0.0f;
    };

    struct Transform {
        float offsetX = 0.0f;
        float offsetY = 0.0f;
        float scale = 1.0f;
    };

    struct Point {
        float x = 0.0f;
        float y = 0.0f;
    };

    // Uniformly fit the complete interface into the display's usable rectangle.
    inline Transform fit(float width, float height, const Insets &insets, bool enabled) {
        Transform result;
        if (!enabled || width <= 0.0f || height <= 0.0f) return result;

        const float left = std::clamp(insets.left, 0.0f, width * 0.45f);
        const float right = std::clamp(insets.right, 0.0f, width * 0.45f);
        const float top = std::clamp(insets.top, 0.0f, height * 0.45f);
        const float bottom = std::clamp(insets.bottom, 0.0f, height * 0.45f);
        const float availableWidth = width - left - right;
        const float availableHeight = height - top - bottom;
        if (availableWidth <= 0.0f || availableHeight <= 0.0f) return result;

        result.scale = std::min(availableWidth / width, availableHeight / height);
        if (!std::isfinite(result.scale) || result.scale <= 0.0f) return Transform{};
        result.offsetX = left + (availableWidth - width * result.scale) * 0.5f;
        result.offsetY = top + (availableHeight - height * result.scale) * 0.5f;
        return result;
    }

    // Convert Main logical parent coordinates into the fitted UI's local coordinates.
    inline Point toLogical(float x, float y, const Transform &transform) {
        if (transform.scale <= 0.0001f) return {x, y};
        return {(x - transform.offsetX) / transform.scale,
                (y - transform.offsetY) / transform.scale};
    }

} // namespace pplay::SafeArea

#endif // PPLAY_SAFE_AREA_H
