//
// Details panel key hints / buttons.
//

#include <cmath>

#include "main.h"
#include "input_map.h"
#include "key_hints.h"
#include "skin.h"
#include "round_rect.h"
#include "pplay_config.h"
#include "platform.h"

using namespace c2d;

#define PAD_X 10
#define PAD_Y 4
#define GAP_X 10
#define GAP_Y 8

KeyHints::KeyHints(Main *m, float width) : Rectangle({width, 0}), main(m) {
#ifdef __ANDROID__
    autoGlyphsVisible = pplay::Platform::showAndroidKeyHintsByDefault();
    const int hintMode = m->getConfig()->getOption(OPT_ANDROID_SHOW_KEY_HINTS)->getInteger();
    glyphsVisible = !m->androidTouchModeEnabled() &&
                    (hintMode < 0 ? autoGlyphsVisible : hintMode != 0);
#endif
}

int KeyHints::idAt(int index) const {
    return index >= 0 && index < (int) hints.size() ? hints[index].id : 0;
}

int KeyHints::indexAt(const Vector2f &local) {
    // The caller has already transformed the pointer through Main -> Filer ->
    // DetailsView -> KeyHints. Children are laid out in this local coordinate space.
    for (int i = 0; i < (int) items.size(); i++) {
        if (!items[i]->isVisible() || hints[i].off) {
            continue;
        }
        const Vector2f itemPosition = items[i]->getPosition();
        const Vector2f itemSize = items[i]->getSize();
        if (local.x >= itemPosition.x && local.y >= itemPosition.y
            && local.x < itemPosition.x + itemSize.x && local.y < itemPosition.y + itemSize.y) {
            return i;
        }
    }
    return -1;
}

std::string KeyHints::actionAt(int index) const {
    return index >= 0 && index < (int) hints.size() ? hints[index].action : std::string();
}

int KeyHints::indexOfAction(const std::string &action) const {
    if (action.empty()) {
        return -1;
    }
    for (int i = 0; i < (int) hints.size(); i++) {
        if (!hints[i].off && hints[i].action == action) {
            return i;
        }
    }
    return -1;
}

int KeyHints::usable(int index, int direction) const {
    for (int i = index; i >= 0 && i < (int) hints.size(); i += direction) {
        if (!hints[i].off) {
            return i;
        }
    }
    return -1;
}

int KeyHints::neighbor(int index, int direction) {
    if (index < 0 || index >= (int) items.size()) {
        return -1;
    }
    float y = items[index]->getPosition().y;
    float x = items[index]->getPosition().x + items[index]->getSize().x / 2;
    // the next row y
    float rowY = -1;
    for (int i = 0; i < (int) items.size(); i++) {
        if (hints[i].off) {
            continue;
        }
        float iy = items[i]->getPosition().y;
        if ((direction < 0 && iy < y && (rowY < 0 || iy > rowY))
            || (direction > 0 && iy > y && (rowY < 0 || iy < rowY))) {
            rowY = iy;
        }
    }
    int best = -1;
    float bestDistance = 0;
    for (int i = 0; i < (int) items.size(); i++) {
        if (rowY < 0 || hints[i].off || items[i]->getPosition().y != rowY) {
            continue;
        }
        float distance = std::fabs(items[i]->getPosition().x + items[i]->getSize().x / 2 - x);
        if (best < 0 || distance < bestDistance) {
            best = i;
            bestDistance = distance;
        }
    }
    return best;
}

bool KeyHints::sameRow(int a, int b) const {
    int n = (int) items.size();
    return a >= 0 && b >= 0 && a < n && b < n && items[a]->getPosition().y == items[b]->getPosition().y;
}

void KeyHints::setHints(const std::vector<Hint> &list) {
    // the same, unless the language changed
    if (list == hints && language == pplay::I18n::current()) {
        return;
    }
    language = pplay::I18n::current();
    for (auto *item: items) {
        delete (item);
    }
    items.clear();
    texts.clear();
    icons.clear();
    hints = list;

    for (auto &hint: hints) {
        // rounded, as the other buttons
        auto *item = new RoundRect(Vector2f{1, 1}, std::round(6 * main->getScaling().y));
        // no keys: a button only
        c2d::Texture *glyph = hint.keys ? pplay::Skin::texture(pplay::InputMap::buttonIcon(hint.keys)) : nullptr;
        pplay::IconSprite *icon = nullptr;
        std::string label = pplay::tr(hint.action);
        if (glyph != nullptr) {
            icon = new pplay::IconSprite();
            item->add(icon);
        }
        auto *text = new C2DText(label, main->getFontSize(Main::FontSize::Small), main->getFont());
        item->add(text);
        KeyHints::add(item);
        items.push_back(item);
        texts.push_back(text);
        icons.push_back(icon);
    }
    if (focus >= (int) items.size()) {
        focus = (int) items.size() - 1;
    }
    layout();
    applyColors();
}

void KeyHints::setButtons(bool value) {
    buttons = value;
    if (!buttons) {
        focus = -1;
    }
    layout();
    applyColors();
}

void KeyHints::setFlatButtons(bool flat) {
    if (flatButtons == flat) return;
    flatButtons = flat;
    applyColors();
}

