#include <algorithm>
#include <cmath>

#include "slider_control.h"
#include "main.h"
#include "pointer_transform.h"
#include "round_rect.h"

using namespace c2d;

pplay::SliderControl::SliderControl(const Vector2f &factor)
    : RectangleShape({1.0f, 1.0f}), scale(factor) {
    setFillColor(Color::Transparent);
    setOutlineThickness(0);
    track = new RectangleShape({1.0f, std::max(2.0f, static_cast<float>(std::round(4.0f * scale.y)))});
    track->setOrigin(Origin::Left);
    track->setFillColor(Color(255, 255, 255, 40));
    add(track);

    fill = new RectangleShape({0.0f, track->getSize().y});
    fill->setFillColor(COLOR_ACCENT);
    track->add(fill);

    const float knobSize = std::max(6.0f, static_cast<float>(std::round(12.0f * scale.y)));
    knob = new RoundRect({knobSize, knobSize});
    knob->setOrigin(Origin::Center);
    knob->setFillColor(COLOR_WHITE);
    track->add(knob);
    updateVisual();
}

pplay::SliderControl::~SliderControl() {
    delete knob;
    delete fill;
    delete track;
}

void pplay::SliderControl::setBounds(float x, float y, float width, float height,
                                     float trackLeft, float trackWidth) {
    width = std::max(1.0f, width);
    height = std::max(1.0f, height);
    setPosition(x, y);
    setSize({width, height});
    track->setPosition(trackLeft, std::round(height / 2.0f));
    track->setSize({std::max(1.0f, trackWidth), track->getSize().y});
    updateVisual();
}

void pplay::SliderControl::setVisible(bool visible) {
    const auto visibility = visible ? Visibility::Visible : Visibility::Hidden;
    setVisibility(visibility, false);
    if (track != nullptr) track->setVisibility(visibility, false);
}

void pplay::SliderControl::setValue(float value) {
    currentValue = std::max(0.0f, std::min(1.0f, std::isfinite(value) ? value : 0.0f));
    previewActive = false;
    updateVisual();
}

void pplay::SliderControl::setPreview(float value) {
    previewValue = std::max(0.0f, std::min(1.0f, std::isfinite(value) ? value : 0.0f));
    previewActive = true;
    updateVisual();
}

void pplay::SliderControl::clearPreview() {
    if (!previewActive) return;
    previewActive = false;
    updateVisual();
}

float pplay::SliderControl::valueAt(const Vector2f &parentPosition, bool dragging) {
    if (!isSliderVisible() || getSize().x <= 0.0f) return -1.0f;
    const Vector2f local = pplay::PointerTransform::fromParent(parentPosition)
        .child(*this).localPosition();
    const float trackLeft = track->getPosition().x;
    const float trackWidth = track->getSize().x;
    if (trackWidth <= 0.0f) return -1.0f;
    if (!dragging && (local.x < 0.0f || local.y < 0.0f ||
                      local.x >= getSize().x || local.y >= getSize().y)) return -1.0f;
    const float tolerance = std::max(6.0f * scale.x, getSize().y * 0.22f);
    if (!dragging && (local.x < trackLeft - tolerance ||
                      local.x > trackLeft + trackWidth + tolerance)) return -1.0f;
    return std::max(0.0f, std::min(1.0f, (local.x - trackLeft) / trackWidth));
}

bool pplay::SliderControl::resetAt(const Vector2f &parentPosition) {
    if (!isSliderVisible()) return false;
    const Vector2f local = pplay::PointerTransform::fromParent(parentPosition)
        .child(*this).localPosition();
    if (local.x < 0.0f || local.y < 0.0f ||
        local.x >= getSize().x || local.y >= getSize().y) return false;
    const float tolerance = std::max(6.0f * scale.x, getSize().y * 0.22f);
    return local.x < track->getPosition().x - tolerance;
}

void pplay::SliderControl::updateVisual() {
    if (track == nullptr || fill == nullptr || knob == nullptr) return;
    const float part = previewActive ? previewValue : currentValue;
    const float width = track->getSize().x;
    fill->setSize({static_cast<float>(std::round(part * width)), fill->getSize().y});
    knob->setPosition(std::round(part * width), track->getSize().y / 2.0f);
}
