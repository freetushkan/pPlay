//
// Key hints of the details panel bottom. In the panel they are buttons too: TV
// remotes (CEC) have no square / triangle.
//

#ifndef PPLAY_KEY_HINTS_H
#define PPLAY_KEY_HINTS_H

#include <string>
#include <vector>
#include "cross2d/c2d.h"
#include "icon_sprite.h"

class Main;

class KeyHints : public c2d::Rectangle {

public:

    struct Hint {
        unsigned int keys = 0; // a glyph, or the key name
        std::string action;    // menu key, translated
        int id = 0;
        // dimmed, never focused
        bool off = false;

        bool operator==(const Hint &other) const {
            return keys == other.keys && action == other.action && id == other.id && off == other.off;
        }
    };

    KeyHints(Main *main, float width);

    // rebuilt on changes only
    void setHints(const std::vector<Hint> &hints);

    void setButtons(bool buttons);

    // Details actions share the flat, text-first style of adjacent panel content.
    void setFlatButtons(bool flat);

    // -1: none
    void setFocus(int index);

    int count() const { return (int) hints.size(); }

    int idAt(int index) const;
    const std::vector<Hint> &getHints() const { return hints; }
    bool glyphsAreVisible() const { return glyphsVisible; }

    int indexAt(const c2d::Vector2f &position);

    std::string actionAt(int index) const;
    int indexOfAction(const std::string &action) const;

    bool isOff(int index) const { return index >= 0 && index < (int) hints.size() && hints[index].off; }

    // the next one not off from index (itself too) in the direction, -1 if none
    int usable(int index, int direction) const;

    // the closest item of the row above (-1) or below (1), -1 if none
    int neighbor(int index, int direction);

    bool sameRow(int a, int b) const;

    float getHeight() const { return height; }

    void onUpdate() override;

private:

    void layout();

    void applyColors();

    Main *main;
    std::vector<Hint> hints;
    std::string language;
    std::vector<c2d::RectangleShape *> items;
    std::vector<c2d::Text *> texts;
    std::vector<pplay::IconSprite *> icons;
    bool buttons = false;
    bool flatButtons = false;
    bool glyphsVisible = true;
#ifdef __ANDROID__
    bool autoGlyphsVisible = true;
#endif
    int focus = -1;
    float height = 0;
    c2d::Color lastAccent;
};

#endif //PPLAY_KEY_HINTS_H
