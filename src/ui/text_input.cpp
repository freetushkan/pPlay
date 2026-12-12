#include <algorithm>
#include <cmath>
#include <utility>

#include "text_input.h"
#include "main.h"
#include "round_rect.h"
#include "input_map.h"
#include "keyboard.h"
#include "pointer_transform.h"
#include "text_editing.h"
#include "text_wrap.h"

using namespace c2d;

TextInput::TextInput(Main *owner, const std::string &hint, const std::string &initial,
                     size_t maximumLength, bool retainHistory,
                     TextInputNextFocused focusTarget)
    : RectangleShape({1.0f, 1.0f}), main(owner), placeholder(hint), value(initial),
      maxLength(maximumLength), historyEnabled(retainHistory), nextFocused(focusTarget) {
    setFillColor(Color::Transparent);
    setOutlineThickness(0);
    if (main == nullptr) return;

    fieldBackground = new RoundRect({1.0f, 1.0f}, 7.0f * main->getScaling().y);
    fieldBackground->setFillColor(Color(48, 52, 58));
    fieldBackground->setOutlineThickness(0);
    add(fieldBackground);
    fieldBackground->setLayer(0);

    label = new Text("", main->getFontSize(Main::FontSize::Medium), main->getFont());
    label->setFillColor(Color(230, 230, 230));
    label->setOutlineThickness(0);
    label->setOrigin(Origin::Left);
    add(label);
    label->setLayer(1);

    cursor = value.size();
    refreshText();
}

TextInput::~TextInput() {
    setFocused(false);
    clearSuggestionViews();
    delete label;
    delete fieldBackground;
}

void TextInput::setBounds(float x, float y, float width, float height) {
    const bool sizeChanged = std::fabs(fieldWidth - width) > 0.1f ||
        std::fabs(fieldHeight - height) > 0.1f;
    fieldWidth = std::max(1.0f, width);
    fieldHeight = std::max(1.0f, height);
    setPosition(x, y);
    setSize({fieldWidth, fieldHeight});
    if (fieldBackground != nullptr) {
        fieldBackground->setPosition(0.0f, 0.0f);
        fieldBackground->setSize({fieldWidth, fieldHeight});
    }
    const Vector2f scale = main != nullptr ? main->getScaling() : Vector2f{1.0f, 1.0f};
    suggestionHeight = std::max(18.0f * scale.y, fieldHeight * (2.0f / 3.0f));
    if (sizeChanged) rebuildSuggestionViews();
    refreshText();
}

void TextInput::setText(const std::string &textValue) {
    value = textValue;
    if (pplay::Keyboard::length(value) > maxLength) {
        while (!value.empty() && pplay::Keyboard::length(value) > maxLength) {
            value.erase(pplay::TextEditing::previousCharacter(value, value.size()));
        }
    }
    cursor = value.size();
    historyActive = false;
    suggestionOffset = 0;
    suggestionsVisible = focused && historyEnabled && !suggestions.empty();
    refreshText();
    updateSuggestionSelection();
}

void TextInput::setSuggestions(const std::vector<std::string> &entries) {
    if (!historyEnabled) return;
    std::vector<std::string> filtered;
    filtered.reserve(entries.size());
    for (const auto &entry : entries) {
        if (entry.empty()) continue;
        if (std::find(filtered.begin(), filtered.end(), entry) == filtered.end()) {
            filtered.push_back(entry);
        }
    }
    if (filtered == suggestions) {
        suggestionsVisible = focused && !suggestions.empty();
        updateSuggestionSelection();
        return;
    }
    suggestions = std::move(filtered);
    suggestionOffset = 0;
    if (suggestions.empty()) {
        historyActive = false;
        suggestionsVisible = false;
    } else if (focused) {
        suggestionsVisible = true;
    }
    selectedSuggestion = suggestions.empty()
        ? 0 : std::min(selectedSuggestion, static_cast<int>(suggestions.size()) - 1);
    rebuildSuggestionViews();
    updateSuggestionSelection();
}

