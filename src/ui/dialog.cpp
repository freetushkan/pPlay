#include <algorithm>
#include <map>
#include <array>
#include <cmath>
#include <chrono>
#include <sstream>

#include "dialog.h"
#include "dialog_shortcut_layout.h"
#include "dialog_scroll_layout.h"
#include "focus_navigator.h"
#include "text_input.h"
#include "clip_rect.h"
#include "input_map.h"
#include "keyboard_avoidance.h"
#include "platform.h"
#include "icon_sprite.h"
#include "main.h"
#include "pointer_transform.h"
#include "round_rect.h"
#include "text_wrap.h"

namespace {
    std::vector<Dialog *> &dialogRegistry() {
        static std::vector<Dialog *> dialogs;
        return dialogs;
    }

    std::string dialogItemLabel(const DialogItem &item) {
        std::string label = item.label.empty() ? pplay::tr(item.name) : item.label;
        if (!item.value.empty() && !item.trailingValue) label += ": " + item.value;
        return label;
    }

    float dialogTextWidth(c2d::Font *font, unsigned int size, const std::string &text) {
        std::istringstream stream(text);
        std::string line;
        float width = 0.0f;
        while (std::getline(stream, line)) {
            width = std::max(width, pplay::TextWrap::width(font, size, line));
        }
        return width;
    }

    std::vector<std::string> dialogTextLines(const std::string &text) {
        std::vector<std::string> lines;
        std::istringstream stream(text);
        std::string line;
        while (std::getline(stream, line)) lines.push_back(line);
        if (lines.empty()) lines.emplace_back();
        return lines;
    }

    std::string dialogLimitedText(c2d::Font *font, unsigned int size, const std::string &text,
                                  float width, int maxLines) {
        std::string wrapped = pplay::TextWrap::wrap(font, size, text, width, false);
        if (maxLines <= 0) return wrapped;
        std::vector<std::string> lines = dialogTextLines(wrapped);
        if (lines.size() > static_cast<size_t>(maxLines)) {
            lines.resize(static_cast<size_t>(maxLines));
            lines.back() = pplay::TextWrap::ellipsize(font, size, lines.back() + "…", width);
        }
        std::string result;
        for (size_t i = 0; i < lines.size(); ++i) {
            if (i > 0) result += "\n";
            result += lines[i];
        }
        return result;
    }

    unsigned int contentFont(Main *main, DialogContentBlock::Style style) {
        switch (style) {
            case DialogContentBlock::Style::Heading: return main->getFontSize(Main::FontSize::Big);
            case DialogContentBlock::Style::Section: return main->getFontSize(Main::FontSize::Large);
            case DialogContentBlock::Style::Metadata: return main->getFontSize(Main::FontSize::Small);
            case DialogContentBlock::Style::ListItem: return main->getFontSize(Main::FontSize::Medium);
            case DialogContentBlock::Style::Paragraph:
            default: return main->getFontSize(Main::FontSize::Medium);
        }
    }

    bool contentBold(DialogContentBlock::Style style) {
        return style == DialogContentBlock::Style::Heading ||
               style == DialogContentBlock::Style::Section;
    }

    void raiseDialogStack() {
        auto &dialogs = dialogRegistry();
        constexpr int firstLayer = 8998;
        constexpr int layerGap = 16;
        for (size_t i = 0; i < dialogs.size(); ++i) {
            if (dialogs[i] != nullptr) dialogs[i]->setLayer(firstLayer + static_cast<int>(i) * layerGap);
        }
    }
}

using namespace c2d;

Dialog::Dialog(Main *owner, const FloatRect &rect)
    : RectangleShape(owner != nullptr ? owner->getSize() : Vector2f{}), main(owner),
      maximumWidth(rect.width), maximumHeight(rect.height),
      dialogWidth(rect.width), dialogHeight(rect.height) {
    // Keep the dim layer pinned to the physical screen while the modal content
    // may temporarily move above the display to clear the software keyboard.
    setFillColor(Color::Transparent);
    setOutlineThickness(0);
    setPosition(0, 0);
    setLayer(8998);
    dialogRegistry().push_back(this);

    backdrop = new RectangleShape(owner != nullptr ? owner->getSize() : Vector2f{});
    backdrop->setFillColor(Color(0, 0, 0, 165));
    backdrop->setOutlineThickness(0);
    backdrop->setPosition(0, 0);
    backdrop->setLayer(-3);
    add(backdrop);

    title = new Text("", main->getFontSize(Main::FontSize::XL), main->getFont());
    title->setFillColor(COLOR_FONT);
    title->setOutlineThickness(0);
    title->setOverflow(Text::NewLine);
    title->setLayer(2);
    add(title);

    contentClip = new pplay::ClipRect({0, 0, 1, 1});
    contentClip->setLayer(0);
    add(contentClip);

    layoutShell();
    setVisibility(Visibility::Hidden, false);
}

Dialog::~Dialog() {
    auto &dialogs = dialogRegistry();
    dialogs.erase(std::remove(dialogs.begin(), dialogs.end(), this), dialogs.end());
    clearRows();
    clearContent();
    delete contentClip;
    delete backdrop;
}

const std::vector<Dialog *> &Dialog::all() {
    return dialogRegistry();
}

bool Dialog::routeInput(Input::Player *players) {
    auto &dialogs = dialogRegistry();
    for (auto it = dialogs.rbegin(); it != dialogs.rend(); ++it) {
        Dialog *dialog = *it;
        if (dialog != nullptr && dialog->isVisible()) {
            // A visible modal owns the input stream even when the current key has
            // no action; never let it fall through to menus or the player below.
            dialog->onInput(players);
            return true;
        }
    }
    return false;
}

bool Dialog::routeWheel(const Vector2f &position, int vertical, int horizontal) {
    auto &dialogs = dialogRegistry();
    for (auto it = dialogs.rbegin(); it != dialogs.rend(); ++it) {
        Dialog *dialog = *it;
        if (dialog != nullptr && dialog->isVisible()) {
            return dialog->scrollWheelAt(position, vertical, horizontal);
        }
    }
    return false;
}

bool Dialog::scrollWheelAt(const Vector2f &position, int vertical, int horizontal) {
    if (vertical == 0 && horizontal == 0) return false;
    const auto pointer = pplay::PointerTransform::fromParent(position).child(*this);
    if (!pointer.contains(*this)) return false;
    if (vertical != 0 && !contentViews.empty() && pointer.child(*contentClip).contains(*contentClip)) {
        const float before = contentScrollState.offset();
        scrollContent(-static_cast<float>(vertical) * std::max(1.0f, rowHeight + rowGap) * 3.0f);
        return std::fabs(contentScrollState.offset() - before) > 0.1f;
    }
    const Vector2f local = pointer.localPosition();
    if (vertical == 0 || bodyRowCount <= visibleSlots ||
        local.y < bodyTop || local.y >= bodyBottom ||
        local.x < dialogLeft || local.x >= dialogLeft + dialogWidth) return false;
    const float previous = scrollOffset;
    const float maximum = static_cast<float>(std::max(0, bodyRowCount - visibleSlots));
    scrollOffset = std::max(0.0f, std::min(maximum, scrollOffset - static_cast<float>(vertical) * 3.0f));
    if (std::fabs(scrollOffset - previous) < 0.1f) return false;
    updateBodyRows();
    return true;
}

bool Dialog::anyVisible() {
    const auto &dialogs = dialogRegistry();
    return std::any_of(dialogs.begin(), dialogs.end(),
                       [](Dialog *dialog) { return dialog != nullptr && dialog->isVisible(); });
}

