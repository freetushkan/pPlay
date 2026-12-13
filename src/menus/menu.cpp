//
// Created by cpasjuste on 20/10/18.
//

#include <algorithm>
#include <cmath>

#include "main.h"
#include "menu.h"
#include "focus_navigator.h"
#include "menu_layout.h"
#include "text_wrap.h"
#include "round_rect.h"
#include "input_map.h"
#include "pointer_transform.h"

using namespace c2d;

static std::vector<Menu *> &menuRegistry() {
    // never destroyed: menus are deleted late, by the renderer destructor
    static auto *menus = new std::vector<Menu *>();
    return *menus;
}

Menu::Menu(Main *m, const c2d::FloatRect &rect, const std::string &_title, const std::vector<MenuItem> &items,
           bool left)
    : RectangleShape(rect), main(m) {
    // a rounded card, no border
    Menu::setFillColor(Color::Transparent);
    card = new RoundRect(Menu::getSize(), 16 * main->getMenuScaling().y);
    card->setFillColor({COLOR_BG.r, COLOR_BG.g, COLOR_BG.b, 245});
    card->setLayer(-2);
    Menu::add(card);

    highlight = new Highlight({Menu::getSize().x, itemHeight()});
    highlight->setOrigin(Origin::Left);
    highlight->setPosition(0, 0);
    Menu::add(highlight);

    current = new Highlight({Menu::getSize().x, itemHeight()}, Highlight::CursorPosition::Left);
    // the current value: the accent bar only
    current->setFillColor(COLOR_ACCENT, 0);
    current->setCursorColor(COLOR_ACCENT);
    current->setOrigin(Origin::Left);
    current->setPosition(0, 0);
    current->setLayer(-1);
    current->setVisibility(Visibility::Hidden);
    Menu::add(current);

    // on several lines when needed
    titleKey = _title;
    title = new Text("", main->getMenuFontSize(Main::FontSize::Big), main->getFont());
    title->setPosition(main->getMenuScaled(40, 40));
    title->setFillColor(COLOR_FONT);
    setTitleText(pplay::tr(_title));
    Menu::add(title);
    menuRegistry().push_back(this);

    setItems(items);

    // the height made to the items (fit()), the screen at most
    inset = rect.top;
    leftSide = left;
    appliedMenuScaling = main->getMenuScaling();
    if (left) {
        // as far from the left edge as from the top
        Menu::add(slide = new TweenPosition({-rect.width - rect.top, rect.top}, {rect.top, rect.top}, 0.2f));
    } else {
        // as far from the right edge as from the top
        Menu::add(slide = new TweenPosition({main->getSize().x, rect.top},
                                    {main->getSize().x - Menu::getSize().x - rect.top, rect.top}, 0.2f));
    }
    fit();
}

Menu::~Menu() {
    auto &menus = menuRegistry();
    menus.erase(std::remove(menus.begin(), menus.end(), this), menus.end());
}

const std::vector<Menu *> &Menu::all() {
    return menuRegistry();
}

bool Menu::routeInput(c2d::Input::Player *players) {
    auto &menus = menuRegistry();
    // Later-created menus are overlays of their parents (for example player submenus).
    for (auto it = menus.rbegin(); it != menus.rend(); ++it) {
        Menu *menu = *it;
        if (menu != nullptr && menu->isVisible()) {
            return menu->onInput(players);
        }
    }
    return false;
}

bool Menu::routeWheel(const Vector2f &position, int vertical, int horizontal) {
    auto &menus = menuRegistry();
    for (auto it = menus.rbegin(); it != menus.rend(); ++it) {
        Menu *menu = *it;
        if (menu == nullptr || !menu->isVisible()) continue;
        const auto pointer = pplay::PointerTransform::fromParent(position).child(*menu);
        if (pointer.contains(*menu)) return menu->scrollWheelAt(position, vertical, horizontal);
    }
    return false;
}

bool Menu::pointerOverVisibleMenu(const Vector2f &position) {
    auto &menus = menuRegistry();
    for (auto it = menus.rbegin(); it != menus.rend(); ++it) {
        Menu *menu = *it;
        if (menu == nullptr || !menu->isVisible()) continue;
        if (pplay::PointerTransform::fromParent(position).child(*menu).contains(*menu)) return true;
    }
    return false;
}

