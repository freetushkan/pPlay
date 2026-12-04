#ifndef PPLAY_SLIDER_CONTROL_H
#define PPLAY_SLIDER_CONTROL_H

#include <algorithm>
#include <cmath>

#include "cross2d/c2d.h"

class RoundRect;

namespace pplay {

// Shared normalized slider track/knob control. It owns visuals and hit geometry;
// Menu and Dialog retain responsibility for focus, preview policy and commit.
class SliderControl : public c2d::RectangleShape {
public:
    explicit SliderControl(const c2d::Vector2f &scale);
    ~SliderControl() override;

    void setBounds(float x, float y, float width, float height,
                   float trackLeft, float trackWidth);
    void setVisible(bool visible);
    void setValue(float value);
    void setPreview(float value);
    void clearPreview();

    float valueAt(const c2d::Vector2f &parentPosition, bool dragging = false);
    bool resetAt(const c2d::Vector2f &parentPosition);
    bool isSliderVisible() const { return track != nullptr && track->isVisible(); }

private:
    void updateVisual();

    c2d::Vector2f scale;
    c2d::RectangleShape *track = nullptr;
    c2d::RectangleShape *fill = nullptr;
    RoundRect *knob = nullptr;
    float currentValue = 0.0f;
    float previewValue = 0.0f;
    bool previewActive = false;
};

} // namespace pplay

#endif // PPLAY_SLIDER_CONTROL_H