void Dialog::layoutShell() {
    if (main == nullptr) return;

    const Vector2f screen = main->getSize();
    const Vector2f scale = main->getScaling();
    if (backdrop != nullptr) {
        backdrop->setSize(screen);
        backdrop->setPosition(0.0f, -keyboardOffsetY);
    }
    const float maxWidth = std::max(1.0f, std::min(maximumWidth, screen.x * 0.84f));
    const float marginX = std::max(22.0f * scale.x, 12.0f);
    const float maxContentWidth = std::max(1.0f, maxWidth - marginX * 2.0f);
    const float groupGap = std::max(7.0f * scale.x, 4.0f);
    const unsigned int titleFont = main->getFontSize(Main::FontSize::Large);
    const unsigned int rowFont = main->getFontSize(Main::FontSize::Medium);
    const float rowPadding = std::max(8.0f * scale.x, 5.0f);

    for (auto &row : rows) {
        const std::string label = dialogItemLabel(row.item);
        row.valueWidth = row.item.trailingValue && !row.item.value.empty()
            ? dialogTextWidth(main->getFont(),
                row.item.valueLarge ? main->getFontSize(Main::FontSize::Large) : rowFont,
                row.item.value) : 0.0f;
        float measured = row.item.trailingValue
            ? dialogTextWidth(main->getFont(), rowFont,
                row.item.label.empty() ? pplay::tr(row.item.name) : row.item.label)
                + row.valueWidth + 18.0f * scale.x
            : dialogTextWidth(main->getFont(), row.item.heading ? titleFont : rowFont, label);
        float minimumContentWidth = measured + rowPadding * 2.0f;
        if (row.shortcutIcon != nullptr) {
            const float shortcutWidth = row.shortcutIcon->getSize().x;
            if (row.item.trailingValue) {
                minimumContentWidth += shortcutWidth + 18.0f * scale.x;
            } else {
                // The text stays centered in the row, so reserving a right-side
                // shortcut column also requires the same clearance on the left.
                minimumContentWidth = pplay::DialogShortcutLayout::minimumRowWidth(
                    measured, shortcutWidth, rowPadding, 8.0f * scale.x);
            }
        }
        row.contentWidth = (row.item.textInput || row.item.slider >= 0) ? maxContentWidth :
            std::min(maxContentWidth, std::max(52.0f * scale.x, minimumContentWidth));
        if (row.item.maxWidth > 0.0f) {
            row.contentWidth = std::min(row.contentWidth, row.item.maxWidth * scale.x);
        }
    }

    // Keep cells aligned vertically across independent horizontal row groups.
    std::map<int, float> columnWidths;
    for (const auto &row : rows) {
        if (row.item.column >= 0)
            columnWidths[row.item.column] = std::max(columnWidths[row.item.column], row.contentWidth);
    }
    for (auto &row : rows) {
        if (row.item.column >= 0) row.contentWidth = columnWidths[row.item.column];
    }

    title->setCharacterSize(titleFont);
    title->setString(pplay::tr(titleKey));
    Text measuredTitle(pplay::tr(titleKey), titleFont, main->getFont());
    measuredTitle.setOutlineThickness(0);
    measuredTitle.setOverflow(Text::NewLine);
    const float titleWidth = titleVisible ? std::min(maxContentWidth,
        dialogTextWidth(main->getFont(), titleFont, pplay::tr(titleKey))) : 0.0f;

    float widestGroup = 0.0f;
    for (size_t i = 0; i < rows.size();) {
        size_t end = i + 1;
        const int group = rows[i].item.rowGroup;
        if (group != 0) {
            while (end < rows.size() &&
                   rows[end].item.position == rows[i].item.position &&
                   rows[end].item.rowGroup == group) ++end;
        }
        float width = groupGap * static_cast<float>(end - i - 1);
        for (size_t j = i; j < end; ++j) width += rows[j].contentWidth;
        widestGroup = std::max(widestGroup, std::min(maxContentWidth, width));
        i = end;
    }

    float widestContent = 0.0f;
    for (const auto &view : contentViews) {
        const unsigned int fontSize = contentFont(main, view.block.style);
        const float indent = view.block.style == DialogContentBlock::Style::ListItem
            ? 16.0f * scale.x : 0.0f;
        widestContent = std::max(widestContent,
            std::min(maxContentWidth, dialogTextWidth(main->getFont(), fontSize, view.block.text) + indent));
    }

    const float naturalWidth = std::max({titleWidth, widestGroup, widestContent}) + marginX * 2.0f;
    const float minimumWidth = std::min(maxWidth, 176.0f * scale.x);
    dialogWidth = std::max(minimumWidth, std::min(maxWidth, naturalWidth));

    if (surface == nullptr) {
        surface = new RoundRect({dialogWidth, dialogHeight}, 12.0f * scale.y);
        surface->setFillColor(COLOR_SURFACE);
        add(surface);
        surface->setLayer(-1);
    } else {
        surface->setSize({dialogWidth, dialogHeight});
    }

    if (footerSeparator == nullptr) {
        footerSeparator = new RectangleShape({1.0f, std::max(1.0f, scale.y)});
        footerSeparator->setFillColor(Color(255, 255, 255, 36));
        add(footerSeparator);
        footerSeparator->setLayer(0);
    }

    appliedScreen = screen;
    appliedScale = scale;
    layoutRows();
}

void Dialog::open(const std::string &newTitle, const std::vector<DialogItem> &items,
                  const std::string &selection, bool preserveSelection) {
    open(newTitle, items, std::vector<DialogContentBlock>{}, selection, preserveSelection);
}

void Dialog::open(const std::string &newTitle, const std::vector<DialogItem> &items,
                  const std::vector<DialogContentBlock> &content,
                  const std::string &selection, bool preserveSelection) {
    const bool preserveVisibleSelection = isVisible() && titleKey == newTitle;
    preserveSelection = preserveSelection || preserveVisibleSelection;
    // Reusable dialogs can be constructed before others but opened later.
    // Keep visual stacking and input routing in the same most-recently-opened order.
    resetKeyboardAvoidance();
    auto &dialogs = dialogRegistry();
    // Only the topmost modal may own the shared keyboard text-input mapping.
    // Flush pending text before suspending an underlying editor so a key typed
    // just before opening another dialog is not lost.
    for (Dialog *other : dialogs) {
        if (other == nullptr || other == this) continue;
        for (auto &row : other->rows) {
            if (row.input == nullptr) continue;
            if (row.input->updateTextEvents()) {
                other->onTextInputChange(&row.item, row.input->text());
            }
            row.input->setFocused(false);
        }
    }
    dialogs.erase(std::remove(dialogs.begin(), dialogs.end(), this), dialogs.end());
    dialogs.push_back(this);
    raiseDialogStack();

    titleKey = newTitle;
    setContentBlocks(content);
    setItems(items, selection, preserveSelection);
    layoutShell();
    setVisibility(Visibility::Visible, false);
    updateSelectionState();
}

void Dialog::close() {
    resetKeyboardAvoidance();
    for (auto &row : rows) {
        if (row.input != nullptr) {
            if (row.input->updateTextEvents()) {
                onTextInputChange(&row.item, row.input->text());
            }
            row.input->setFocused(false);
        }
    }
    setVisibility(Visibility::Hidden, false);
    pointerDown = pointerDragging = pointerContent = false;
    pointerRow = pointerInputRow = pointerInputSuggestion = -1;
    pointerSliderRow = -1;
    pointerSliderReset = false;
    pointerInputField = false;

    // Restore the editor of the next visible modal, if one is underneath.
    auto &dialogs = dialogRegistry();
    for (auto it = dialogs.rbegin(); it != dialogs.rend(); ++it) {
        Dialog *dialog = *it;
        if (dialog == nullptr || dialog == this || !dialog->isVisible()) continue;
        dialog->updateSelectionState();
        break;
    }
}

void Dialog::setTitleVisible(bool value) {
    if (titleVisible == value) return;
    titleVisible = value;
    layoutShell();
}

void Dialog::setAnchorRect(const FloatRect &rect) {
    anchorRect = rect;
    anchorEnabled = rect.width > 0.0f && rect.height > 0.0f;
    if (isVisible()) layoutRows();
}

void Dialog::clearAnchorRect() {
    anchorEnabled = false;
    anchorRect = {};
}

void Dialog::setSpotlightRect(const FloatRect &rect) {
    spotlightRect = rect;
    spotlightEnabled = rect.width > 0.0f && rect.height > 0.0f;
    if (backdropPieces.empty()) {
        backdropPieces.reserve(4);
        for (int i = 0; i < 4; ++i) {
            auto *piece = new RectangleShape(Vector2f{1.0f, 1.0f});
            piece->setFillColor(Color(0, 0, 0, 165));
            piece->setOutlineThickness(0);
            add(piece);
            piece->setLayer(-2);
            piece->setVisibility(Visibility::Hidden, false);
            backdropPieces.push_back(piece);
        }
    }
    updateBackdrop();
}

void Dialog::clearSpotlightRect() {
    spotlightEnabled = false;
    setFillColor(Color::Transparent);
    if (backdrop != nullptr) {
        backdrop->setVisibility(Visibility::Visible, false);
        backdrop->setPosition(0.0f, -keyboardOffsetY);
    }
    for (auto *piece : backdropPieces) piece->setVisibility(Visibility::Hidden, false);
}

void Dialog::updateBackdrop() {
    if (!spotlightEnabled || backdropPieces.size() != 4) return;
    const Vector2f screen = main->getSize();
    const float left = std::max(0.0f, std::min(screen.x, spotlightRect.left));
    const float top = std::max(0.0f, std::min(screen.y, spotlightRect.top));
    const float right = std::max(left, std::min(screen.x, spotlightRect.left + spotlightRect.width));
    const float bottom = std::max(top, std::min(screen.y, spotlightRect.top + spotlightRect.height));
    setFillColor(Color::Transparent);
    if (backdrop != nullptr) backdrop->setVisibility(Visibility::Hidden, false);

    const std::array<FloatRect, 4> areas = {{
        {0.0f, 0.0f, screen.x, top},
        {0.0f, bottom, screen.x, std::max(0.0f, screen.y - bottom)},
        {0.0f, top, left, std::max(0.0f, bottom - top)},
        {right, top, std::max(0.0f, screen.x - right), std::max(0.0f, bottom - top)}
    }};
    for (size_t i = 0; i < areas.size(); ++i) {
        const auto &area = areas[i];
        backdropPieces[i]->setPosition(area.left, area.top);
        backdropPieces[i]->setSize({area.width, area.height});
        backdropPieces[i]->setVisibility(area.width > 0.5f && area.height > 0.5f
            ? Visibility::Visible : Visibility::Hidden, false);
    }
}

