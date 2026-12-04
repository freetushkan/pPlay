#ifndef PPLAY_SCROLL_STATE_H
#define PPLAY_SCROLL_STATE_H

#include <algorithm>
#include <cmath>

namespace pplay {

// Shared range, key/wheel/touch offset and scrollbar geometry for content views.
// The owner remains responsible for clipping and placing its content.
class ScrollState {
public:
    void configure(float contentExtent, float viewportExtent) {
        content = std::isfinite(contentExtent) ? std::max(0.0f, contentExtent) : 0.0f;
        viewport = std::isfinite(viewportExtent) ? std::max(0.0f, viewportExtent) : 0.0f;
        setOffset(offsetValue);
    }

    float setOffset(float value) {
        if (!std::isfinite(value)) value = 0.0f;
        offsetValue = std::max(0.0f, std::min(maxOffset(), value));
        return offsetValue;
    }

    float scrollBy(float delta) {
        return setOffset(offsetValue + (std::isfinite(delta) ? delta : 0.0f));
    }

    float offset() const { return offsetValue; }
    float maxOffset() const { return std::max(0.0f, content - viewport); }
    bool canScroll(float epsilon = 0.5f) const { return maxOffset() > epsilon; }

    float progressAt(float value) const {
        const float range = maxOffset();
        if (range <= 0.0f || !std::isfinite(value)) return 0.0f;
        return std::max(0.0f, std::min(range, value)) / range;
    }

    float thumbExtent(float trackExtent, float minimumExtent = 0.0f) const {
        const float track = std::max(0.0f, trackExtent);
        if (track <= 0.0f || content <= viewport || content <= 0.0f) return track;
        return std::min(track, std::max(std::max(0.0f, minimumExtent),
                                       track * viewport / content));
    }

    float thumbOffset(float trackExtent, float thumbExtent, float value) const {
        const float travel = std::max(0.0f, trackExtent - thumbExtent);
        return travel * progressAt(value);
    }

private:
    float content = 0.0f;
    float viewport = 0.0f;
    float offsetValue = 0.0f;
};

} // namespace pplay

#endif // PPLAY_SCROLL_STATE_H
