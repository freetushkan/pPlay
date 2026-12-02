#ifndef PPLAY_WAIT_OVERLAY_H
#define PPLAY_WAIT_OVERLAY_H

#include <string>
#include "cross2d/skeleton/sfml/RectangleShape.hpp"
#include "icon_sprite.h"

class Main;
class RoundRect;

class WaitOverlay : public c2d::Rectangle {
public:
    explicit WaitOverlay(Main *main);
    void show(const std::string &message);
    void hide();
    void onUpdate() override;

private:
    void layout();

    Main *main;
    c2d::RectangleShape *backdrop = nullptr;
    RoundRect *panel = nullptr;
    pplay::IconSprite *icon = nullptr;
    c2d::Text *messageText = nullptr;
    float textMaxWidth = -1;
    float iconSize = -1;
};

#endif // PPLAY_WAIT_OVERLAY_H