bool Menu::scrollWheelAt(const Vector2f &position, int vertical, int horizontal) {
    (void) horizontal;
    if (vertical == 0 || topButtonCount() <= visibleSlots()) return false;
    const auto pointer = pplay::PointerTransform::fromParent(position).child(*this);
    if (!pointer.contains(*this)) return false;
    const Vector2f local = pointer.localPosition();
    if (local.y < menuTop() || local.y >= menuBottom()) return false;
    const float height = itemHeight();
    const float previous = scrollOffset;
    const float maximum = static_cast<float>(std::max(0, topButtonCount() - visibleSlots())) * height;
    scrollOffset = std::max(0.0f, std::min(maximum,
        scrollOffset - static_cast<float>(vertical) * height * 3.0f));
    if (std::fabs(scrollOffset - previous) < 0.1f) return false;
    updateScroll();
    updateFocusHighlight();
    return true;
}

bool Menu::hasActiveSelectionPress() {
    for (Menu *menu : menuRegistry()) {
        if (menu != nullptr && menu->selectionPress.active) return true;
    }
    return false;
}

float Menu::menuTop() const {
    // under the title; when they fit, the items and the bottom ones (exit / stop, a row
    // apart) centered in the space left
    float top = title->getPosition().y + std::max((float) title->getCharacterSize(), title->getLocalBounds().height)
                + 56.0f * main->getMenuScaling().y;
    int bottomItems = 0, topItems = 0;
    for (auto *button: buttons) {
        bottomItems += button->item.position == MenuItem::Position::Bottom;
        topItems += button->item.enabled && button->item.position == MenuItem::Position::Top;
    }
    float area = getLocalBounds().height - pplay::MenuLayout::kBottomPadding * main->getMenuScaling().y - top;
    // from the first item center to the last one bottom
    float used = ((float) (topItems + bottomItems - 1) + (bottomItems > 0 ? 0.5f : 0)) * itemHeight() + itemHeight() / 2;
    return used <= area ? std::round(top + (area - used) / 2) : top;
}

float Menu::menuBottom() {
    // above the bottom items (exit, stop...)
    int bottomItems = 0;
    for (auto *button: buttons) {
        bottomItems += button->item.position == MenuItem::Position::Bottom;
    }
    return getSize().y - pplay::MenuLayout::kBottomPadding * main->getMenuScaling().y - (float) bottomItems * itemHeight();
}

float Menu::itemHeight() const {
    if (compact) {
        return std::round((float) main->getMenuFontSize(Main::FontSize::Small) * 1.7f);
    }
    return BUTTON_HEIGHT * main->getMenuScaling().y;
}

int Menu::visibleSlots() {
    return pplay::MenuLayout::visibleSlots(menuBottom() - menuTop(), itemHeight());
}

int Menu::topButtonCount() const {
    int count = 0;
    int previousGroup = 0;
    for (auto *button: buttons) {
        if (!button->item.enabled || button->item.position != MenuItem::Position::Top) {
            previousGroup = 0;
            continue;
        }
        const int group = button->item.rowGroup;
        if (group == 0 || group != previousGroup) count++;
        previousGroup = group;
    }
    return count;
}

int Menu::topIndexOf(int buttonIndex) const {
    int topIndex = 0;
    int previousGroup = 0;
    for (int i = 0; i < (int) buttons.size(); i++) {
        if (!buttons[i]->item.enabled || buttons[i]->item.position != MenuItem::Position::Top) {
            previousGroup = 0;
            continue;
        }
        const int group = buttons[i]->item.rowGroup;
        const bool sameRow = group != 0 && group == previousGroup;
        if (i == buttonIndex) {
            return sameRow ? std::max(0, topIndex - 1) : topIndex;
        }
        if (!sameRow) topIndex++;
        previousGroup = group;
    }
    return 0;
}

