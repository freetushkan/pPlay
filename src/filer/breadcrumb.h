//
// The current path as small blocks: root › dir › ... › current (its tail when too long).
//

#ifndef PPLAY_BREADCRUMB_H
#define PPLAY_BREADCRUMB_H

#include <array>
#include <string>
#include <vector>

#include "cross2d/c2d.h"

class Main;

class RoundRect;

class Breadcrumb : public c2d::Rectangle {

public:

    Breadcrumb(Main *main, const c2d::FloatRect &rect);

    void setPath(const std::string &path, bool force = false);
    void onUpdate() override;

    // the width left by the status bar: the path laid out again on a change
    void setWidth(float width);

    bool isMenuButtonAt(const c2d::Vector2f &position) const;
    bool pathAt(const c2d::Vector2f &position, std::string *target) const;

    enum class FocusOrigin { Filer, Details };
    bool isFocused() const { return focused; }
    bool setFocused(bool value, FocusOrigin origin = FocusOrigin::Filer);
    int getFocusIndex() const { return focusIndex; }
    FocusOrigin getFocusOrigin() const { return focusOrigin; }
    void setFocusIndex(int index);
    void moveFocus(int direction);
    bool isMenuFocused() const;
    bool focusedPath(std::string *target) const;

private:

    struct Entry {
        std::string label;
        std::string path;
    };

    // the shown names: the place (device / host), then the directories
    std::vector<Entry> split(const std::string &path) const;
    using Border = std::array<c2d::RectangleShape *, 4>;
    void createBorder(Border &border);
    void setBorder(const Border &border, const c2d::FloatRect &rect,
                   const c2d::Color &color, bool visible, float inset = 0.0f);
    void updateFocusBorders();
    int focusableCount() const;

    Main *main;
    std::string current;
    std::string catalogListKey, catalogListLabel;
    std::vector<c2d::Text *> names;
    std::vector<c2d::Text *> arrows;
    RoundRect *last = nullptr;
    RoundRect *menuButton = nullptr;
    std::vector<c2d::RectangleShape *> menuLines;
    std::vector<std::string> visibleTargets;
    Border focusBorder{};
    Border currentBorder{};
    Border menuBorder{};
    bool menuShown = false;
    bool focused = false;
    int focusIndex = -1;
    FocusOrigin focusOrigin = FocusOrigin::Filer;
};

#endif //PPLAY_BREADCRUMB_H