void TextInput::hideSuggestions() {
    if (!suggestionsVisible && !historyActive) return;
    historyActive = false;
    suggestionsVisible = false;
    updateSuggestionSelection();
}

void TextInput::setFocused(bool active) {
    if (focused == active) return;
    focused = active;
    pplay::InputMap::setTextInputNavigation(focused);
    if (!focused) {
        historyActive = false;
        suggestionOffset = 0;
        suggestionsVisible = false;
    } else {
        suggestionsVisible = historyEnabled && !suggestions.empty();
    }
#if defined(__PS4__) || defined(__PS5__)
    // Sony IME is opened explicitly from the selected field; SDL text input
    // cannot prefill its native dialog.
    if (!focused) pplay::InputMap::setInlineTextInput(false);
#elif defined(__SWITCH__)
    // Switch's libnx keyboard is a blocking system dialog. Do not route it
    // through SDL_StartTextInput: SDL's inline path leaves the system keyboard
    // detached from this field and lets controller/touch events leak to Dialog.
    if (focused) requestKeyboard();
    else pplay::InputMap::setInlineTextInput(false);
#else
    pplay::InputMap::setInlineTextInput(focused);
#endif
    if (fieldBackground != nullptr) {
        fieldBackground->setFillColor(focused ? Color(48, 58, 70) : Color(48, 52, 58));
    }
    refreshText();
    updateSuggestionSelection();
}

bool TextInput::requestKeyboard() {
    if (!focused) return false;
#if defined(__SWITCH__)
    // Use libnx's modal swkbd rather than SDL's inline text-input overlay.
    // The blocking dialog owns Back, controller and touchscreen input until it
    // closes, so none of those events should reach the pPlay dialog afterwards.
    pplay::InputMap::setInlineTextInput(false);
    std::string edited = value;
    if (pplay::Keyboard::edit(placeholder, edited, false)) {
        // setText accepts an empty result: clearing the entire native field is valid.
        setText(edited);
    }
    if (main != nullptr && main->getInput() != nullptr) main->getInput()->clear();
    pplay::InputMap::takePending();
    pplay::InputMap::takeMissed();
    pplay::InputMap::takeTextInputEvents();
    // A touch that opened swkbd must not be re-used as a tap in the dialog
    // when the blocking system keyboard returns to the application.
    pplay::InputMap::consumePointerUntilRelease();
    return true;
#elif defined(__PS4__) || defined(__PS5__)
    std::string edited = value;
    if (pplay::Keyboard::edit(placeholder, edited, false)) {
        // setText accepts an empty result: clearing the entire native field is valid.
        setText(edited);
    }
    return true;
#else
    pplay::InputMap::setInlineTextInput(true);
    return false;
#endif
}

void TextInput::clearSuggestionViews() {
    for (auto &view : suggestionViews) {
        delete view.label;
        delete view.separator;
        delete view.background;
    }
    suggestionViews.clear();
}

