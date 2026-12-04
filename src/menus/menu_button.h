//
// Created by cpasjuste on 20/10/18.
//

#ifndef PPLAY_MENU_BUTTON_H
#define PPLAY_MENU_BUTTON_H

#include <string>
#include "cross2d/c2d.h"
#include "control_item.h"
#include "clip_rect.h"
#include "icon_sprite.h"
#include "pointer_transform.h"
#include "slider_control.h"

class RoundRect;

class Main;

class MenuItem : public pplay::ControlItem {

public:

    enum class Position {
        Top,
        Bottom
    };

    MenuItem() = default;

    MenuItem(const std::string &name, const std::string &icon, const Position &position, int id = 0,
             bool selectable = true, const std::string &data_str = "", bool enabled = true)
        : pplay::ControlItem(name, {}, {}, id, selectable, enabled),
          icon(icon), position(position), data_str(data_str) {}

    // label, or the translated name (the menu key)
    std::string text() const;

    std::string icon;
    Position position = Position::Top;
    std::string data_str;
    // The value, identity and horizontal grouping are inherited from ControlItem.
    // The slider uses the same normalized 0..1 convention in Menu and Dialog.
    // a thin line above it (a group apart)
    bool line = false;
    float slider = -1;
    // opens a submenu ("›" without a value)
    bool opens = false;
    // Activate immediately on the first pointer/touch click without drawing a submenu chevron.
    bool activateOnPointerDown = false;
    // a column before the name, as wide as badgeChars digits (the same in all the items):
    // the badge (a number), or the icon when there is one
    std::string badge;
    int badgeChars = 0;
};

class MenuButton : public c2d::Rectangle {

public:

    MenuButton(Main *main, const MenuItem &item, const c2d::FloatRect &rect, unsigned int fontSize);

    // after item.name / item.label changes
    void refreshText();

    // after item.value / valueAccent / slider changes
    void refreshValue();

    // another skin icon (a network type changed)
    void setIcon(const std::string &name);

    // the line above it shown or not
    void setLine(bool shown);

    void onUpdate() override;

    // Hit testing receives the same local-transform chain used throughout the UI.
    bool containsPointer(const pplay::PointerTransform &pointer) const;
    // The normalized slider value at a point in this button's local coordinates.
    float sliderPartAt(const c2d::Vector2f &localPosition, bool dragging = false);
    void setSliderPreview(float part, const std::string &previewValue = {});
    bool isSliderResetAt(const c2d::Vector2f &localPosition);
    void clearSliderPreview();

    MenuItem item;
    pplay::IconSprite *icon = nullptr;
    c2d::RectangleShape *line = nullptr;

    c2d::Text *name = nullptr;
    bool selected = false;

private:

    void showStatic();

    void createSlider();

    void startScroll();

    c2d::Text *valueText = nullptr;
    c2d::Text *badgeText = nullptr;
    pplay::SliderControl *sliderControl = nullptr;
    bool sliderPreview = false;
    float sliderPreviewPart = 0.0f;
    std::string sliderPreviewValue;
    Main *mainRef = nullptr;
    c2d::Vector2f scaling;
    float iconSize = 0;
    float maxTextWidth = 0;
    // the text, clipped at maxTextWidth; scrolled when selected and too long
    c2d::Rectangle *clip = nullptr;
    bool scrollable = false;
    bool scrolling = false;
    bool scrollSelected = false;
    long long scrollStartMs = 0;
    float scrollCycle = 0;
    float scrollSpeed = 0;
};

#endif //PPLAY_MENU_BUTTON_H