bool Menu::onInput(c2d::Input::Player *players) {
    unsigned int keys = players[0].buttons;
    // Build the same Main-logical -> menu -> button transform chain used by
    // every other interactive UI element.
    const pplay::PointerTransform menuPointer = pplay::PointerTransform::fromParent(players[0].touch).child(*this);

    // Recover from a lost mouse-up / finger-up event. Without this, a menu could
    // remain in pointer-capture mode and ignore every later click until reopened.
    if (pointerDown && !(keys & Input::Touch) && !(keys & pplay::InputMap::PointerUp)) {
        if (pointerSlider >= 0 && pointerSlider < (int) buttons.size()) {
            buttons[pointerSlider]->clearSliderPreview();
        }
        pointerDown = pointerDragging = false;
        pointerSlider = -1;
        pointerButton = -1;
        pointerWasSelected = false;
    }

    if (buttons.empty()) {
        pplay::KeyActivation::cancel(selectionPress);
        return true;
    }

    // Controller/keyboard A is a press gesture, not a repeatable navigation key:
    // activate once on release when short; consume a long press for future use.
    if (keys & Input::A) {
        if (pplay::KeyActivation::begin(selectionPress)) {
            selectionPressClock.restart();
        }
    }
    if (selectionPress.active) {
        const unsigned int inputButtons = main->getInput()->getButtons();
        const bool selectionHeld = (inputButtons & Input::A) != 0
            || pplay::InputMap::isButtonDown(Input::A);
        const auto activation = pplay::KeyActivation::update(
            selectionPress, selectionHeld, selectionPressClock.getElapsedTime().asMilliseconds());
        if (activation == pplay::KeyActivation::Action::ShortPress && isButtonSelectable(index)) {
            if (buttons[index]->item.slider >= 0) {
                onOptionSliderReset(&buttons[index]->item);
                buttons[index]->refreshValue();
            } else {
                onOptionSelection(&buttons[index]->item);
            }
        }
        // Keep repeated A events, the held interval and its release in this gesture.
        return true;
    }

    const bool pointerStarted = (keys & pplay::InputMap::PointerDown) != 0;
    if (pointerStarted) {
        // A fresh physical press always starts a new capture, even if the previous
        // mouse-up / finger-up was lost while a menu was hidden or a frame was skipped.
        if (pointerSlider >= 0 && pointerSlider < (int) buttons.size()) {
            buttons[pointerSlider]->clearSliderPreview();
        }
        pointerDown = pointerDragging = false;
        pointerSlider = -1;
        pointerButton = -1;
        pointerWasSelected = false;
    }

    if (keys & Input::Touch) {
        Vector2f touch = players[0].touch;
        if (!pointerDown || pointerStarted) {
            pointerDown = true;
            pointerDragging = false;
            pointerSlider = -1;
            pointerButton = -1;
            pointerWasSelected = false;
            pointerStart = pointerLast = touch;
            if (menuPointer.contains(*this)) {
                for (int i = 0; i < (int) buttons.size(); i++) {
                    const auto buttonPointer = menuPointer.child(*buttons[i]);
                    if (!isButtonSelectable(i) || !buttons[i]->isVisible()
                        || !buttons[i]->containsPointer(buttonPointer)) {
                        continue;
                    }
                    pointerButton = i;
                    pointerWasSelected = index == i;
                    index = i;
                    updateSelectionState();

                    // A slider row needs focus before its track accepts a pointer drag.
                    // The first tap only selects it; a later tap/drag previews a value.
                    const float part = buttons[i]->sliderPartAt(buttonPointer.localPosition());
                    if (buttons[i]->item.slider >= 0 && pointerWasSelected && part >= 0.0f) {
                        pointerSlider = i;
                        buttons[i]->setSliderPreview(part, onOptionSliderPreview(&buttons[i]->item, part));
                    }
                    updateFocusHighlight(true);
                    break;
                }
            }
        } else if (pointerSlider >= 0 && pointerSlider < (int) buttons.size()) {
            const float distance = touch.y - pointerStart.y;
            if (std::fabs(distance) > 12 * main->getMenuScaling().y
                || std::fabs(touch.x - pointerStart.x) > 12 * main->getMenuScaling().x) {
                pointerDragging = true;
            }
            const auto buttonPointer = menuPointer.child(*buttons[pointerSlider]);
            const float part = buttons[pointerSlider]->sliderPartAt(buttonPointer.localPosition(), true);
            buttons[pointerSlider]->setSliderPreview(
                    part, onOptionSliderPreview(&buttons[pointerSlider]->item, part));
            pointerLast = touch;
            return true;
        } else if (pointerButton >= 0 && pointerButton < (int) buttons.size()
                   && buttons[pointerButton]->item.slider >= 0) {
            // A first focus tap does not change the slider. A vertical swipe still
            // belongs to the menu's scroll container instead of being swallowed.
            const float dx = touch.x - pointerStart.x;
            const float dy = touch.y - pointerLast.y;
            const float distance = touch.y - pointerStart.y;
            const Vector2f scaling = main->getMenuScaling();
            pointerDragging = pointerDragging || std::fabs(dx) > 12 * scaling.x
                    || std::fabs(distance) > 12 * scaling.y;
            if (pointerDragging) {
                const float height = itemHeight();
                const float maxOffset = static_cast<float>(
                    std::max(0, topButtonCount() - visibleSlots())) * height;
                scrollOffset = std::max(0.0f, std::min(maxOffset, scrollOffset - dy));
                updateScroll();
            }
            pointerLast = touch;
            return true;
        } else {
            float dy = touch.y - pointerLast.y;
            float distance = touch.y - pointerStart.y;
            if (std::fabs(distance) > 12 * main->getMenuScaling().y
                || std::fabs(touch.x - pointerStart.x) > 12 * main->getMenuScaling().x) {
                // A horizontal drag across an immediate action row is still a drag,
                // not a click that should toggle the value on release.
                pointerDragging = true;
            }
            if (pointerDragging) {
                float height = itemHeight();
                float maxOffset = (float) std::max(0, topButtonCount() - visibleSlots()) * height;
                scrollOffset = std::max(0.0f, std::min(maxOffset, scrollOffset - dy));
                updateScroll();
            }
            pointerLast = touch;
        }
        return true;
    } else if (keys & pplay::InputMap::PointerUp) {
        bool dragged = pointerDragging;
        int button = pointerButton;
        int slider = pointerSlider;
        bool wasSelected = pointerWasSelected;
        pointerDown = false;
        pointerDragging = false;
        pointerSlider = -1;
        pointerButton = -1;
        pointerWasSelected = false;

        // Commit one value after the gesture. In particular, changing a menu scale
        // cannot move its own track underneath the pointer while that pointer is down.
        if (slider >= 0 && slider == button && slider < (int) buttons.size()) {
            MenuButton *sliderButton = buttons[slider];
            const auto buttonPointer = menuPointer.child(*sliderButton);
            const float part = sliderButton->sliderPartAt(buttonPointer.localPosition(), true);
            sliderButton->clearSliderPreview();
            if (isButtonSelectable(slider) && sliderButton->isVisible() && part >= 0.0f
                && onOptionSlider(&sliderButton->item, part)) {
                sliderButton->refreshValue();
                onOptionSliderEnd(&sliderButton->item);
            }
            return true;
        }

        if (!dragged) {
            if (button < 0) {
                if (!menuPointer.contains(*this)) {
                    onPointerBack();
                }
            } else if (button < (int) buttons.size() && isButtonSelectable(button)
                       && buttons[button]->isVisible()
                       && buttons[button]->containsPointer(menuPointer.child(*buttons[button]))) {
                MenuItem &item = buttons[button]->item;
                if (item.slider >= 0) {
                    const auto buttonPointer = menuPointer.child(*buttons[button]);
                    if (wasSelected && buttons[button]->isSliderResetAt(buttonPointer.localPosition())) {
                        onOptionSliderReset(&item);
                        buttons[button]->refreshValue();
                    }
                    // A second tap in the left part of a focused slider restores its default.
                } else if (item.opens || item.activateOnPointerDown || wasSelected) {
                    // An item whose sole purpose is opening a submenu transitions at once.
                    // Other actions require a second tap after the row received focus.
                    onOptionSelection(&item);
                }
                if (index >= 0 && index < (int) buttons.size()) {
                    updateFocusHighlight(true);
                }
            }
        }
        return true;
    } else if (keys & Input::Up) {
        moveSelection(-1);
        updateSelectionState();
    } else if (keys & Input::Down) {
        moveSelection(1);
        updateSelectionState();
    } else if (keys & (Input::Left | Input::Right) && isButtonSelectable(index)) {
        const int direction = (keys & Input::Right) ? 1 : -1;
        if (onOptionChange(&buttons[index]->item, direction)) {
            buttons[index]->refreshValue();
        } else {
            std::vector<const pplay::ControlItem *> items;
            items.reserve(buttons.size());
            for (const auto *button : buttons) items.push_back(&button->item);
            const int next = pplay::FocusNavigator::move(items, index,
                direction > 0 ? pplay::FocusDirection::Right : pplay::FocusDirection::Left, false);
            if (next != index) {
                index = next;
                updateSelectionState();
            }
        }
    }

    if (!skipEnsure) {
        ensureSelectionVisible();
    }
    skipEnsure = false;
    if (index >= 0 && index < (int) buttons.size()) {
        updateFocusHighlight();
    }

    return true;
}
void Menu::applyScale() {
    const Vector2f next = main->getMenuScaling();
    if (std::fabs(next.x - appliedMenuScaling.x) < 0.001f
        && std::fabs(next.y - appliedMenuScaling.y) < 0.001f) {
        return;
    }

    const float ratioX = next.x / std::max(0.001f, appliedMenuScaling.x);
    const float ratioY = next.y / std::max(0.001f, appliedMenuScaling.y);
    setSize(std::round(getSize().x * ratioX), getSize().y);
    inset *= ratioY;
    scrollOffset *= ratioY;
    appliedMenuScaling = next;

    title->setPosition(main->getMenuScaled(40, 40));
    setTitleText(pplay::tr(titleKey));
    highlight->resize({getSize().x, itemHeight()});
    current->resize({getSize().x, itemHeight()});

    delete card;
    card = new RoundRect(getSize(), 16 * next.y);
    card->setFillColor({COLOR_BG.r, COLOR_BG.g, COLOR_BG.b, 245});
    card->setLayer(-2);
    Menu::add(card);

    std::vector<MenuItem> items;
    items.reserve(buttons.size());
    for (auto *button: buttons) {
        items.push_back(button->item);
    }
    // Carry a live pointer capture across the button rebuild. This matters when a
    // menu-size slider is itself being dragged from the Interface category.
    const bool wasPointerDown = pointerDown;
    const bool wasPointerDragging = pointerDragging;
    const int capturedSlider = pointerSlider;
    const int capturedButton = pointerButton;
    const bool selectedBeforePress = pointerWasSelected;
    const Vector2f capturedStart = pointerStart;
    const Vector2f capturedLast = pointerLast;

    setItems(items);
    pointerDown = wasPointerDown;
    pointerDragging = wasPointerDragging;
    pointerSlider = capturedSlider;
    pointerButton = capturedButton;
    pointerWasSelected = selectedBeforePress;
    pointerStart = capturedStart;
    pointerLast = capturedLast;
    updateSelectionHighlight();
}

