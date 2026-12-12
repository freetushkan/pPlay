#ifndef PPLAY_OPEN_FILE_DIALOG_H
#define PPLAY_OPEN_FILE_DIALOG_H

#include <functional>
#include <string>
#include <vector>

#include "dialog.h"

class OpenFileDialog : public Dialog {
public:
    using Handler = std::function<void(const std::string &)>;
    using FileFilter = std::function<bool(const std::string &)>;

    OpenFileDialog(Main *main, const c2d::FloatRect &rect);
    void open(const std::string &directory, const std::vector<std::string> &extensions,
              Handler handler, FileFilter includeFile = {});

protected:
    void onOptionSelection(DialogItem *item) override;
    void onPointerBack() override;

private:
    void navigate(const std::string &directory);

    std::vector<std::string> extensions;
    std::string currentPath;
    std::string browseRoot;
    Handler handler;
    FileFilter includeFile;
};

#endif // PPLAY_OPEN_FILE_DIALOG_H