void TextInput::rebuildSuggestionViews() {
    clearSuggestionViews();
    if (main == nullptr || suggestions.empty()) return;

    const Vector2f scale = main->getScaling();
    const float dividerHeight = std::max(1.0f, static_cast<float>(std::round(scale.y)));
    const unsigned int fontSize = main->getFontSize(Main::FontSize::Small);
    const size_t viewCount = std::min(maxVisibleSuggestions, suggestions.size());
    suggestionViews.reserve(viewCount);
    for (size_t i = 0; i < viewCount; ++i) {
        SuggestionView view;
        // Keep only visible rows allocated; the full list uses this fixed-size viewport.
        view.background = new RectangleShape({fieldWidth, suggestionHeight});
        view.background->setFillColor(Color(32, 38, 46));
        view.background->setOutlineThickness(0);
        add(view.background);
        view.background->setLayer(40);

        if (i + 1 < viewCount || suggestions.size() > viewCount) {
            view.separator = new RectangleShape({fieldWidth, dividerHeight});
            view.separator->setFillColor(Color(255, 255, 255, 42));
            view.separator->setOutlineThickness(0);
            add(view.separator);
            view.separator->setLayer(41);
        }

        view.label = new Text("", fontSize, main->getFont());
        view.label->setOutlineThickness(0);
        view.label->setOrigin(Origin::Left);
        add(view.label);
        view.label->setLayer(42);
        suggestionViews.push_back(view);
    }
    updateSuggestionSelection();
}
void TextInput::refreshText() {
    if (label == nullptr || main == nullptr) return;
    const Vector2f scale = main->getScaling();
    const float padding = std::max(10.0f * scale.x, 5.0f);
    const unsigned int fontSize = main->getFontSize(Main::FontSize::Medium);
    const float width = std::max(1.0f, fieldWidth - padding * 2.0f);
    label->setCharacterSize(fontSize);
    label->setSizeMax(width, fieldHeight);
    label->setPosition(padding, fieldHeight / 2.0f);

    if (value.empty()) {
        label->setString(focused ? std::string("\xE2\x94\x82") + placeholder : placeholder);
        label->setFillColor(Color(150, 158, 166));
        return;
    }

    auto measure = [&](const std::string &textValue) {
        return pplay::TextWrap::width(main->getFont(), fontSize, textValue);
    };
    const float caretWidth = measure("\xE2\x94\x82");
    const std::string shown = focused
        ? pplay::TextEditing::visibleTextWrapped(value, cursor, 1,
            std::max(1.0f, width - caretWidth - 2.0f), measure)
        : pplay::TextWrap::ellipsize(main->getFont(), fontSize, value, width);
    label->setString(shown);
    label->setFillColor(Color(230, 230, 230));
}

void TextInput::updateSuggestionSelection() {
    const bool visible = focused && suggestionsVisible && !suggestions.empty();
    const size_t visibleCount = std::min(maxVisibleSuggestions, suggestions.size());
    if (historyActive && visibleCount > 0 && selectedSuggestion >= 0) {
        const size_t selected = static_cast<size_t>(selectedSuggestion);
        if (selected < suggestionOffset) {
            suggestionOffset = selected;
        } else if (selected >= suggestionOffset + visibleCount) {
            suggestionOffset = selected - visibleCount + 1;
        }
    } else {
        suggestionOffset = 0;
    }

    const size_t visibleEnd = suggestionOffset + visibleCount;
    const float padding = main != nullptr
        ? std::max(10.0f * main->getScaling().x, 5.0f) : 5.0f;
    const float dividerHeight = main != nullptr
        ? std::max(1.0f, static_cast<float>(std::round(main->getScaling().y))) : 1.0f;
    const unsigned int fontSize = main != nullptr
        ? main->getFontSize(Main::FontSize::Small) : 12;
    for (size_t row = 0; row < suggestionViews.size(); ++row) {
        const size_t index = suggestionOffset + row;
        const bool rowVisible = visible && index < visibleEnd && index < suggestions.size();
        const bool selected = historyActive && static_cast<int>(index) == selectedSuggestion;
        const float y = fieldHeight + static_cast<float>(row) * suggestionHeight;
        auto &view = suggestionViews[row];
        if (view.background != nullptr) {
            view.background->setPosition(0.0f, y);
            view.background->setSize({fieldWidth, suggestionHeight});
            view.background->setFillColor(selected ? COLOR_ACCENT : Color(32, 38, 46));
            view.background->setVisibility(rowVisible ? Visibility::Visible : Visibility::Hidden, false);
        }
        if (view.separator != nullptr) {
            view.separator->setPosition(0.0f, y + suggestionHeight - dividerHeight / 2.0f);
            view.separator->setSize({fieldWidth, dividerHeight});
            view.separator->setVisibility(
                rowVisible && index + 1 < suggestions.size() ? Visibility::Visible : Visibility::Hidden, false);
        }
        if (view.label != nullptr) {
            if (rowVisible && main != nullptr) {
                view.label->setString(pplay::TextWrap::ellipsize(main->getFont(), fontSize,
                    suggestions[index], std::max(1.0f, fieldWidth - padding * 2.0f)));
            }
            view.label->setPosition(padding, y + suggestionHeight / 2.0f);
            view.label->setFillColor(selected ? Color(255, 255, 255) : Color(190, 195, 200));
            view.label->setVisibility(rowVisible ? Visibility::Visible : Visibility::Hidden, false);
        }
    }
}
void TextInput::insertText(const std::string &input) {
    if (input.empty()) return;
    std::string clean = input;
    std::replace(clean.begin(), clean.end(), '\r', ' ');
    std::replace(clean.begin(), clean.end(), '\n', ' ');
    std::replace(clean.begin(), clean.end(), '\t', ' ');
    if (pplay::Keyboard::length(value + clean) > maxLength) {
        size_t allowed = 0;
        for (size_t position = 0; position < clean.size();) {
            const size_t next = pplay::TextEditing::nextCharacter(clean, position);
            const std::string candidate = clean.substr(0, next);
            if (pplay::Keyboard::length(value + candidate) > maxLength) break;
            allowed = next;
            position = next;
        }
        clean.resize(allowed);
    }
    if (!clean.empty()) {
        value.insert(cursor, clean);
        cursor += clean.size();
    }
}

