#ifndef PPLAY_TEXT_INPUT_H
#define PPLAY_TEXT_INPUT_H

#include <cstddef>
#include <string>
#include <vector>

#include "cross2d/c2d.h"

class Main;
class RoundRect;

enum class TextInputNextFocused {
    Left,
    Center,
    Right
};

class TextInput : public c2d::RectangleShape {
public:
    enum class Action {
        None,
        Submit,
        Cancel,
        SuggestionSelected,
        MoveNext
    };

    TextInput(Main *main, const std::string &placeholder = {},
              const std::string &value = {}, size_t maxLength = 4096,
              bool historyEnabled = false,
              TextInputNextFocused nextFocused = TextInputNextFocused::Center);
    ~TextInput() override;

    TextInput(const TextInput &) = delete;
    TextInput &operator=(const TextInput &) = delete;

    void setBounds(float x, float y, float width, float height);
    void setText(const std::string &value);
    const std::string &text() const { return value; }

    void setSuggestions(const std::vector<std::string> &suggestions);
    void hideSuggestions();
    void setFocused(bool focused);
    // Open a platform keyboard with the current value; true means the platform
    // handled the edit (including cancellation), false means SDL inline input is used.
    bool requestKeyboard();
    bool isFocused() const { return focused; }
    bool isHistoryActive() const { return historyActive; }

    // Consume asynchronous SDL text events while the dialog is updated.
    bool updateTextEvents();

    // Handle controller/navigation keys. Returns true when the input owns the key.
    Action handleInput(unsigned int keys, bool *consumed, bool *textChanged,
                       TextInputNextFocused *nextFocused = nullptr);

    // Pointer handling uses the same Main -> Dialog -> TextInput transform as Dialog rows.
    bool containsField(const c2d::Vector2f &point) const;
    int suggestionAt(const c2d::Vector2f &point) const;
    void setCursorAt(const c2d::Vector2f &point);
    bool chooseSuggestion(int index);

private:
    struct SuggestionView {
        c2d::RectangleShape *background = nullptr;
        c2d::RectangleShape *separator = nullptr;
        c2d::Text *label = nullptr;
    };

    void clearSuggestionViews();
    void rebuildSuggestionViews();
    void refreshText();
    void updateSuggestionSelection();
    void insertText(const std::string &text);

    static constexpr size_t maxVisibleSuggestions = 8;
    Main *main = nullptr;
    RoundRect *fieldBackground = nullptr;
    c2d::Text *label = nullptr;
    std::vector<std::string> suggestions;
    std::vector<SuggestionView> suggestionViews;
    std::string placeholder;
    std::string value;
    size_t cursor = 0;
    size_t maxLength = 4096;
    float fieldWidth = 1.0f;
    float fieldHeight = 1.0f;
    float suggestionHeight = 1.0f;
    int selectedSuggestion = 0;
    size_t suggestionOffset = 0;
    bool focused = false;
    bool historyEnabled = false;
    bool suggestionsVisible = false;
    bool historyActive = false;
    TextInputNextFocused nextFocused = TextInputNextFocused::Center;
};

#endif // PPLAY_TEXT_INPUT_H
