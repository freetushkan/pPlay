#ifndef PPLAY_P2PLAY_DIALOG_H
#define PPLAY_P2PLAY_DIALOG_H

#include <chrono>
#include <functional>
#include <string>
#include <vector>

#include "dialog.h"

class Main;

class P2PlayWaitScope {
public:
    explicit P2PlayWaitScope(Main *owner);
    ~P2PlayWaitScope();
    P2PlayWaitScope(const P2PlayWaitScope &) = delete;
    P2PlayWaitScope &operator=(const P2PlayWaitScope &) = delete;
    void hide();
private:
    Main *main = nullptr;
};

// P2Play-specific dialog actions and refresh policy. Visuals, focus, layout,
// pointer handling and controller navigation are inherited from Dialog.
class P2PlayDialog : public Dialog {
public:
    using Handler = std::function<void(const std::string &, const std::string &, int, int)>;

    P2PlayDialog(Main *main, const c2d::FloatRect &rect, Handler handler);

    void open(const std::string &title, const std::vector<DialogItem> &items,
              const std::string &selection = {}, bool preserveSelection = false,
              bool periodicRefresh = false);
    void openContent(const std::string &title, const std::vector<DialogItem> &items,
                     const std::vector<DialogContentBlock> &content,
                     const std::string &selection = {}, bool preserveSelection = false);
    void onUpdate() override;

protected:
    void onOptionSelection(DialogItem *item) override;
    bool onOptionChange(DialogItem *item, int direction) override;
    bool onOptionSliderChange(DialogItem *item, float value, bool commit) override;
    void onTextInputChange(DialogItem *item, const std::string &value) override;
    void onPointerBack() override;

private:
    Handler handler;
    bool periodicRefresh = false;
    std::chrono::steady_clock::time_point nextRefresh{};
};

#endif // PPLAY_P2PLAY_DIALOG_H