void Dialog::clearRows() {
    for (auto &row : rows) {
        if (row.input != nullptr) row.input->setFocused(false);
        for (auto *line : row.labelLines) delete line;
        row.labelLines.clear();
        delete row.input;
        delete row.slider;
        delete row.valueText;
        delete row.shortcutIcon;
        delete row.button;
        delete row.background;
    }
    rows.clear();
}

void Dialog::clearContent() {
    for (auto &view : contentViews) delete view.text;
    contentViews.clear();
    contentHeight = contentViewportHeight = 0.0f;
    contentScrollState.configure(0.0f, 0.0f);
    if (contentClip != nullptr) contentClip->setVisibility(Visibility::Hidden, false);
}

void Dialog::setContentBlocks(const std::vector<DialogContentBlock> &content) {
    clearContent();
    if (contentClip == nullptr || main == nullptr) return;
    contentViews.reserve(content.size());
    for (const auto &block : content) {
        ContentView view;
        view.block = block;
        view.text = new Text("", main->getFontSize(Main::FontSize::Medium), main->getFont());
        view.text->setOutlineThickness(0);
        view.text->setOverflow(Text::NewLine);
        contentClip->add(view.text);
        view.text->setLayer(1);
        contentViews.push_back(view);
    }
}

void Dialog::setItems(const std::vector<DialogItem> &items,
                      const std::string &selection, bool preserveSelection) {
    std::string previousName;
    int previousId = 0;
    if (index >= 0 && index < static_cast<int>(rows.size())) {
        previousName = rows[index].item.name;
        previousId = rows[index].item.id;
    }

    clearRows();
    rows.reserve(items.size());

    const Vector2f scale = main->getScaling();
    const float fontSize = static_cast<float>(main->getFontSize(Main::FontSize::Medium));
    const float height = std::max(46.0f * scale.y, fontSize * 2.35f);

    for (const auto &item : items) {
        RowView row;
        row.item = item;
        row.contentWidth = 52.0f * scale.x;
        if (item.showBackground) {
            row.background = new RoundRect({row.contentWidth, height}, 7.0f * scale.y);
            row.background->setFillColor(Color(48, 52, 58));
            add(row.background);
            row.background->setLayer(0);
        }

        row.button = new Button({0, 0, row.contentWidth, height}, main->getFont(),
                                static_cast<int>(fontSize), "");
        row.button->setFillColor(Color::Transparent);
        row.button->setOutlineThickness(0);
        row.button->getText()->setOutlineThickness(0);
        row.button->getText()->setVisibility(Visibility::Hidden, false);
        add(row.button);
        row.button->setLayer(1);

        if (item.shortcutKeys != 0) {
            auto *shortcut = new pplay::IconSprite();
            const std::string glyph = pplay::InputMap::buttonIcon(item.shortcutKeys);
            if (!glyph.empty() && shortcut->setIcon(glyph,
                    std::max(16.0f * scale.y, fontSize * 1.25f))) {
                row.shortcutIcon = shortcut;
                add(row.shortcutIcon);
                row.shortcutIcon->setLayer(2);
            } else {
                delete shortcut;
            }
        }

        if (item.textInput) {
            row.input = new TextInput(main, item.label, item.value, item.maxLength,
                                      item.inputHistory, item.nextFocused);
            row.input->setSuggestions(item.inputSuggestions);
            add(row.input);
            row.input->setLayer(3);
        }
        if (item.slider >= 0.0f) {
            row.slider = new pplay::SliderControl(main->getScaling());
            row.slider->setValue(item.slider);
            add(row.slider);
            row.slider->setLayer(3);
        }

        if (item.trailingValue && !item.value.empty()) {
            const unsigned int valueFont = item.valueLarge
                ? main->getFontSize(Main::FontSize::Large)
                : main->getFontSize(Main::FontSize::Medium);
            row.valueText = new Text(item.value, valueFont, main->getFont());
            row.valueText->setOutlineThickness(0);
            row.valueText->setOrigin(Origin::Right);
            add(row.valueText);
            row.valueText->setLayer(2);
        }
        rows.push_back(row);
    }

    index = 0;
    bool restored = false;
    if (preserveSelection && !previousName.empty()) {
        for (size_t i = 0; i < rows.size(); ++i) {
            if (rows[i].item.name == previousName && rows[i].item.id == previousId &&
                rows[i].item.selectable && rows[i].item.enabled) {
                index = static_cast<int>(i);
                restored = true;
                break;
            }
        }
        if (!restored) {
            for (size_t i = 0; i < rows.size(); ++i) {
                if (rows[i].item.name == previousName &&
                    rows[i].item.selectable && rows[i].item.enabled) {
                    index = static_cast<int>(i);
                    restored = true;
                    break;
                }
            }
        }
    }
    if (!restored) {
        for (size_t i = 0; i < rows.size(); ++i) {
            if (rows[i].item.selectable && rows[i].item.enabled) {
                index = static_cast<int>(i);
                break;
            }
        }
    }

    pointerDown = pointerDragging = pointerContent = false;
    pointerRow = pointerInputRow = pointerInputSuggestion = -1;
    pointerSliderRow = -1;
    pointerSliderReset = false;
    pointerInputField = false;
    scrollOffset = 0.0f;
    if (!preserveSelection && !selection.empty()) select(selection);
    updateSelectionState();
}

void Dialog::layoutContent(float width, const Vector2f &scale) {
    contentHeight = 0.0f;
    for (auto &view : contentViews) {
        const auto style = view.block.style;
        const unsigned int fontSize = contentFont(main, style);
        const float indent = style == DialogContentBlock::Style::ListItem
            ? 16.0f * scale.x : 0.0f;
        float gap = 0.0f;
        switch (style) {
            case DialogContentBlock::Style::Heading: gap = 0.0f; break;
            case DialogContentBlock::Style::Paragraph: gap = 13.0f * scale.y; break;
            case DialogContentBlock::Style::Metadata: gap = 9.0f * scale.y; break;
            case DialogContentBlock::Style::Section: gap = 17.0f * scale.y; break;
            case DialogContentBlock::Style::ListItem: gap = 3.0f * scale.y; break;
        }

        view.text->setCharacterSize(fontSize);
        view.text->setStyle(contentBold(style) ? Text::Bold : Text::Regular);
        view.text->setFillColor(style == DialogContentBlock::Style::Metadata
            ? Color(170, 178, 186) : COLOR_FONT);
        view.text->setOverflow(Text::NewLine);
        const float textWidth = std::max(1.0f, width - indent);
        const std::string wrapped = pplay::TextWrap::wrap(main->getFont(), fontSize,
            view.block.text, textWidth, style == DialogContentBlock::Style::ListItem);
        view.text->setString(wrapped);
        view.text->setSizeMax(textWidth, 0.0f);
        const FloatRect bounds = view.text->getLocalBounds();
        const float naturalTextHeight = std::max(static_cast<float>(fontSize) * 1.18f,
                                                   bounds.top + bounds.height);
        view.top = contentHeight + gap;
        view.height = naturalTextHeight;
        contentHeight = view.top + view.height;
    }
}

void Dialog::updateContentScroll() {
    if (contentClip == nullptr || contentViews.empty()) {
        if (contentClip != nullptr) contentClip->setVisibility(Visibility::Hidden, false);
        contentScrollState.configure(0.0f, 0.0f);
        return;
    }
    contentScrollState.configure(contentHeight, contentViewportHeight);
    contentClip->setVisibility(contentViewportHeight > 0.0f ? Visibility::Visible : Visibility::Hidden, false);
    for (auto &view : contentViews) {
        view.text->setPosition(view.block.style == DialogContentBlock::Style::ListItem
            ? 16.0f * main->getScaling().x : 0.0f,
            view.top - contentScrollState.offset());
    }
}

void Dialog::scrollContent(float delta) {
    if (contentViews.empty()) return;
    contentScrollState.configure(contentHeight, contentViewportHeight);
    const float previous = contentScrollState.offset();
    if (std::fabs(contentScrollState.scrollBy(delta) - previous) < 0.1f) return;
    updateContentScroll();
}

bool Dialog::pointerInContent(const Vector2f &point) const {
    if (contentClip == nullptr || !contentClip->isVisible()) return false;
    const auto dialogPointer = pplay::PointerTransform::fromParent(point).child(*this);
    return dialogPointer.child(*contentClip).contains(*contentClip);
}