void Menu::setVisibility(c2d::Visibility visibility, bool tweenPlay) {
    // hidden without the slide (menus created hidden, rebuilt on each file)
    C2DObject::setVisibility(visibility, tweenPlay || visibility == Visibility::Visible);
    if (visibility != Visibility::Visible) {
        pplay::KeyActivation::cancel(selectionPress);
        if (pointerSlider >= 0 && pointerSlider < (int) buttons.size()) {
            buttons[pointerSlider]->clearSliderPreview();
        }
        pointerDown = pointerDragging = false;
        pointerSlider = -1;
        pointerButton = -1;
        pointerWasSelected = false;
    }
    for (auto &button: buttons) {
        button->setVisibility(visibility, false);
    }
    if (visibility == Visibility::Visible) {
        // Items may have been reflowed while the menu was hidden (for example after
        // a DPI / UI-scale change). Keep the logical selection and realign its highlight
        // to the newly laid-out button instead of leaving it at the old screen position.
        if (buttons.empty()) {
            pointerDown = pointerDragging = false;
            pointerSlider = -1;
            pointerButton = -1;
            pointerWasSelected = false;
            return;
        }
        if (index < 0 || index >= (int) buttons.size()
            || !buttons[index]->item.enabled || !isButtonSelectable(index)) {
            index = findFirstSelectableIndex();
        }
        updateSelectionState();
        if (!skipEnsure) {
            ensureSelectionVisible();
        }
        skipEnsure = false;
        updateScroll();
        if (index >= 0 && index < (int) buttons.size()) {
            // Re-target the existing tween as well as the position. A tween left active
            // when the menu was hidden must not carry the highlight to its stale endpoint.
            updateFocusHighlight();
        }
    }
}

