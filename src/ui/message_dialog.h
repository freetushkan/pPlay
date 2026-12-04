#ifndef PPLAY_MESSAGE_DIALOG_H
#define PPLAY_MESSAGE_DIALOG_H

#include <string>

#include "dialog.h"

class Main;

// Synchronous text-entry adapter over the shared Dialog/TextInput controls.
class TextEntryDialog : public Dialog {
public:
    TextEntryDialog(Main *main, const c2d::FloatRect &rect);

    void openText(const std::string &title, const std::string &value);
    bool isComplete() const { return completed; }
    bool accepted() const { return wasAccepted; }
    std::string value() const { return inputValue("text-entry"); }

protected:
    void onOptionSelection(DialogItem *item) override;
    void onPointerBack() override;

private:
    bool completed = false;
    bool wasAccepted = false;
};

// Synchronous-message adapter over the shared modal Dialog stack. The caller
// pumps Main input/rendering and receives the legacy MessageBox return codes.
class MessageDialog : public Dialog {
public:
    MessageDialog(Main *main, const c2d::FloatRect &rect);

    void openMessage(const std::string &title, const std::string &message,
                     const std::string &buttonLeft, const std::string &buttonRight,
                     bool dismissible);

    bool isComplete() const { return completed; }
    int result() const { return resultCode; }

protected:
    void onOptionSelection(DialogItem *item) override;
    void onPointerBack() override;

private:
    bool completed = false;
    int resultCode = -1;
};

#endif // PPLAY_MESSAGE_DIALOG_H