void Dialog::positionRow(RowView &row, float x, float y, float width) {
    row.layoutX = x;
    row.layoutWidth = width;
    row.button->setSize(width, rowHeight);
    row.button->setPosition(x, y);
    if (row.background != nullptr) {
        row.background->setSize({width, rowHeight});
        row.background->setPosition(x, y);
    }

    for (auto *line : row.labelLines) delete line;
    row.labelLines.clear();

    if (row.input != nullptr) {
        row.input->setBounds(x, y, width, rowHeight);
        return;
    }

    if (row.slider != nullptr) {
        const Vector2f scale = main->getScaling();
        const float padding = std::max(8.0f * scale.x, 5.0f);
        const float valueWidth = row.valueText != nullptr
            ? std::max(52.0f * scale.x, row.valueWidth + 6.0f * scale.x) : 0.0f;
        const float sliderWidth = std::max(48.0f * scale.x,
            std::min(width * 0.42f, width - valueWidth - padding * 3.0f - 42.0f * scale.x));
        const float sliderX = x + width - padding - valueWidth - sliderWidth;
        const float labelWidth = std::max(1.0f, sliderX - x - padding * 2.0f);
        const unsigned int fontSize = main->getFontSize(Main::FontSize::Medium);
        const std::string label = row.item.label.empty() ? pplay::tr(row.item.name) : row.item.label;
        auto *text = new Text(pplay::TextWrap::ellipsize(main->getFont(), fontSize,
            label, labelWidth), fontSize, main->getFont());
        text->setOutlineThickness(0);
        text->setOrigin(Origin::Left);
        text->setPosition(x + padding, y + rowHeight / 2.0f);
        text->setFillColor(row.item.enabled ? Color(190, 195, 200) : Color(135, 140, 145));
        add(text);
        text->setLayer(2);
        row.labelLines.push_back(text);

        row.slider->setBounds(sliderX, y, sliderWidth, rowHeight,
                              7.0f * scale.x, sliderWidth - 14.0f * scale.x);
        if (row.valueText != nullptr) {
            row.valueText->setString(row.item.value);
            row.valueText->setCharacterSize(main->getFontSize(Main::FontSize::Small));
            row.valueText->setOrigin(Origin::Right);
            row.valueText->setPosition(x + width - padding, y + rowHeight / 2.0f);
        }
        return;
    }

    const Vector2f scale = main->getScaling();
    const float paddingX = std::max(8.0f * scale.x, 5.0f);
    const unsigned int fontSize = row.item.heading
        ? main->getFontSize(Main::FontSize::Large)
        : main->getFontSize(Main::FontSize::Medium);
    const float lineHeight = static_cast<float>(fontSize) * 1.22f;

    if (row.item.trailingValue && !row.item.value.empty()) {
        const float gap = 10.0f * scale.x;
        const float labelWidth = std::max(1.0f, width - paddingX * 2.0f - row.valueWidth - gap);
        const std::string label = row.item.label.empty() ? pplay::tr(row.item.name) : row.item.label;
        auto *text = new Text(pplay::TextWrap::ellipsize(main->getFont(),
            main->getFontSize(Main::FontSize::Medium), label, labelWidth),
            main->getFontSize(Main::FontSize::Medium), main->getFont());
        text->setOutlineThickness(0);
        text->setOrigin(Origin::Left);
        text->setPosition(x + paddingX, y + rowHeight / 2.0f);
        text->setFillColor(row.item.enabled ? Color(190, 195, 200) : Color(135, 140, 145));
        add(text);
        text->setLayer(2);
        row.labelLines.push_back(text);

        if (row.valueText != nullptr) {
            row.valueText->setString(row.item.value);
            row.valueText->setCharacterSize(row.item.valueLarge
                ? main->getFontSize(Main::FontSize::Large) : main->getFontSize(Main::FontSize::Medium));
            row.valueText->setOrigin(Origin::Right);
            row.valueText->setPosition(x + width - paddingX, y + rowHeight / 2.0f);
        }
        return;
    }

    const std::string label = dialogItemLabel(row.item);
    const float shortcutWidth = row.shortcutIcon != nullptr ? row.shortcutIcon->getSize().x : 0.0f;
    const float shortcutGap = shortcutWidth > 0.0f ? 8.0f * scale.x : 0.0f;
    const float textWidth = pplay::DialogShortcutLayout::centeredTextWidth(
        width, shortcutWidth, paddingX, shortcutGap);
    const float textLeft = x + (width - textWidth) * 0.5f;
    if (row.shortcutIcon != nullptr) {
        row.shortcutIcon->setPosition(x + width - paddingX - shortcutWidth,
            y + (rowHeight - row.shortcutIcon->getSize().y) / 2.0f);
        row.shortcutIcon->setVisibility(Visibility::Visible, false);
    }
    const std::string wrapped = row.item.maxLines > 0
        ? dialogLimitedText(main->getFont(), fontSize, label, textWidth, row.item.maxLines)
        : row.item.column >= 0
            ? pplay::TextWrap::ellipsize(main->getFont(), fontSize, label, textWidth)
            : pplay::TextWrap::wrap(main->getFont(), fontSize, label, textWidth, false);
    row.preparedLines = dialogTextLines(wrapped);
    const float totalHeight = static_cast<float>(row.preparedLines.size()) * lineHeight;
    const bool leftAligned = row.item.heading || !row.item.showBackground;

    for (size_t i = 0; i < row.preparedLines.size(); ++i) {
        auto *text = new Text(row.preparedLines[i], fontSize, main->getFont());
        text->setOutlineThickness(0);
        text->setStyle(row.item.heading ? Text::Bold : Text::Regular);
        if (leftAligned) {
            text->setOrigin(Origin::Left);
            text->setPosition(textLeft, y + (rowHeight - totalHeight) / 2.0f +
                              static_cast<float>(i) * lineHeight + lineHeight / 2.0f);
        } else {
            // Center each wrapped line, not merely the text block as a whole.
            text->setOrigin(Origin::Center);
            text->setPosition(textLeft + textWidth / 2.0f, y + (rowHeight - totalHeight) / 2.0f +
                              static_cast<float>(i) * lineHeight + lineHeight / 2.0f);
        }
        text->setFillColor(row.item.enabled ? Color(190, 195, 200) : Color(135, 140, 145));
        add(text);
        text->setLayer(2);
        row.labelLines.push_back(text);
    }
}

