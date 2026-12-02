#ifndef PPLAY_MODAL_BOUNDS_H
#define PPLAY_MODAL_BOUNDS_H

#include <algorithm>
#include <array>

namespace pplay::ModalBounds {

    struct Rect {
        float left = 0.0f;
        float top = 0.0f;
        float width = 0.0f;
        float height = 0.0f;
    };

    // Axis-aligned extent of the four corners after the widget transform has
    // already been composed into its parent's coordinate space.
    template <typename Point>
    Rect fromCorners(const std::array<Point, 4> &corners) noexcept {
        float left = corners[0].x;
        float right = corners[0].x;
        float top = corners[0].y;
        float bottom = corners[0].y;
        for (const auto &point : corners) {
            left = std::min(left, static_cast<float>(point.x));
            right = std::max(right, static_cast<float>(point.x));
            top = std::min(top, static_cast<float>(point.y));
            bottom = std::max(bottom, static_cast<float>(point.y));
        }
        return {left, top, right - left, bottom - top};
    }

} // namespace pplay::ModalBounds

#endif // PPLAY_MODAL_BOUNDS_H