MenuItem *Menu::getSelection() {
    return &buttons[index]->item;
}

bool Menu::isButtonSelectable(int buttonIndex) const {
    return buttonIndex >= 0 && buttonIndex < (int) buttons.size()
           && buttons[buttonIndex]->item.enabled && buttons[buttonIndex]->item.selectable;
}

int Menu::findFirstSelectableIndex() const {
    for (int i = 0; i < (int) buttons.size(); i++) {
        if (isButtonSelectable(i)) {
            return i;
        }
    }
    return 0;
}

void Menu::moveSelection(int direction) {
    if (buttons.empty()) {
        return;
    }
    moveDirection = direction;
    moveWrapped = false;
    skipEnsure = false;

    std::vector<const pplay::ControlItem *> items;
    items.reserve(buttons.size());
    for (const auto *button : buttons) items.push_back(&button->item);
    const int next = pplay::FocusNavigator::move(items, index,
        direction > 0 ? pplay::FocusDirection::Down : pplay::FocusDirection::Up,
        !pplay::InputMap::isRepeat());

    if (next != index) {
        moveWrapped = (direction > 0 && next < index) || (direction < 0 && next > index);
        if (moveWrapped) {
            skipEnsure = true;
            scrollOffset = next == 0 ? 0
                : static_cast<float>(std::max(0, topButtonCount() - visibleSlots())) * itemHeight();
            updateScroll();
        }
        index = next;
    }
}