void Dialog::layoutRows() {
    if (main == nullptr || title == nullptr) return;
    const Vector2f scale = main->getScaling();
    const float maxHeight = std::max(1.0f, std::min(maximumHeight, main->getSize().y * 0.84f));
    const float marginX = std::max(22.0f * scale.x, 12.0f);
    const float marginY = std::max(20.0f * scale.y, 10.0f);
    const float titleFont = static_cast<float>(main->getFontSize(Main::FontSize::Large));
    const float rowFont = static_cast<float>(main->getFontSize(Main::FontSize::Medium));
    const float buttonPaddingX = std::max(8.0f * scale.x, 5.0f);
    const float buttonPaddingY = std::max(6.0f * scale.y, 4.0f);
    const float buttonGap = std::max(7.0f * scale.x, 4.0f);
    const float minimumRowHeight = std::max(46.0f * scale.y, rowFont * 2.35f);
    rowGap = 6.0f * scale.y;

    const float contentWidth = std::max(1.0f, dialogWidth - marginX * 2.0f);
    title->setCharacterSize(static_cast<unsigned int>(titleFont));
    title->setString(pplay::tr(titleKey));
    title->setVisibility(titleVisible ? Visibility::Visible : Visibility::Hidden, false);
    title->setPosition(marginX, 0.0f);
    title->setSizeMax(contentWidth, titleFont * 2.5f);
    const float titleHeight = titleVisible
        ? std::max(titleFont, title->getLocalBounds().height) : 0.0f;

    auto groupEnd = [&](size_t start) {
        size_t end = start + 1;
        const int group = rows[start].item.rowGroup;
        if (group != 0) {
            while (end < rows.size() &&
                   rows[end].item.position == rows[start].item.position &&
                   rows[end].item.rowGroup == group) ++end;
        }
        return end;
    };

    float tallestButtonText = rowFont * 1.25f;
    for (size_t i = 0; i < rows.size();) {
        const size_t end = groupEnd(i);
        const size_t count = end - i;
        float baseWidth = 0.0f;
        for (size_t j = i; j < end; ++j) baseWidth += rows[j].contentWidth;
        const float available = std::max(1.0f, contentWidth - buttonGap * static_cast<float>(count - 1));
        for (size_t j = i; j < end; ++j) {
            auto &row = rows[j];
            const float width = available * row.contentWidth / std::max(1.0f, baseWidth);
            if (row.input != nullptr) {
                tallestButtonText = std::max(tallestButtonText, rowFont * 1.25f);
            } else if (row.item.trailingValue && !row.item.value.empty()) {
                const float labelWidth = std::max(1.0f, width - buttonPaddingX * 2.0f -
                    row.valueWidth - 10.0f * scale.x);
                const std::string label = row.item.label.empty() ? pplay::tr(row.item.name) : row.item.label;
                auto *measure = new Text(pplay::TextWrap::ellipsize(main->getFont(),
                    static_cast<unsigned int>(rowFont), label, labelWidth),
                    static_cast<unsigned int>(rowFont), main->getFont());
                const FloatRect bounds = measure->getLocalBounds();
                tallestButtonText = std::max(tallestButtonText, bounds.top + bounds.height);
                delete measure;
            } else {
                const std::string label = dialogItemLabel(row.item);
                const unsigned int font = row.item.heading
                    ? main->getFontSize(Main::FontSize::Large) : static_cast<unsigned int>(rowFont);
                const float labelWidth = std::max(1.0f, width - buttonPaddingX * 2.0f);
                const std::string wrapped = row.item.maxLines > 0
                    ? dialogLimitedText(main->getFont(), font, label, labelWidth, row.item.maxLines)
                    : row.item.column >= 0
                        ? pplay::TextWrap::ellipsize(main->getFont(), font, label, labelWidth)
                        : pplay::TextWrap::wrap(main->getFont(), font, label, labelWidth, false);
                const auto lines = dialogTextLines(wrapped);
                const float lineHeight = static_cast<float>(font) * 1.22f;
                tallestButtonText = std::max(tallestButtonText,
                    static_cast<float>(lines.size()) * lineHeight);
            }
        }
        i = end;
    }
    rowHeight = std::max(minimumRowHeight, tallestButtonText + buttonPaddingY * 2.0f);

    layoutContent(contentWidth, scale);

    bodyRowCount = 0;
    int footerRowCount = 0;
    for (size_t i = 0; i < rows.size();) {
        const size_t end = groupEnd(i);
        if (rows[i].item.position == DialogItem::Position::Footer) ++footerRowCount;
        else ++bodyRowCount;
        i = end;
    }

    const float rowsBodyHeight = bodyRowCount > 0
        ? bodyRowCount * rowHeight + (bodyRowCount - 1) * rowGap : 0.0f;
    const float bodyNaturalHeight = contentViews.empty() ? rowsBodyHeight : contentHeight;
    const float footerHeight = footerRowCount > 0
        ? footerRowCount * rowHeight + (footerRowCount - 1) * rowGap : 0.0f;
    const bool separatedFooter = (bodyRowCount > 0 || !contentViews.empty()) && footerRowCount > 0;
    const float separatorGap = separatedFooter ? 11.0f * scale.y : 0.0f;
    const float separatorHeight = std::max(1.0f, scale.y);
    const float titleGap = titleVisible ? 14.0f * scale.y : 0.0f;
    const float footerSeparation = separatedFooter
        ? separatorGap * 2.0f + separatorHeight
        : (footerRowCount > 0 && bodyRowCount == 0 && contentViews.empty()
            ? 6.0f * scale.y : 0.0f);
    const float naturalHeight = marginY + titleHeight + titleGap + bodyNaturalHeight +
                               footerSeparation + footerHeight + marginY;
    dialogHeight = std::min(maxHeight, std::max(1.0f, naturalHeight));

    const Vector2f screen = main->getSize();
    if (anchorEnabled && anchorRect.width > 0.0f && anchorRect.height > 0.0f) {
        const float gap = 8.0f * main->getScaling().x;
        const float minimumLeft = std::max(0.0f, marginX);
        const float maximumLeft = std::max(minimumLeft, screen.x - dialogWidth - marginX);
        const float after = anchorRect.left + anchorRect.width + gap;
        const float before = anchorRect.left - dialogWidth - gap;
        if (after <= maximumLeft) dialogLeft = std::round(after);
        else if (before >= minimumLeft) dialogLeft = std::round(before);
        else dialogLeft = std::max(minimumLeft, std::min(maximumLeft, static_cast<float>(std::round(after))));
    } else {
        dialogLeft = rightAligned
            ? std::max(marginX, static_cast<float>(std::round(screen.x - dialogWidth - marginX)))
            : std::round((screen.x - dialogWidth) / 2.0f);
    }
    if (anchorEnabled && anchorRect.height > 0.0f) {
        const float targetTop = anchorRect.top + anchorRect.height * 0.5f - dialogHeight * 0.5f;
        const float minimumTop = std::max(0.0f, marginY);
        const float maximumTop = std::max(minimumTop, screen.y - dialogHeight - marginY);
        dialogTop = std::max(minimumTop, std::min(maximumTop, static_cast<float>(std::round(targetTop))));
    } else {
        dialogTop = std::round((screen.y - dialogHeight) / 2.0f);
    }
    surface->setSize({dialogWidth, dialogHeight});
    surface->setPosition(dialogLeft, dialogTop);

    title->setPosition(dialogLeft + marginX, dialogTop + marginY);
    bodyTop = dialogTop + marginY + titleHeight + titleGap;

    const float footerTop = footerRowCount > 0
        ? dialogTop + dialogHeight - marginY - footerHeight
        : dialogTop + dialogHeight - marginY;
    bodyBottom = footerRowCount > 0
        ? footerTop - footerSeparation
        : dialogTop + dialogHeight - marginY;
    contentViewportHeight = std::max(0.0f, bodyBottom - bodyTop);

    if (separatedFooter) {
        footerSeparator->setSize({contentWidth, separatorHeight});
        footerSeparator->setPosition(dialogLeft + marginX, footerTop - separatorGap - separatorHeight / 2.0f);
        footerSeparator->setVisibility(Visibility::Visible, false);
    } else {
        footerSeparator->setVisibility(Visibility::Hidden, false);
    }

    if (!contentViews.empty()) {
        contentClip->setPosition(dialogLeft + marginX, bodyTop);
        contentClip->setSize({contentWidth, contentViewportHeight});
        updateContentScroll();
    } else {
        contentClip->setVisibility(Visibility::Hidden, false);
        contentViewportHeight = 0.0f;
        contentScrollState.configure(0.0f, 0.0f);
    }

    const float step = rowHeight + rowGap;
    const float availableBodyHeight = std::max(0.0f, bodyBottom - bodyTop);
    visibleSlots = std::max(1, static_cast<int>((availableBodyHeight + rowGap) / step));
    scrollOffset = std::max(0.0f, std::min(scrollOffset,
        static_cast<float>(std::max(0, bodyRowCount - visibleSlots))));

    int slot = 0;
    for (size_t i = 0; i < rows.size();) {
        const size_t end = groupEnd(i);
        if (rows[i].item.position == DialogItem::Position::Footer) {
            i = end;
            continue;
        }
        const size_t count = end - i;
        float baseWidth = 0.0f;
        for (size_t j = i; j < end; ++j) baseWidth += rows[j].contentWidth;
        const float available = std::max(1.0f, contentWidth - buttonGap * static_cast<float>(count - 1));
        float x = dialogLeft + marginX;
        const float y = bodyTop + (static_cast<float>(slot) - scrollOffset) * step;

        for (size_t j = i; j < end; ++j) {
            auto &row = rows[j];
            const float width = available * row.contentWidth / std::max(1.0f, baseWidth);
            row.bodySlot = slot;
            positionRow(row, x, y, width);
            const bool visible = pplay::DialogScrollLayout::fullyVisible(
                y, rowHeight, bodyTop, bodyBottom);
            if (row.background != nullptr) row.background->setVisibility(visible ? Visibility::Visible : Visibility::Hidden, false);
            row.button->setVisibility(visible ? Visibility::Visible : Visibility::Hidden, false);
            if (row.shortcutIcon != nullptr) row.shortcutIcon->setVisibility(visible ? Visibility::Visible : Visibility::Hidden, false);
            if (row.input != nullptr) row.input->setVisibility(visible ? Visibility::Visible : Visibility::Hidden, false);
            for (auto *line : row.labelLines) line->setVisibility(visible ? Visibility::Visible : Visibility::Hidden, false);
            if (row.valueText != nullptr) row.valueText->setVisibility(visible ? Visibility::Visible : Visibility::Hidden, false);
            x += width + buttonGap;
        }
        ++slot;
        i = end;
    }

    int footerSlot = 0;
    for (size_t i = 0; i < rows.size();) {
        const size_t end = groupEnd(i);
        if (rows[i].item.position != DialogItem::Position::Footer) {
            i = end;
            continue;
        }
        const size_t count = end - i;
        float baseWidth = 0.0f;
        for (size_t j = i; j < end; ++j) baseWidth += rows[j].contentWidth;
        const float available = std::max(1.0f, contentWidth - buttonGap * static_cast<float>(count - 1));
        float x = dialogLeft + marginX;
        const float y = footerTop + static_cast<float>(footerSlot) * step;

        for (size_t j = i; j < end; ++j) {
            auto &row = rows[j];
            const float width = available * row.contentWidth / std::max(1.0f, baseWidth);
            row.bodySlot = -1;
            positionRow(row, x, y, width);
            if (row.background != nullptr) row.background->setVisibility(Visibility::Visible, false);
            row.button->setVisibility(Visibility::Visible, false);
            for (auto *line : row.labelLines) line->setVisibility(Visibility::Visible, false);
            if (row.valueText != nullptr) row.valueText->setVisibility(Visibility::Visible, false);
            x += width + buttonGap;
        }
        ++footerSlot;
        i = end;
    }

    ensureSelectionVisible();
    updateBackdrop();
}

