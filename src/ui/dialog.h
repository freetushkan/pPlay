#ifndef PPLAY_DIALOG_H
#define PPLAY_DIALOG_H

#include <chrono>
#include <cstddef>
#include <string>
#include <vector>

#include "cross2d/c2d.h"
#include "control_item.h"
#include "scroll_state.h"
#include "slider_control.h"
#include "text_input.h"

class Main;
class RoundRect;
namespace pplay { class ClipRect; class IconSprite; }

// Generic modal-dialog row. "name" is an action key owned by the derived dialog;
// the base class knows only its presentation, identity and navigation grouping.
struct DialogItem : public pplay::ControlItem {
    enum class Position {
        Body,
        Footer
    };

    Position position = Position::Body;
    std::string payload;
    int column = -1;
    bool trailingValue = false;
    int maxLines = 0; // zero keeps the default wrapping behaviour
    float maxWidth = 0.0f; // optional maximum column width in logical pixels
    bool valueLarge = false;
    bool showBackground = true;
    bool heading = false;
    unsigned int shortcutKeys = 0;
    bool textInput = false;
    std::size_t maxLength = 4096;
    bool inputHistory = false;
    TextInputNextFocused nextFocused = TextInputNextFocused::Center;
    std::vector<std::string> inputSuggestions;
    float slider = -1.0f;
    float sliderStep = 0.01f;
    float sliderDefault = 0.0f;
    float sliderDisplayMax = 100.0f;
    std::string sliderSuffix = "%";
};

struct DialogContentBlock {
    enum class Style {
        Heading,
        Paragraph,
        Metadata,
        Section,
        ListItem
    };

    Style style = Style::Paragraph;
    std::string text;
};

// Shared pPlay modal shell and interaction model. Subclasses supply actions and
// optional value changes; layout, buttons, focus, scrolling and pointer input live here.
class Dialog : public c2d::RectangleShape {
public:
    Dialog(Main *main, const c2d::FloatRect &rect);
    ~Dialog() override;

    Dialog(const Dialog &) = delete;
    Dialog &operator=(const Dialog &) = delete;

    void open(const std::string &title, const std::vector<DialogItem> &items,
              const std::string &selection = {}, bool preserveSelection = false);
    void open(const std::string &title, const std::vector<DialogItem> &items,
              const std::vector<DialogContentBlock> &content,
              const std::string &selection = {}, bool preserveSelection = false);
    virtual void close();
    void setDismissible(bool value) { dismissible = value; }
    bool isDismissible() const { return dismissible; }
    void setRightAligned(bool value) { rightAligned = value; }
    void setTitleVisible(bool value);
    void setAnchorRect(const c2d::FloatRect &rect);
    void clearAnchorRect();
    void setSpotlightRect(const c2d::FloatRect &rect);
    void clearSpotlightRect();

    void select(const std::string &name);
    void selectId(int id);
    DialogItem *getSelection();
    void setInputSuggestions(const std::string &name, const std::vector<std::string> &suggestions);
    void setInputValue(const std::string &name, const std::string &value);
    std::string inputValue(const std::string &name) const;
    bool hasPointerCapture() const { return pointerDown; }

    static const std::vector<Dialog *> &all();
    static bool routeInput(c2d::Input::Player *players);
    static bool routeWheel(const c2d::Vector2f &position, int vertical, int horizontal);
    static bool anyVisible();

    bool onInput(c2d::Input::Player *players) override;
    void onUpdate() override;

protected:
    virtual void onOptionSelection(DialogItem *item);
    virtual bool onOptionChange(DialogItem *item, int direction);
    virtual bool onOptionSliderChange(DialogItem *item, float value, bool commit);
    virtual void onTextInputChange(DialogItem *item, const std::string &value);
    virtual void onPointerBack();

