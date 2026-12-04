#include <utility>

#include "main.h"
#include "p2play_dialog.h"

P2PlayWaitScope::P2PlayWaitScope(Main *owner) : main(owner) {
    if (main != nullptr) main->showWaitOverlay(pplay::tr("Wait"));
}

P2PlayWaitScope::~P2PlayWaitScope() {
    hide();
}

void P2PlayWaitScope::hide() {
    if (main != nullptr) {
        main->hideWaitOverlay();
        main = nullptr;
    }
}

P2PlayDialog::P2PlayDialog(Main *owner, const c2d::FloatRect &rect, Handler callback)
    : Dialog(owner, rect), handler(std::move(callback)) {}

void P2PlayDialog::open(const std::string &title, const std::vector<DialogItem> &items,
                        const std::string &selection, bool preserveSelection,
                        bool refresh) {
    Dialog::open(title, items, selection, preserveSelection);
    periodicRefresh = refresh;
    nextRefresh = std::chrono::steady_clock::now() + std::chrono::seconds(15);
}

void P2PlayDialog::openContent(const std::string &title, const std::vector<DialogItem> &items,
                                const std::vector<DialogContentBlock> &content,
                                const std::string &selection, bool preserveSelection) {
    Dialog::open(title, items, content, selection, preserveSelection);
    periodicRefresh = false;
}

void P2PlayDialog::onOptionSelection(DialogItem *item) {
    if (item != nullptr && item->enabled && item->selectable && handler) {
        handler(item->name, item->payload, item->id, 0);
    }
}

bool P2PlayDialog::onOptionSliderChange(DialogItem *item, float value, bool commit) {
    if (item == nullptr || handler == nullptr) return false;
    handler(item->name + "-slider", std::to_string(value), item->id, commit ? 1 : 0);
    return true;
}

void P2PlayDialog::onTextInputChange(DialogItem *item, const std::string &value) {
    if (item != nullptr && item->textInput && handler) {
        handler(item->name, value, item->id, -1);
    }
}

bool P2PlayDialog::onOptionChange(DialogItem *item, int direction) {
    if (item == nullptr || !item->enabled || !item->selectable || !handler || direction == 0) {
        return false;
    }
    if (item->name != "filter-category" && item->name != "filter-sort" &&
        item->name != "filter-order") {
        return false;
    }
    handler(item->name, item->payload, item->id, direction);
    return true;
}

void P2PlayDialog::onPointerBack() {
    if (handler) handler("dialog-back", "", 0, 0);
}

void P2PlayDialog::onUpdate() {
    Dialog::onUpdate();
    if (!isVisible() || !periodicRefresh || !handler ||
        std::chrono::steady_clock::now() < nextRefresh) {
        return;
    }
    nextRefresh = std::chrono::steady_clock::now() + std::chrono::seconds(15);
    DialogItem *selected = getSelection();
    handler("manage-auto-refresh", selected != nullptr ? selected->payload : std::string(),
            selected != nullptr ? selected->id : 0, 0);
}