void Dialog::updateSelectionState() {
    for (size_t i = 0; i < rows.size(); ++i) {
        const bool selected = static_cast<int>(i) == index;
        auto &row = rows[i];
        if (row.background != nullptr) {
            if (row.item.selectable && row.item.enabled) {
                row.background->setFillColor(selected ? COLOR_ACCENT : Color(48, 52, 58));
            } else {
                row.background->setFillColor(Color(40, 44, 49));
            }
        }
        const Color labelColor = !row.item.enabled
            ? Color(135, 140, 145)
            : row.item.heading ? COLOR_FONT
            : selected ? COLOR_FONT : Color(190, 195, 200);
        for (auto *line : row.labelLines) line->setFillColor(labelColor);
        if (row.input != nullptr) {
            const bool focusInput = selected && row.item.enabled;
            // Keep a geometry fallback for inline platform keyboards.
            // Switch uses blocking libnx swkbd and must not shift the underlying dialog.
#if !defined(__SWITCH__)
            if (focusInput && isVisible() && !row.input->isFocused() &&
                pplay::Platform::softwareKeyboardTop(main->getSize().x, main->getSize().y) ==
                    pplay::KeyboardAvoidance::UnknownKeyboardTop) {
                const Vector2f scale = main->getScaling();
                const float fallbackTop = std::max(16.0f * scale.y, 10.0f);
                const float gap = std::max(12.0f * scale.y, 8.0f);
                keyboardOffsetY = pplay::KeyboardAvoidance::offset(
                    row.input->getPosition().y, row.input->getSize().y,
                    pplay::KeyboardAvoidance::UnknownKeyboardTop, fallbackTop, gap);
                setPosition(0.0f, keyboardOffsetY);
                if (backdrop != nullptr) backdrop->setPosition(0.0f, -keyboardOffsetY);
            }
#endif
            const std::string textBeforeFocus = row.input->text();
            row.input->setFocused(focusInput);
            if (focusInput && textBeforeFocus != row.input->text()) {
                onTextInputChange(&row.item, row.input->text());
            }
        }
        if (row.valueText != nullptr) {
            row.valueText->setFillColor(selected ? COLOR_FONT
                : row.item.valueAccent ? COLOR_ACCENT : Color(170, 178, 186));
        }
        if (row.shortcutIcon != nullptr) {
            row.shortcutIcon->setFillColor(selected ? COLOR_FONT : Color(170, 178, 186));
        }
    }
}

void Dialog::ensureSelectionVisible() {
    if (index < 0 || index >= static_cast<int>(rows.size())) return;
    const int slot = rows[index].bodySlot;
    if (slot < 0) return;
    if (slot < scrollOffset) scrollOffset = static_cast<float>(slot);
    else if (slot >= scrollOffset + visibleSlots)
        scrollOffset = static_cast<float>(slot - visibleSlots + 1);
    scrollOffset = std::max(0.0f, std::min(scrollOffset,
        static_cast<float>(std::max(0, bodyRowCount - visibleSlots))));
    updateBodyRows();
}

void Dialog::updateBodyRows() {
    const float step = rowHeight + rowGap;
    for (auto &row : rows) {
        if (row.bodySlot < 0) continue;
        const float y = bodyTop + (static_cast<float>(row.bodySlot) - scrollOffset) * step;
        positionRow(row, row.layoutX, y, row.layoutWidth);
        const bool visible = pplay::DialogScrollLayout::fullyVisible(
            y, rowHeight, bodyTop, bodyBottom);
        if (row.background != nullptr) row.background->setVisibility(visible ? Visibility::Visible : Visibility::Hidden, false);
        row.button->setVisibility(visible ? Visibility::Visible : Visibility::Hidden, false);
        if (row.shortcutIcon != nullptr) row.shortcutIcon->setVisibility(visible ? Visibility::Visible : Visibility::Hidden, false);
        if (row.input != nullptr) row.input->setVisibility(visible ? Visibility::Visible : Visibility::Hidden, false);
        for (auto *line : row.labelLines) line->setVisibility(visible ? Visibility::Visible : Visibility::Hidden, false);
        if (row.valueText != nullptr) row.valueText->setVisibility(visible ? Visibility::Visible : Visibility::Hidden, false);
    }
}

void Dialog::moveSelection(int direction) {
    if (rows.empty() || index < 0 || index >= static_cast<int>(rows.size())) return;
    std::vector<const pplay::ControlItem *> items;
    items.reserve(rows.size());
    for (const auto &row : rows) items.push_back(&row.item);
    const int next = pplay::FocusNavigator::move(items, index,
        direction > 0 ? pplay::FocusDirection::Down : pplay::FocusDirection::Up, true);
    if (next != index) index = next;
    ensureSelectionVisible();
    updateSelectionState();
}

void Dialog::moveSelection(int direction, TextInputNextFocused target) {
    if (rows.empty() || index < 0 || index >= static_cast<int>(rows.size())) return;

    std::vector<const pplay::ControlItem *> items;
    items.reserve(rows.size());
    for (const auto &row : rows) items.push_back(&row.item);
    const int first = pplay::FocusNavigator::move(items, index,
        direction > 0 ? pplay::FocusDirection::Down : pplay::FocusDirection::Up, true);
    if (first == index) return;

    int groupStart = first;
    int groupEnd = first;
    const int targetGroup = rows[first].item.rowGroup;
    const auto targetPosition = rows[first].item.position;
    if (targetGroup != 0) {
        while (groupStart > 0 && rows[groupStart - 1].item.rowGroup == targetGroup &&
               rows[groupStart - 1].item.position == targetPosition) --groupStart;
        while (groupEnd + 1 < static_cast<int>(rows.size()) &&
               rows[groupEnd + 1].item.rowGroup == targetGroup &&
               rows[groupEnd + 1].item.position == targetPosition) ++groupEnd;
    }

    std::vector<int> candidates;
    for (int candidate = groupStart; candidate <= groupEnd; ++candidate) {
        if (rows[candidate].item.selectable && rows[candidate].item.enabled) {
            candidates.push_back(candidate);
        }
    }
    if (candidates.empty()) return;

    switch (target) {
        case TextInputNextFocused::Left:
            index = candidates.front();
            break;
        case TextInputNextFocused::Right:
            index = candidates.back();
            break;
        case TextInputNextFocused::Center:
        default:
            index = candidates[candidates.size() / 2];
            break;
    }
    ensureSelectionVisible();
    updateSelectionState();
}

void Dialog::select(const std::string &name) {
    for (size_t i = 0; i < rows.size(); ++i) {
        if (rows[i].item.name == name && rows[i].item.selectable && rows[i].item.enabled) {
            index = static_cast<int>(i);
            ensureSelectionVisible();
            updateSelectionState();
            return;
        }
    }
}

void Dialog::selectId(int id) {
    for (size_t i = 0; i < rows.size(); ++i) {
        if (rows[i].item.id == id && rows[i].item.selectable && rows[i].item.enabled) {
            index = static_cast<int>(i);
            ensureSelectionVisible();
            updateSelectionState();
            return;
        }
    }
}

DialogItem *Dialog::getSelection() {
    return index >= 0 && index < static_cast<int>(rows.size()) ? &rows[index].item : nullptr;
}

void Dialog::setInputSuggestions(const std::string &name, const std::vector<std::string> &suggestions) {
    for (auto &row : rows) {
        if (row.item.name == name && row.input != nullptr) {
            row.input->setSuggestions(suggestions);
            return;
        }
    }
}

void Dialog::setInputValue(const std::string &name, const std::string &value) {
    for (auto &row : rows) {
        if (row.item.name == name && row.input != nullptr) {
            row.input->setText(value);
            return;
        }
    }
}

std::string Dialog::inputValue(const std::string &name) const {
    for (const auto &row : rows) {
        if (row.item.name == name && row.input != nullptr) return row.input->text();
    }
    return {};
}

void Dialog::onOptionSelection(DialogItem *) {}

bool Dialog::onOptionChange(DialogItem *, int) {
    return false;
}

bool Dialog::onOptionSliderChange(DialogItem *, float, bool) { return true; }

void Dialog::applySliderValue(RowView &row, float value, bool commit) {
    if (row.slider == nullptr) return;
    value = std::max(0.0f, std::min(1.0f, value));
    if (!onOptionSliderChange(&row.item, value, commit)) return;
    row.item.slider = value;
    row.slider->setValue(value);
    if (row.valueText != nullptr) {
        const double displayed = std::round(value * row.item.sliderDisplayMax);
        row.item.value = std::to_string(static_cast<long long>(displayed)) + row.item.sliderSuffix;
        row.valueText->setString(row.item.value);
    }
}

