#ifndef PPLAY_SUBTITLE_POSITION_H
#define PPLAY_SUBTITLE_POSITION_H

#include <algorithm>
#include <cmath>

namespace pplay {
namespace SubtitlePosition {

// MPV sub-pos uses 100 at the bottom and 0 at the top. The user-facing offset
// is measured upward in display pixels from the bottom edge.
inline float fromBottomPixels(float offsetFromBottomPx, float osdTopPx,
                              float osdVisibility, float screenHeightPx) noexcept {
    if (!std::isfinite(screenHeightPx) || screenHeightPx <= 0.0f) {
        return 100.0f;
    }

    const float height = screenHeightPx;
    const float offset = std::isfinite(offsetFromBottomPx)
        ? std::clamp(offsetFromBottomPx, 0.0f, height) : 0.0f;
    const float visibility = std::isfinite(osdVisibility)
        ? std::clamp(osdVisibility, 0.0f, 1.0f) : 0.0f;
    const float top = std::isfinite(osdTopPx)
        ? std::clamp(osdTopPx, 0.0f, height) : height;

    const float subtitleBottom = height - offset;
    const float coveredPixels = std::max(0.0f, subtitleBottom - top);
    const float osdLift = coveredPixels * visibility;
    const float totalOffset = std::min(height, offset + osdLift);
    return 100.0f * (1.0f - totalOffset / height);
}

} // namespace SubtitlePosition
} // namespace pplay

#endif // PPLAY_SUBTITLE_POSITION_H