void Menu::updateScroll() {
    const float top = menuTop();
    const float bottom = menuBottom();
    const float height = itemHeight();
    const int startSlot = std::max(0, (int) (scrollOffset / height + 0.5f));

    int topIndex = 0;
    for (size_t i = 0; i < buttons.size();) {
        auto *first = buttons[i];
        if (first->item.position != MenuItem::Position::Top) {
            ++i;
            continue;
        }
        const int group = first->item.rowGroup;
        size_t end = i + 1;
        if (group != 0) {
            while (end < buttons.size() && buttons[end]->item.position == MenuItem::Position::Top &&
                   buttons[end]->item.rowGroup == group) ++end;
        }
        bool rowEnabled = false;
        for (size_t j = i; j < end; ++j) rowEnabled = rowEnabled || buttons[j]->item.enabled;
        const float y = top + (float) (topIndex - startSlot) * height;
        const float gap = group != 0 ? 8.0f * main->getMenuScaling().x : 0.0f;
        const float width = (getSize().x - gap * static_cast<float>(end - i - 1)) /
                            static_cast<float>(end - i);
        for (size_t j = i; j < end; ++j) {
            auto *button = buttons[j];
            if (!button->item.enabled) {
                button->setVisibility(Visibility::Hidden);
                continue;
            }
            const float x = group != 0 ? static_cast<float>(j - i) * (width + gap) : 0.0f;
            button->setPosition(x, y);
            button->setVisibility(rowEnabled && y + height > top && y < bottom
                                  ? Visibility::Visible : Visibility::Hidden);
        }
        if (rowEnabled) topIndex++;
        i = end;
    }

    // the bottom ones: half a row under the list when it fits, else at the bottom
    int bottomCount = 0;
    for (auto &button: buttons) {
        bottomCount += button->item.position == MenuItem::Position::Bottom;
    }
    float last = top + ((float) (topIndex + bottomCount) - 0.5f) * height;
    bool fits = last + height / 2 <= getSize().y - pplay::MenuLayout::kBottomPadding * main->getMenuScaling().y + 1;
    float lowest = fits ? last : getSize().y - pplay::MenuLayout::kBottomPadding * main->getMenuScaling().y;
    int k = 0;
    for (auto &button: buttons) {
        if (button->item.position == MenuItem::Position::Bottom) {
            button->setPosition(0, lowest - (float) k++ * height);
        }
    }
}

void Menu::ensureSelectionVisible() {
    if (buttons.empty() || buttons[index]->item.position != MenuItem::Position::Top) {
        return;
    }

    const float height = itemHeight();
    const int total = topButtonCount();
    const int selected = topIndexOf(index);
    const int slots = visibleSlots();
    const int maxStart = std::max(0, total - slots);
    const int start = std::max(0, std::min((int) (scrollOffset / height + 0.5f), maxStart));

    int wanted = start;
    if (total <= slots) {
        wanted = 0;
    } else if (moveWrapped) {
        wanted = moveDirection > 0 ? 0 : maxStart;
    } else if (moveDirection > 0) {
        // one more item seen below the selection
        if (selected >= start + std::max(0, slots - 1)) {
            wanted = selected - std::max(0, slots - 2);
        }
        if (selected >= total - 1) {
            wanted = maxStart;
        }
    } else if (moveDirection < 0) {
        if (selected <= start) {
            wanted = std::max(0, selected - 1);
        }
    } else if (selected < start) {
        wanted = selected;
    } else if (selected >= start + slots) {
        wanted = selected - slots + 1;
    }

    scrollOffset = (float) std::max(0, std::min(wanted, maxStart)) * height;
    updateScroll();
}

void Menu::updateSelectionState() {
    for (int i = 0; i < (int) buttons.size(); i++) {
        buttons[i]->selected = i == index;
    }
}

bool Menu::hasPointerCapture() const {
    return pointerDown;
}

void Menu::updateFocusHighlight(bool snap) {
    if (highlight == nullptr) return;
    if (buttons.empty() || index < 0 || index >= (int) buttons.size()) {
        highlight->resize({getSize().x, itemHeight()});
        highlight->setPosition(0, menuTop());
        return;
    }

    MenuButton *button = buttons[index];
    const bool grouped = button->item.rowGroup != 0;
    const c2d::Vector2f size{grouped ? button->getSize().x : getSize().x, itemHeight()};
    if (highlight->getSize().x != size.x || highlight->getSize().y != size.y) {
        highlight->resize(size);
    }
    const auto position = button->getPosition();
    const c2d::Vector2f target{grouped ? position.x : 0.0f, position.y};
    if (snap && !grouped) {
        // Keep the established full-row snap path for ordinary menu items.
        highlight->snapTo({0, buttons[index]->getPosition().y});
    } else if (snap) {
        highlight->snapTo(target);
    } else {
        highlight->tweenTo(target);
    }
}