void Dialog::onTextInputChange(DialogItem *, const std::string &) {}

void Dialog::onPointerBack() {
    close();
}

int Dialog::hitRow(const Vector2f &point) const {
    const auto dialogPointer = pplay::PointerTransform::fromParent(point).child(*this);
    for (size_t i = 0; i < rows.size(); ++i) {
        const auto &row = rows[i];
        if (row.item.selectable && row.item.enabled && row.button->isVisible() &&
            dialogPointer.child(*row.button).contains(*row.button)) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

bool Dialog::onInput(Input::Player *players) {
    if (!isVisible() || players == nullptr) return false;
    const unsigned int keys = players[0].buttons;
    // A right-click is a context gesture for file rows, not a modal Back action.
    // The topmost dialog owns it so it can never leak to a lower input handler.
    if (keys & pplay::InputMap::PointerContext) {
        pointerDown = pointerDragging = pointerContent = false;
        pointerRow = pointerInputRow = pointerInputSuggestion = -1;
        pointerInputField = false;
        pointerSliderRow = -1;
        pointerSliderReset = false;
        return true;
    }
    if (pointerDown && !(keys & Input::Touch) && !(keys & pplay::InputMap::PointerUp)) {
        pointerDown = pointerDragging = pointerContent = false;
        pointerRow = -1;
    }

    if ((keys & pplay::InputMap::PointerDown) || ((keys & Input::Touch) && !pointerDown)) {
        pointerDown = true;
        pointerDragging = false;
        pointerStart = pointerLast = players[0].touch;
        pointerInputRow = pointerInputSuggestion = -1;
        pointerInputField = false;
        pointerSliderRow = -1;
        pointerSliderReset = false;

        const Vector2f dialogPoint =
            pplay::PointerTransform::fromParent(pointerStart).child(*this).localPosition();
        auto hideInputSuggestionsExcept = [&](size_t keep) {
            for (size_t other = 0; other < rows.size(); ++other) {
                if (other != keep && rows[other].input != nullptr) {
                    rows[other].input->hideSuggestions();
                }
            }
        };
        for (size_t inputIndex = 0; inputIndex < rows.size(); ++inputIndex) {
            if (rows[inputIndex].input == nullptr || !rows[inputIndex].item.enabled ||
                !rows[inputIndex].input->isVisible()) {
                continue;
            }

            TextInput *input = rows[inputIndex].input;
            const int suggestion = input->suggestionAt(dialogPoint);
            if (suggestion >= 0) {
                hideInputSuggestionsExcept(inputIndex);
                index = static_cast<int>(inputIndex);
                updateSelectionState();
                pointerInputRow = index;
                pointerInputSuggestion = suggestion;
                pointerRow = -1;
                pointerContent = false;
                return true;
            }
            if (input->containsField(dialogPoint)) {
                const bool wasFocused = input->isFocused();
                hideInputSuggestionsExcept(inputIndex);
                index = static_cast<int>(inputIndex);
                updateSelectionState();
                pointerInputRow = index;
                pointerInputField = true;
                pointerRow = -1;
                pointerContent = false;
                input->setCursorAt(dialogPoint);
#if defined(__SWITCH__)
                // updateSelectionState() already opened swkbd when focus moved
                // to this field. Reopen only when it was already focused (the
                // user dismissed the keyboard and tapped the field again).
                if (wasFocused && input->requestKeyboard()) {
                    onTextInputChange(&rows[inputIndex].item, input->text());
                }
#else
                if (input->requestKeyboard()) {
                    onTextInputChange(&rows[inputIndex].item, input->text());
                }
#endif
                return true;
            }
        }

        // A press on the title, another row, or the backdrop closes the popup
        // without stealing focus from the text editor.
        hideInputSuggestionsExcept(rows.size());
        pointerRow = hitRow(pointerStart);
        pointerContent = pointerRow < 0 && pointerInContent(pointerStart);
        if (pointerRow >= 0) {
            const bool wasSelected = index == pointerRow;
            index = pointerRow;
            updateSelectionState();
            if (wasSelected && rows[pointerRow].slider != nullptr) {
                const float value = rows[pointerRow].slider->valueAt(dialogPoint, false);
                const bool reset = rows[pointerRow].slider->resetAt(dialogPoint);
                if (value >= 0.0f || reset) {
                    pointerSliderRow = pointerRow;
                    pointerSliderReset = reset;
                    if (reset) applySliderValue(rows[pointerRow], rows[pointerRow].item.sliderDefault, false);
                    else applySliderValue(rows[pointerRow], value, false);
                    if (!reset) rows[pointerRow].slider->setPreview(value);
                }
            }
        }
        return true;
    }

    if (keys & Input::Touch) {
        if (pointerSliderRow >= 0 && pointerSliderRow < static_cast<int>(rows.size()) &&
            rows[pointerSliderRow].slider != nullptr) {
            const Vector2f dialogPoint = pplay::PointerTransform::fromParent(players[0].touch)
                .child(*this).localPosition();
            const float value = rows[pointerSliderRow].slider->valueAt(dialogPoint, true);
            const float dx = players[0].touch.x - pointerStart.x;
            const float dy = players[0].touch.y - pointerStart.y;
            const Vector2f scale = main->getScaling();
            if (std::fabs(dx) > 12.0f * scale.x || std::fabs(dy) > 12.0f * scale.y) {
                pointerDragging = true;
            }
            if (!pointerSliderReset && value >= 0.0f) {
                rows[pointerSliderRow].slider->setPreview(value);
                applySliderValue(rows[pointerSliderRow], value, false);
            }
            pointerLast = players[0].touch;
            return true;
        }
        if (pointerInputRow >= 0) {
            pointerLast = players[0].touch;
            return true;
        }
        if (pointerDown && pointerContent) {
            const Vector2f point = players[0].touch;
            const float dy = point.y - pointerLast.y;
            const float total = point.y - pointerStart.y;
            const Vector2f scale = main->getScaling();
            if (std::fabs(total) > 12.0f * scale.y ||
                std::fabs(point.x - pointerStart.x) > 12.0f * scale.x) {
                pointerDragging = true;
            }
            if (pointerDragging) scrollContent(-dy);
            pointerLast = point;
        } else if (pointerDown && pointerRow >= 0 && rows[pointerRow].bodySlot >= 0) {
            const Vector2f point = players[0].touch;
            const float dy = point.y - pointerLast.y;
            const float total = point.y - pointerStart.y;
            const Vector2f scale = main->getScaling();
            if (std::fabs(total) > 12.0f * scale.y ||
                std::fabs(point.x - pointerStart.x) > 12.0f * scale.x) {
                pointerDragging = true;
            }
            if (pointerDragging) {
                const float step = std::max(1.0f, rowHeight + rowGap);
                scrollOffset = std::max(0.0f, std::min(
                    static_cast<float>(std::max(0, bodyRowCount - visibleSlots)),
                    scrollOffset - dy / step));
                updateBodyRows();
            }
            pointerLast = point;
        }
        return true;
    }

    if (keys & pplay::InputMap::PointerUp) {
        const bool dragged = pointerDragging;
        const int captured = pointerRow;
        const int inputRow = pointerInputRow;
        const int capturedSuggestion = pointerInputSuggestion;
        const bool capturedField = pointerInputField;
        const int sliderRow = pointerSliderRow;
        const bool sliderReset = pointerSliderReset;
        const Vector2f point = players[0].touch;
        const bool inside = point.x >= dialogLeft && point.y >= dialogTop &&
            point.x < dialogLeft + dialogWidth && point.y < dialogTop + dialogHeight;
        pointerDown = pointerDragging = pointerContent = false;
        pointerRow = pointerInputRow = pointerInputSuggestion = -1;
        pointerInputField = false;
        pointerSliderRow = -1;
        pointerSliderReset = false;

        if (sliderRow >= 0 && sliderRow < static_cast<int>(rows.size()) &&
            rows[sliderRow].slider != nullptr) {
            auto &row = rows[sliderRow];
            const Vector2f dialogPoint =
                pplay::PointerTransform::fromParent(point).child(*this).localPosition();
            const float value = sliderReset ? row.item.sliderDefault
                : row.slider->valueAt(dialogPoint, true);
            if (value >= 0.0f) {
                row.slider->clearPreview();
                applySliderValue(row, value, true);
            }
            return true;
        }

        if (!dragged && inputRow >= 0 && inputRow < static_cast<int>(rows.size()) &&
            rows[inputRow].input != nullptr) {
            TextInput *input = rows[inputRow].input;
            const Vector2f dialogPoint =
                pplay::PointerTransform::fromParent(point).child(*this).localPosition();
            if (capturedSuggestion >= 0 && input->suggestionAt(dialogPoint) == capturedSuggestion &&
                input->chooseSuggestion(capturedSuggestion)) {
                // Choosing a history suggestion edits the field; it is not the
                // Search action and must never start a network request by itself.
                onTextInputChange(&rows[inputRow].item, input->text());
            } else if (capturedField) {
                input->setCursorAt(dialogPoint);
            }
            return true;
        }

        if (!dragged) {
            const int released = hitRow(point);
            if (captured >= 0 && released == captured) {
                index = captured;
                updateSelectionState();
                onOptionSelection(&rows[captured].item);
            } else if (!inside && dismissible) {
                onPointerBack();
            }
        }
        return true;
    }

    if (index >= 0 && index < static_cast<int>(rows.size()) &&
        rows[index].input != nullptr && rows[index].item.enabled) {
        DialogItem *item = &rows[index].item;
        if (rows[index].input->updateTextEvents()) {
            onTextInputChange(item, rows[index].input->text());
        }
        bool consumed = false, textChanged = false;
        TextInputNextFocused nextFocused = TextInputNextFocused::Center;
        const TextInput::Action action = rows[index].input->handleInput(
            keys, &consumed, &textChanged, &nextFocused);
        if (textChanged) onTextInputChange(item, rows[index].input->text());
        if (action == TextInput::Action::Submit) {
#if defined(__PS4__) || defined(__PS5__) || defined(__SWITCH__)
            if (rows[index].input->requestKeyboard()) {
                onTextInputChange(item, rows[index].input->text());
            }
#else
            onOptionSelection(item);
#endif
            return true;
        }
        if (action == TextInput::Action::SuggestionSelected) {
            // History selection only fills the input; Search remains an explicit
            // action so it cannot fire while the system keyboard is being used.
            onTextInputChange(item, rows[index].input->text());
            return true;
        }
        if (action == TextInput::Action::Cancel) {
            onPointerBack();
            return true;
        }
        if (action == TextInput::Action::MoveNext) {
            moveSelection(1, nextFocused);
            return true;
        }
        if (consumed) return true;
    }

    // Context-menu rows may advertise a direct hotkey (for example X = Player,
    // Y = Reset). Prefer an available action over the generic modal cancel key.
    if (keys & (Input::X | Input::Y)) {
        for (size_t i = 0; i < rows.size(); ++i) {
            const unsigned int shortcut = rows[i].item.shortcutKeys;
            if (shortcut != 0 && (keys & shortcut) == shortcut &&
                rows[i].item.selectable && rows[i].item.enabled) {
                index = static_cast<int>(i);
                updateSelectionState();
                onOptionSelection(&rows[i].item);
                return true;
            }
        }
    }
    if (keys & (Input::B | Input::X | Input::Quit)) {
        if (dismissible) onPointerBack();
        return true;
    }
    if (keys & Input::Up) {
        if (!contentViews.empty() && bodyRowCount == 0) scrollContent(-(rowHeight + rowGap));
        else moveSelection(-1);
    } else if (keys & Input::Down) {
        if (!contentViews.empty() && bodyRowCount == 0) scrollContent(rowHeight + rowGap);
        else moveSelection(1);
    } else if (keys & (Input::Left | Input::Right)) {
        const bool contentCanScroll = !contentViews.empty() &&
            contentScrollState.canScroll(1.0f) &&
            contentScrollState.offset() < contentScrollState.maxOffset() - 1.0f;
        if ((keys & Input::Right) && bodyRowCount == 0 && contentCanScroll) {
            jumpToEnd();
        } else if (index >= 0 && index < static_cast<int>(rows.size())) {
            const int direction = (keys & Input::Right) ? 1 : -1;
            auto *item = &rows[index].item;
            if (rows[index].slider != nullptr) {
                const float next = std::max(0.0f, std::min(1.0f,
                    item->slider + static_cast<float>(direction) * item->sliderStep));
                applySliderValue(rows[index], next, true);
            } else if (item->selectable && item->enabled && onOptionChange(item, direction)) {
                // A derived dialog owns left/right changes for value rows.
            } else {
                std::vector<const pplay::ControlItem *> items;
                items.reserve(rows.size());
                for (const auto &row : rows) items.push_back(&row.item);
                const int next = pplay::FocusNavigator::move(items, index,
                    direction > 0 ? pplay::FocusDirection::Right : pplay::FocusDirection::Left, false);
                if (next != index) {
                    index = next;
                    updateSelectionState();
                } else if (direction > 0 && item->position == DialogItem::Position::Body) {
                    jumpToEnd();
                }
            }
        }
    } else if ((keys & Input::A) && index >= 0 && index < static_cast<int>(rows.size())) {
        DialogItem *item = &rows[index].item;
        if (item->selectable && item->enabled) {
            if (rows[index].slider != nullptr) {
                applySliderValue(rows[index], item->sliderDefault, true);
            } else {
                onOptionSelection(item);
            }
        }
    }
    return true;
}

void Dialog::jumpToEnd() {
    if (!contentViews.empty()) {
        scrollContent(contentScrollState.maxOffset() - contentScrollState.offset());
    }
    scrollOffset = static_cast<float>(std::max(0, bodyRowCount - visibleSlots));
    int target = -1;
    for (size_t i = 0; i < rows.size(); ++i) {
        if (rows[i].item.position == DialogItem::Position::Footer &&
            rows[i].item.selectable && rows[i].item.enabled) {
            target = static_cast<int>(i);
            break;
        }
    }
    if (target < 0) {
        for (size_t i = rows.size(); i > 0; --i) {
            if (rows[i - 1].item.selectable && rows[i - 1].item.enabled) {
                target = static_cast<int>(i - 1);
                break;
            }
        }
    }
    if (target >= 0) index = target;
    ensureSelectionVisible();
    updateSelectionState();
}

void Dialog::resetKeyboardAvoidance() {
    keyboardOffsetY = 0.0f;
    measuredKeyboardTop = pplay::KeyboardAvoidance::UnknownKeyboardTop;
    nextKeyboardProbe = {};
    setPosition(0.0f, 0.0f);
    if (backdrop != nullptr) {
        backdrop->setPosition(0.0f, 0.0f);
        if (main != nullptr) backdrop->setSize(main->getSize());
    }
}

void Dialog::updateKeyboardAvoidance() {
#if defined(__SWITCH__)
    // swkbd is a blocking system dialog, not an inline keyboard over the app.
    // Never leave the modal shifted after swkbd is dismissed.
    resetKeyboardAvoidance();
    return;
#endif
    if (main == nullptr || !isVisible()) {
        resetKeyboardAvoidance();
        return;
    }

    bool topmost = false;
    const auto &dialogs = dialogRegistry();
    for (auto it = dialogs.rbegin(); it != dialogs.rend(); ++it) {
        if (*it == nullptr || !(*it)->isVisible()) continue;
        topmost = *it == this;
        break;
    }
    if (!topmost || index < 0 || index >= static_cast<int>(rows.size()) ||
        rows[index].input == nullptr || !rows[index].input->isFocused()) {
        resetKeyboardAvoidance();
        return;
    }

    // JNI/window-insets queries are throttled; each modal owns its cached edge
    // so reopening or stacking dialogs cannot reuse stale IME geometry.
    const auto now = std::chrono::steady_clock::now();
    if (now >= nextKeyboardProbe) {
        measuredKeyboardTop = pplay::Platform::softwareKeyboardTop(main->getSize().x, main->getSize().y);
        nextKeyboardProbe = now + std::chrono::milliseconds(100);
    }

    const Vector2f scale = main->getScaling();
    const float fallbackTop = std::max(16.0f * scale.y, 10.0f);
    const float gap = std::max(12.0f * scale.y, 8.0f);
    const float targetOffset = pplay::KeyboardAvoidance::offset(
        rows[index].input->getPosition().y, rows[index].input->getSize().y,
        measuredKeyboardTop, fallbackTop, gap);
    if (std::fabs(targetOffset - keyboardOffsetY) < 0.5f) return;

    keyboardOffsetY = targetOffset;
    setPosition(0.0f, keyboardOffsetY);
    if (backdrop != nullptr) backdrop->setPosition(0.0f, -keyboardOffsetY);
}

void Dialog::onUpdate() {
    if (!isVisible()) return;
    RectangleShape::onUpdate();
    if (index >= 0 && index < static_cast<int>(rows.size()) &&
        rows[index].input != nullptr && rows[index].input->updateTextEvents()) {
        onTextInputChange(&rows[index].item, rows[index].input->text());
    }
    const Vector2f screen = main->getSize();
    const Vector2f scale = main->getScaling();
    if (std::fabs(screen.x - appliedScreen.x) > 0.001f ||
        std::fabs(screen.y - appliedScreen.y) > 0.001f ||
        std::fabs(scale.x - appliedScale.x) > 0.001f ||
        std::fabs(scale.y - appliedScale.y) > 0.001f) {
        setSize(screen);
        layoutShell();
    }
    updateKeyboardAvoidance();
}