bool TextInput::updateTextEvents() {
    if (!focused) return false;
    const auto events = pplay::InputMap::takeTextInputEvents();
    const std::string before = value;
    insertText(events.text);
    for (unsigned int i = 0; i < events.backspaces; ++i) {
        pplay::TextEditing::erasePreviousCharacter(value, cursor);
    }
    if (before == value) return false;
    historyActive = false;
    suggestionsVisible = historyEnabled && !suggestions.empty();
    refreshText();
    updateSuggestionSelection();
    return true;
}

TextInput::Action TextInput::handleInput(unsigned int keys, bool *consumed, bool *textChanged,
                                         TextInputNextFocused *focusTarget) {
    if (consumed != nullptr) *consumed = false;
    if (textChanged != nullptr) *textChanged = updateTextEvents();
    if (!focused || keys == 0) return Action::None;

    auto consume = [&]() {
        if (consumed != nullptr) *consumed = true;
    };
    if (keys & Input::Left) {
        historyActive = false;
        cursor = pplay::TextEditing::previousCharacter(value, cursor);
        refreshText();
        updateSuggestionSelection();
        consume();
        return Action::None;
    }
    if (keys & Input::Right) {
        historyActive = false;
        cursor = pplay::TextEditing::nextCharacter(value, cursor);
        refreshText();
        updateSuggestionSelection();
        consume();
        return Action::None;
    }
    if (keys & (Input::LT | Input::RT)) {
        historyActive = false;
        cursor = (keys & Input::LT) ? 0 : value.size();
        refreshText();
        updateSuggestionSelection();
        consume();
        return Action::None;
    }
    if (keys & Input::Down) {
        if (historyActive) {
            if (selectedSuggestion + 1 < static_cast<int>(suggestions.size())) {
                ++selectedSuggestion;
                updateSuggestionSelection();
                consume();
                return Action::None;
            }
            historyActive = false;
            suggestionsVisible = false;
            updateSuggestionSelection();
            if (focusTarget != nullptr) *focusTarget = nextFocused;
            return Action::MoveNext;
        }
        if (suggestionsVisible && !suggestions.empty()) {
            historyActive = true;
            selectedSuggestion = 0;
            updateSuggestionSelection();
            consume();
            return Action::None;
        }
        if (focusTarget != nullptr) *focusTarget = nextFocused;
        consume();
        return Action::MoveNext;
    }
    if (keys & Input::Up) {
        if (historyActive) {
            if (selectedSuggestion > 0) --selectedSuggestion;
            else historyActive = false;
            updateSuggestionSelection();
            consume();
        }
        return Action::None;
    }
    if (keys & Input::A) {
        consume();
        if (historyActive && selectedSuggestion >= 0 &&
            selectedSuggestion < static_cast<int>(suggestions.size())) {
            setText(suggestions[selectedSuggestion]);
            historyActive = false;
            updateSuggestionSelection();
            if (textChanged != nullptr) *textChanged = true;
            return Action::SuggestionSelected;
        }
        return Action::Submit;
    }
    if (keys & Input::B) {
        consume();
        if (suggestionsVisible) {
            historyActive = false;
            suggestionsVisible = false;
            updateSuggestionSelection();
            return Action::None;
        }
        return Action::Cancel;
    }
    if (keys & Input::Y) {
        consume();
        if (cursor < value.size()) {
            value.erase(cursor, pplay::TextEditing::nextCharacter(value, cursor) - cursor);
            historyActive = false;
            suggestionsVisible = historyEnabled && !suggestions.empty();
            refreshText();
            updateSuggestionSelection();
            if (textChanged != nullptr) *textChanged = true;
        }
        return Action::None;
    }
    if (keys & (Input::X | Input::Quit)) {
        consume();
        if (keys & Input::Quit) return Action::Cancel;
        return Action::None;
    }

    // An editable field owns otherwise-unhandled keys; they must not activate
    // dialog actions behind it.
    consume();
    return Action::None;
}