void Menu::showCurrent(MenuButton *button) {
    current->setVisibility(button->isVisible() ? Visibility::Visible : Visibility::Hidden);
    current->tweenTo(button->getPosition());
}

void Menu::hideCurrent() {
    current->setVisibility(Visibility::Hidden);
}

void Menu::onUpdate() {
    highlight->setFillColor(COLOR_HIGHLIGHT);
    highlight->setCursorColor(COLOR_ACCENT);
    current->setFillColor(COLOR_ACCENT, 0);
    current->setCursorColor(COLOR_ACCENT);
    RectangleShape::onUpdate();
}

void Menu::setItems(const std::vector<MenuItem> &list) {
    pplay::KeyActivation::cancel(selectionPress);
    // Keep the current item across a rebuild. Main-menu module lists are rebuilt when
    // networks or availability change; using the old numeric index can point at a
    // completely different row (or the title area after the layout changes).
    std::string selectedName;
    int selectedId = 0;
    if (index >= 0 && index < (int) buttons.size()) {
        selectedName = buttons[index]->item.name;
        selectedId = buttons[index]->item.id;
    }

    // the bottom ones (exit, stop) last in the list: no footer
    std::vector<MenuItem> items;
    for (int bottom = 0; bottom < 2; bottom++) {
        for (auto &item: list) {
            if ((item.position == MenuItem::Position::Bottom) == (bottom == 1)) {
                items.push_back(item);
                items.back().position = MenuItem::Position::Top;
            }
        }
    }
    pointerDown = pointerDragging = false;
    pointerSlider = -1;
    pointerButton = -1;
    pointerWasSelected = false;
    for (auto *button: buttons) {
        delete (button);
    }
    buttons.clear();

    const float height = itemHeight();
    const unsigned int fontSize = main->getMenuFontSize(compact ? Main::FontSize::Small : Main::FontSize::Medium);
    FloatRect top = {0, menuTop(), Menu::getSize().x, height};
    FloatRect bottom = {0, Menu::getSize().y - pplay::MenuLayout::kBottomPadding * main->getMenuScaling().y, Menu::getSize().x, height};
    for (size_t i = 0; i < items.size();) {
        const auto &item = items[i];
        FloatRect &rect = item.position == MenuItem::Position::Top ? top : bottom;
        const int group = item.rowGroup;
        size_t end = i + 1;
        if (item.position == MenuItem::Position::Top && group != 0) {
            while (end < items.size() && items[end].position == MenuItem::Position::Top &&
                   items[end].rowGroup == group) ++end;
        }
        const size_t count = end - i;
        const float gap = group != 0 ? 8.0f * main->getMenuScaling().x : 0.0f;
        const float width = (rect.width - gap * static_cast<float>(count - 1)) /
                            static_cast<float>(count);
        for (size_t j = i; j < end; ++j) {
            FloatRect cell = rect;
            if (group != 0) {
                cell.left = rect.left + static_cast<float>(j - i) * (width + gap);
                cell.width = width;
            }
            auto *button = new MenuButton(main, items[j], cell, fontSize);
            Menu::add(button);
            buttons.push_back(button);
        }
        rect.top += item.position == MenuItem::Position::Top ? height : -height;
        i = end;
    }

    index = findFirstSelectableIndex();
    // Prefer the stable id + name pair; fall back to the name if an id was renumbered.
    bool restored = false;
    if (!selectedName.empty()) {
        for (int i = 0; i < (int) buttons.size(); i++) {
            if (isButtonSelectable(i) && buttons[i]->item.name == selectedName
                && buttons[i]->item.id == selectedId) {
                index = i;
                restored = true;
                break;
            }
        }
        if (!restored) {
            for (int i = 0; i < (int) buttons.size(); i++) {
                if (isButtonSelectable(i) && buttons[i]->item.name == selectedName) {
                    index = i;
                    restored = true;
                    break;
                }
            }
        }
    }
    updateSelectionState();
    moveDirection = 0;
    moveWrapped = false;
    skipEnsure = false;
    fit();
    ensureSelectionVisible();
    updateScroll();
    if (!buttons.empty()) {
        updateFocusHighlight();
    } else {
        highlight->resize({getSize().x, itemHeight()});
        highlight->setPosition(0, menuTop());
    }
}
void Menu::fit() {
    // as high as the title and the items (the bottom ones half a row apart), centered
    const float sc = main->getMenuScaling().y, h = itemHeight();
    int topItems = 0, bottomItems = 0;
    int previousTopGroup = 0;
    for (auto *button: buttons) {
        if (button->item.enabled && button->item.position == MenuItem::Position::Top) {
            const int group = button->item.rowGroup;
            if (group == 0 || group != previousTopGroup) topItems++;
            previousTopGroup = group;
        } else if (button->item.position == MenuItem::Position::Top) {
            previousTopGroup = 0;
        }
        bottomItems += button->item.position == MenuItem::Position::Bottom;
    }
    float titleBottom = title->getPosition().y + std::max((float) title->getCharacterSize(), title->getLocalBounds().height);
    float needed = titleBottom + 56 * sc + ((float) (topItems + bottomItems) + (bottomItems > 0 ? 0.5f : 0)) * h
                   + pplay::MenuLayout::kBottomPadding * sc - h / 2;
    float height = std::round(std::min(needed, main->getSize().y - 2 * inset));
    float y = std::round((main->getSize().y - height) / 2);
    setSize(getSize().x, height);
    card->setSize(getSize().x, height);
    float x = leftSide ? inset : main->getSize().x - getSize().x - inset;
    if (slide == nullptr) {
        return;
    }
    slide->setFromTo({leftSide ? -getSize().x - inset : main->getSize().x, y}, {x, y}, 0.2f);
    if (isVisible()) {
        setPosition(x, y);
    }
}

