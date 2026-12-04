#ifndef PPLAY_CONTEXT_MENU_DIALOG_H
#define PPLAY_CONTEXT_MENU_DIALOG_H

#include <functional>
#include "dialog.h"

class FilerContextDialog : public Dialog {
public:
    using Handler = std::function<void(int)>;

    FilerContextDialog(Main *main, const c2d::FloatRect &rect);
    void open(const std::vector<DialogItem> &items,
              const c2d::FloatRect &anchor, const c2d::FloatRect &spotlight,
              Handler handler);
    void close() override;

protected:
    void onOptionSelection(DialogItem *item) override;
    void onPointerBack() override;

private:
    Handler handler;
};

#endif // PPLAY_CONTEXT_MENU_DIALOG_H