bool TextInput::containsField(const Vector2f &point) const {
    const auto local = pplay::PointerTransform::fromParent(point).child(*this).localPosition();
    return local.x >= 0.0f && local.y >= 0.0f &&
        local.x <= fieldWidth && local.y <= fieldHeight;
}

int TextInput::suggestionAt(const Vector2f &point) const {
    if (!focused || !suggestionsVisible || suggestions.empty()) return -1;
    const auto local = pplay::PointerTransform::fromParent(point).child(*this).localPosition();
    if (local.x < 0.0f || local.x > fieldWidth || local.y < fieldHeight) return -1;
    const size_t visibleCount = std::min(maxVisibleSuggestions, suggestions.size());
    const float popupBottom = fieldHeight + suggestionHeight * static_cast<float>(visibleCount);
    if (local.y >= popupBottom) return -1;
    const int visibleIndex = static_cast<int>(std::floor((local.y - fieldHeight) / suggestionHeight));
    const size_t index = suggestionOffset + static_cast<size_t>(std::max(0, visibleIndex));
    if (index >= suggestions.size() || index >= suggestionOffset + visibleCount) return -1;
    return static_cast<int>(index);
}

void TextInput::setCursorAt(const Vector2f &point) {
    if (!focused || main == nullptr) return;
    historyActive = false;
    updateSuggestionSelection();
    const auto local = pplay::PointerTransform::fromParent(point).child(*this).localPosition();
    const Vector2f scale = main->getScaling();
    const float padding = std::max(10.0f * scale.x, 5.0f);
    const unsigned int fontSize = main->getFontSize(Main::FontSize::Medium);
    const float width = std::max(1.0f, fieldWidth - padding * 2.0f);
    auto measure = [&](const std::string &textValue) {
        return pplay::TextWrap::width(main->getFont(), fontSize, textValue);
    };
    cursor = pplay::TextEditing::cursorAtVisualLineX(value, cursor, 0, 1,
        std::max(1.0f, width - measure("\xE2\x94\x82") - 2.0f),
        std::max(0.0f, local.x - padding), measure);
    refreshText();
}

bool TextInput::chooseSuggestion(int index) {
    if (index < 0 || index >= static_cast<int>(suggestions.size())) return false;
    setText(suggestions[static_cast<size_t>(index)]);
    historyActive = false;
    updateSuggestionSelection();
    return true;
}