void Menu::setSide(bool left) {
    if (leftSide == left) {
        return;
    }
    leftSide = left;
    fit();
}

void Menu::setCompact(bool value) {
    if (compact == value) {
        return;
    }
    compact = value;
    for (auto *h: {highlight, current}) {
        h->resize({getSize().x, itemHeight()});
        // the origin offset is computed from the size
        h->setOrigin(Origin::Left);
    }
    std::vector<MenuItem> items;
    for (auto *button: buttons) {
        items.push_back(button->item);
    }
    setItems(items);
}

void Menu::setTitle(const std::string &_title) {
    titleKey = _title;
    setTitleText(pplay::tr(titleKey));
}

void Menu::setTitleText(const std::string &text) {
    // the same margins on both sides
    float width = getSize().x - 32 * main->getMenuScaling().x * 2;
    // smaller when a word doesn't fit (not cut)
    unsigned int size = main->getMenuFontSize(Main::FontSize::Big);
    unsigned int minSize = main->getMenuFontSize(Main::FontSize::Small);
    for (bool fits = false; !fits && size > minSize; size -= fits ? 0 : 1) {
        fits = true;
        size_t start = 0;
        while (start <= text.size() && fits) {
            size_t end = std::min(text.find(' ', start), text.size());
            fits = pplay::TextWrap::width(main->getFont(), size, text.substr(start, end - start)) <= width;
            start = end + 1;
        }
    }
    title->setCharacterSize(size);
    title->setString(pplay::TextWrap::wrap(main->getFont(), size, text, width, false));
}

void Menu::retranslate() {
    setTitleText(pplay::tr(titleKey));
    for (auto *button: buttons) {
        button->refreshText();
    }
}

void Menu::select(const std::string &name) {
    for (size_t i = 0; i < buttons.size(); i++) {
        if (buttons[i]->item.name == name && isButtonSelectable((int) i)) {
            index = (int) i;
            updateSelectionState();
            ensureSelectionVisible();
            updateScroll();
            updateFocusHighlight();
            return;
        }
    }
}

void Menu::selectId(int id) {
    for (size_t i = 0; i < buttons.size(); i++) {
        if (buttons[i]->item.id == id && isButtonSelectable((int) i) && buttons[i]->item.enabled) {
            index = (int) i;
            updateSelectionState();
            ensureSelectionVisible();
            updateScroll();
            updateFocusHighlight();
            return;
        }
    }
}

void Menu::reset() {
    pointerDown = pointerDragging = false;
    pointerSlider = -1;
    pointerButton = -1;
    pointerWasSelected = false;
    index = findFirstSelectableIndex();
    updateSelectionState();
    scrollOffset = 0.0f;
    moveDirection = 0;
    moveWrapped = false;
    skipEnsure = false;
    updateScroll();
    if (!buttons.empty()) {
        updateFocusHighlight();
    }
}
