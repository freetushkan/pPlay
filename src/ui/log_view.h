//
// Settings > System > View log: the end of pplay.log, scrolled with the keys.
//

#ifndef PPLAY_LOG_VIEW_H
#define PPLAY_LOG_VIEW_H

#include <string>
#include <vector>
#include "cross2d/c2d.h"
#include "scroll_state.h"

class Main;
class RoundRect;

class LogView : public c2d::RectangleShape {

public:

    explicit LogView(Main *main);

    // read again, the last lines shown
    void show();

    bool onInput(c2d::Input::Player *players) override;

private:

    void load();

    void render();

    Main *main;
    RoundRect *box;
    c2d::Text *title;
    c2d::Text *body;
    c2d::Text *hint;
    c2d::RectangleShape *scrollBar;
    c2d::RectangleShape *backButton;
    c2d::Text *backText;
    std::vector<std::string> lines;
    pplay::ScrollState scrollState;
    int maxLines = 1;
    c2d::Vector2f bodySize;
    bool pointerDown = false;
    bool pointerDragging = false;
    c2d::Vector2f pointerStart;
    c2d::Vector2f pointerLast;
    float pointerScrollRemainder = 0;
};

#endif //PPLAY_LOG_VIEW_H
