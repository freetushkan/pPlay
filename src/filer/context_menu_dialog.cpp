#include <utility>

#include "context_menu_dialog.h"

FilerContextDialog::FilerContextDialog(Main *owner, const c2d::FloatRect &rect)
    : Dialog(owner, rect) {
    setRightAligned(true);
    setTitleVisible(false);
}

void FilerContextDialog::open(const std::vector<DialogItem> &items,
                              const c2d::FloatRect &anchor,
                              const c2d::FloatRect &spotlight, Handler callback) {
    handler = std::move(callback);
    setDismissible(true);
    setRightAligned(true);
    setAnchorRect(anchor);
    if (spotlight.width > 0.0f && spotlight.height > 0.0f) {
        setSpotlightRect(spotlight);
    } else {
        clearSpotlightRect();
    }
    Dialog::open("", items);
}

void FilerContextDialog::close() {
    handler = {};
    clearSpotlightRect();
    clearAnchorRect();
    Dialog::close();
}

void FilerContextDialog::onOptionSelection(DialogItem *item) {
    if (item == nullptr || !item->enabled || item->name == "context-close") {
        close();
        return;
    }
    Handler callback = std::move(handler);
    const int action = item->id;
    handler = {};
    clearSpotlightRect();
    clearAnchorRect();
    Dialog::close();
    if (callback) callback(action);
}

void FilerContextDialog::onPointerBack() {
    close();
}
