#include <utility>
#include <vector>

#include "message_dialog.h"
#include "cross2d/c2d.h"
#include "keyboard.h"
#include "i18n.h"

TextEntryDialog::TextEntryDialog(Main *owner, const c2d::FloatRect &rect)
    : Dialog(owner, rect) {}

void TextEntryDialog::openText(const std::string &title, const std::string &value) {
    completed = false;
    wasAccepted = false;
    setDismissible(true);

    DialogItem input;
    input.name = "text-entry";
    input.label = pplay::tr("Text");
    input.value = value;
    input.textInput = true;
    input.selectable = true;
    input.maxLength = pplay::Keyboard::maxLength(false);

    DialogItem accept;
    accept.name = "text-entry-accept";
    accept.label = pplay::tr("OK");
    accept.position = DialogItem::Position::Footer;
    accept.rowGroup = 1;

    DialogItem cancel;
    cancel.name = "text-entry-cancel";
    cancel.label = pplay::tr("Cancel");
    cancel.position = DialogItem::Position::Footer;
    cancel.rowGroup = 1;

    Dialog::open(title, {input, accept, cancel}, "text-entry");
}

void TextEntryDialog::onOptionSelection(DialogItem *item) {
    if (item == nullptr) return;
    wasAccepted = item->name == "text-entry" || item->name == "text-entry-accept";
    completed = true;
}

void TextEntryDialog::onPointerBack() {
    wasAccepted = false;
    completed = true;
}

MessageDialog::MessageDialog(Main *owner, const c2d::FloatRect &rect)
    : Dialog(owner, rect) {}

void MessageDialog::openMessage(const std::string &title, const std::string &message,
                                const std::string &buttonLeft, const std::string &buttonRight,
                                bool canDismiss) {
    completed = false;
    resultCode = -1;
    setDismissible(canDismiss);

    std::vector<DialogItem> items;
    const bool twoButtons = !buttonRight.empty();
    if (!buttonLeft.empty() || twoButtons) {
        DialogItem left;
        left.name = "message-left";
        left.label = buttonLeft.empty() ? " " : buttonLeft;
        left.position = DialogItem::Position::Footer;
        left.rowGroup = 1;
        items.push_back(std::move(left));
    }
    if (twoButtons) {
        DialogItem right;
        right.name = "message-right";
        right.label = buttonRight;
        right.position = DialogItem::Position::Footer;
        right.rowGroup = 1;
        items.push_back(std::move(right));
    }

    std::vector<DialogContentBlock> content;
    if (!message.empty()) {
        content.push_back({DialogContentBlock::Style::Paragraph, message});
    }
    Dialog::open(title, items, content,
                 items.empty() ? std::string() : items.front().name);
}

void MessageDialog::onOptionSelection(DialogItem *item) {
    if (item == nullptr) return;
    if (item->name == "message-right") resultCode = c2d::MessageBox::RIGHT;
    else resultCode = c2d::MessageBox::LEFT;
    completed = true;
}

void MessageDialog::onPointerBack() {
    resultCode = c2d::MessageBox::CANCEL;
    completed = true;
}