void KeyHints::setFocus(int index) {
    focus = index < (int) items.size() ? index : (int) items.size() - 1;
    applyColors();
}

void KeyHints::layout() {
    // plain hints: aligned with the panel texts
    Vector2f pad = main->getScaled(buttons ? PAD_X : 0, PAD_Y);
    Vector2f gap = main->getScaled(buttons ? GAP_X : GAP_X * 3, GAP_Y);
    // the same height for all, whatever their letters
    C2DText probe("Ay", main->getFontSize(Main::FontSize::Small), main->getFont());
    FloatRect ref = probe.getLocalBounds();
    float glyphHeight = std::round(ref.height * 1.3f);
    float itemHeight = glyphHeight + pad.y * 2;

    float x = 0, y = 0;
    for (size_t i = 0; i < items.size(); i++) {
        auto *item = items[i];
        auto *text = texts[i];
        // A keyless action is still a button; it simply has no controller glyph.
        bool shown = buttons || hints[i].keys == 0 || icons[i] != nullptr;
        item->setVisibility(shown ? Visibility::Visible : Visibility::Hidden);
        if (!shown) {
            continue;
        }
        const float itemPadX = buttons || hints[i].keys == 0
                                   ? std::round(PAD_X * main->getScaling().x) : 0;
        // the glyph a bit higher than the letters, then the action
        float iconWidth = 0;
        if (icons[i] != nullptr) {
            icons[i]->setIcon(pplay::InputMap::buttonIcon(hints[i].keys), glyphHeight);
            icons[i]->setVisibility(glyphsVisible ? Visibility::Visible : Visibility::Hidden);
            // Hidden glyphs must not reserve an empty column before the action label.
            if (glyphsVisible) {
                iconWidth = icons[i]->getSize().x + std::round(6 * main->getScaling().x);
                icons[i]->setPosition(itemPadX, std::round(pad.y));
            }
        }
        FloatRect bounds = text->getLocalBounds();
        float w = iconWidth + bounds.left + bounds.width + itemPadX * 2;
        if (x > 0 && x + w > getSize().x) {
            x = 0;
            y += itemHeight + gap.y;
        }
        item->setSize(w, itemHeight);
        item->setPosition(x, y);
        text->setPosition(itemPadX + iconWidth, std::round((itemHeight - ref.height) / 2 - ref.top));
        x += w + gap.x;
    }
    height = items.empty() ? 0 : y + itemHeight;
    setSize(getSize().x, height);
}

void KeyHints::applyColors() {
    for (int i = 0; i < (int) items.size(); i++) {
        auto *text = texts[i];
        // Keyless actions are still listed when unfocused, but keep the same quiet
        // text-only appearance as adjacent hints until the details panel is focused.
        const bool button = buttons;
        if (button && i == focus && !flatButtons) {
            // The default footer hints use a filled chip for the focused action.
            Color accent = COLOR_ACCENT;
            items[i]->setFillColor({(uint8_t) (accent.r * 0.78f), (uint8_t) (accent.g * 0.78f),
                                    (uint8_t) (accent.b * 0.78f), accent.a});
            text->setFillColor(COLOR_WHITE);
            if (icons[i] != nullptr) {
                icons[i]->setFillColor(COLOR_WHITE);
            }
        } else if (button && hints[i].off) {
            items[i]->setFillColor(Color::Transparent);
            text->setFillColor(COLOR_GRAY_LIGHT);
            if (icons[i] != nullptr) {
                icons[i]->setFillColor(COLOR_GRAY_LIGHT);
            }
        } else if (flatButtons) {
            // Details actions are intentionally text-first, matching the neighbouring
            // metadata rows instead of looking like a separate row of filled pills.
            items[i]->setFillColor(Color::Transparent);
            text->setFillColor(button && i == focus ? COLOR_ACCENT : (button ? COLOR_FONT : COLOR_GRAY_LIGHT));
            if (icons[i] != nullptr) {
                icons[i]->setFillColor(button && i == focus ? COLOR_ACCENT : (button ? COLOR_FONT : COLOR_GRAY_LIGHT));
            }
        } else {
            items[i]->setFillColor(button ? Color(255, 255, 255, 28) : Color::Transparent);
            text->setFillColor(button ? COLOR_FONT : COLOR_GRAY_LIGHT);
            if (icons[i] != nullptr) {
                icons[i]->setFillColor(button ? COLOR_FONT : COLOR_GRAY_LIGHT);
            }
        }
    }
}

void KeyHints::onUpdate() {
#ifdef __ANDROID__
    const int hintMode = main->getConfig()->getOption(OPT_ANDROID_SHOW_KEY_HINTS)->getInteger();
    const bool showGlyphs = !main->androidTouchModeEnabled() &&
                            (hintMode < 0 ? autoGlyphsVisible : hintMode != 0);
    if (showGlyphs != glyphsVisible) {
        glyphsVisible = showGlyphs;
        layout();
    }
#endif
    // the accent color may change
    if (COLOR_ACCENT.r != lastAccent.r || COLOR_ACCENT.g != lastAccent.g || COLOR_ACCENT.b != lastAccent.b) {
        lastAccent = COLOR_ACCENT;
        applyColors();
    }
    Rectangle::onUpdate();
}