    // Rebuild the common action rows while keeping the current row when requested.
    void setItems(const std::vector<DialogItem> &items,
                  const std::string &selection = {}, bool preserveSelection = false);
    void updateSelectionState();
    void setContentBlocks(const std::vector<DialogContentBlock> &content);

    Main *main = nullptr;
    c2d::FloatRect panelBounds() const { return {dialogLeft, dialogTop, dialogWidth, dialogHeight}; }

private:
    struct RowView {
        DialogItem item;
        RoundRect *background = nullptr;
        c2d::Button *button = nullptr;
        int bodySlot = -1;
        float contentWidth = 0.0f;
        float valueWidth = 0.0f;
        float layoutX = 0.0f;
        float layoutWidth = 0.0f;
        std::vector<c2d::Text *> labelLines;
        std::vector<std::string> preparedLines;
        c2d::Text *valueText = nullptr;
        pplay::IconSprite *shortcutIcon = nullptr;
        TextInput *input = nullptr;
        pplay::SliderControl *slider = nullptr;
    };

    struct ContentView {
        DialogContentBlock block;
        c2d::Text *text = nullptr;
        float top = 0.0f;
        float height = 0.0f;
    };

    void layoutShell();
    void layoutRows();
    void layoutContent(float width, const c2d::Vector2f &scale);
    void positionRow(RowView &row, float x, float y, float width);
    void updateContentScroll();
    void scrollContent(float delta);
    void jumpToEnd();
    void ensureSelectionVisible();
    void updateBodyRows();
    bool scrollWheelAt(const c2d::Vector2f &position, int vertical, int horizontal);
    void moveSelection(int direction);
    void moveSelection(int direction, TextInputNextFocused target);
    void applySliderValue(RowView &row, float value, bool commit);
    void clearRows();
    void updateBackdrop();
    void updateKeyboardAvoidance();
    void resetKeyboardAvoidance();
    void clearContent();
    int hitRow(const c2d::Vector2f &point) const;
    bool pointerInContent(const c2d::Vector2f &point) const;

    c2d::RectangleShape *backdrop = nullptr;
    RoundRect *surface = nullptr;
    pplay::ClipRect *contentClip = nullptr;
    std::vector<ContentView> contentViews;
    float contentHeight = 0.0f;
    float contentViewportHeight = 0.0f;
    pplay::ScrollState contentScrollState;
    bool pointerContent = false;
    c2d::RectangleShape *footerSeparator = nullptr;
    std::vector<c2d::RectangleShape *> backdropPieces;
    c2d::FloatRect spotlightRect;
    bool spotlightEnabled = false;
    bool rightAligned = false;
    bool titleVisible = true;
    c2d::FloatRect anchorRect;
    bool anchorEnabled = false;
    c2d::Text *title = nullptr;
    std::string titleKey;
    std::vector<RowView> rows;

    c2d::Vector2f appliedScreen = {0, 0};
    c2d::Vector2f appliedScale = {0, 0};
    float maximumWidth = 0;
    float maximumHeight = 0;
    float dialogWidth = 0;
    float dialogHeight = 0;
    float dialogLeft = 0;
    float dialogTop = 0;
    float keyboardOffsetY = 0.0f;
    float measuredKeyboardTop = -2.0f;
    std::chrono::steady_clock::time_point nextKeyboardProbe{};
    int index = 0;
    int visibleSlots = 1;
    int bodyRowCount = 0;
    float scrollOffset = 0.0f;
    float rowHeight = 46.0f;
    float rowGap = 6.0f;
    float bodyTop = 0.0f;
    float bodyBottom = 0.0f;
    bool dismissible = true;
    bool pointerDown = false;
    bool pointerDragging = false;
    int pointerRow = -1;
    int pointerInputRow = -1;
    int pointerInputSuggestion = -1;
    int pointerSliderRow = -1;
    bool pointerSliderReset = false;
    bool pointerInputField = false;
    c2d::Vector2f pointerStart;
    c2d::Vector2f pointerLast;
};

#endif // PPLAY_DIALOG_H
