#include <algorithm>
#include <cctype>
#include <utility>

#include "open_file_dialog.h"

#include "file_picker_path.h"
#include "io.h"
#include "main.h"
#include "paths.h"
#include "pplay_config.h"

using namespace c2d;

namespace {
    bool pickerMatchesExtension(const std::string &name,
                                 const std::vector<std::string> &extensions) {
        if (extensions.empty()) return true;
        for (const auto &extension : extensions) {
            if (extension.empty() || name.size() < extension.size()) continue;
            const size_t start = name.size() - extension.size();
            bool matches = true;
            for (size_t i = 0; i < extension.size(); ++i) {
                const auto a = static_cast<unsigned char>(name[start + i]);
                const auto b = static_cast<unsigned char>(extension[i]);
                if (std::tolower(a) != std::tolower(b)) {
                    matches = false;
                    break;
                }
            }
            if (matches) return true;
        }
        return false;
    }

    const auto pickerLess = [](const auto &left, const auto &right) {
        if (left.type == Io::Type::Directory && right.type != Io::Type::Directory) return true;
        if (left.type != Io::Type::Directory && right.type == Io::Type::Directory) return false;
        std::string a = left.name, b = right.name;
        std::transform(a.begin(), a.end(), a.begin(), [](unsigned char ch) {
            return static_cast<char>(std::tolower(ch));
        });
        std::transform(b.begin(), b.end(), b.begin(), [](unsigned char ch) {
            return static_cast<char>(std::tolower(ch));
        });
        return a < b;
    };
}

OpenFileDialog::OpenFileDialog(Main *owner, const FloatRect &rect) : Dialog(owner, rect) {}

void OpenFileDialog::open(const std::string &directory, const std::vector<std::string> &fileExtensions,
                          Handler callback, FileFilter filePredicate) {
    extensions = fileExtensions;
    handler = std::move(callback);
    includeFile = std::move(filePredicate);
    setDismissible(true);
    currentPath = pplay::FilePickerPath::normalizeDirectory(directory);
    if (currentPath.empty()) currentPath = "/";

    auto *io = pplay::Io::get();
    if (io != nullptr && io->getDeviceType(currentPath) != pplay::Io::DeviceType::Local) {
        browseRoot = io->getNetworkRoot(currentPath);
        if (browseRoot.empty()) browseRoot = currentPath;
    } else {
        browseRoot = pplay::FilePickerPath::rootDirectory(currentPath);
    }
    browseRoot = pplay::FilePickerPath::normalizeDirectory(browseRoot);
    navigate(currentPath);
}

void OpenFileDialog::navigate(const std::string &directory) {
    auto *io = pplay::Io::get();
    currentPath = pplay::FilePickerPath::normalizeDirectory(directory);
    std::vector<DialogItem> items;

    if (io == nullptr) {
        DialogItem empty;
        empty.name = "picker-empty";
        empty.label = pplay::tr("No files found");
        empty.selectable = false;
        empty.showBackground = false;
        items.push_back(std::move(empty));
    } else {
        const auto device = io->getDeviceType(currentPath);
        const bool showHidden = main->getConfig()->getOption(OPT_SHOW_HIDDEN)->getInteger() != 0;
        auto files = io->getDirList(device, extensions, currentPath,
                                    io->networkTimeout(currentPath), true, showHidden);
        const std::string error = io->getLastError();
        std::stable_sort(files.begin(), files.end(), pickerLess);

        if (!error.empty()) {
            DialogItem status;
            status.name = "picker-status";
            status.label = error;
            status.selectable = false;
            status.showBackground = false;
            items.push_back(std::move(status));
        }

        const std::string parent = pplay::FilePickerPath::parentDirectory(currentPath);
        if (parent != currentPath && pplay::FilePickerPath::isWithinRoot(parent, browseRoot)) {
            DialogItem up;
            up.name = "open-directory";
            up.label = "..";
            up.payload = parent;
            up.id = static_cast<int>(items.size()) + 1;
            items.push_back(std::move(up));
        }

        size_t visibleFiles = 0;
        for (const auto &file : files) {
            if (file.type != Io::Type::Directory && file.type != Io::Type::File) continue;
            // Keep virtual directories navigable, but never expose service/action
            // entries as selectable files in an extension-restricted picker.
            if (file.type == Io::Type::File) {
                if (!pickerMatchesExtension(file.name, extensions)) continue;
                if (includeFile && !includeFile(file.path)) continue;
            }
            ++visibleFiles;
            DialogItem item;
            item.name = file.type == Io::Type::Directory ? "open-directory" : "open-file";
            item.label = file.name;
            item.payload = file.path;
            item.id = static_cast<int>(items.size()) + 1;
            items.push_back(std::move(item));
        }

        if (visibleFiles == 0 && items.empty()) {
            DialogItem empty;
            empty.name = "picker-empty";
            empty.label = pplay::tr("No files found");
            empty.selectable = false;
            empty.showBackground = false;
            items.push_back(std::move(empty));
        }
    }

    DialogItem cancel;
    cancel.name = "cancel";
    cancel.label = pplay::tr("Cancel");
    cancel.position = DialogItem::Position::Footer;
    cancel.rowGroup = 2;
    items.push_back(std::move(cancel));
    Dialog::open("Open file", items);
}

void OpenFileDialog::onOptionSelection(DialogItem *item) {
    if (item == nullptr || !item->enabled) return;
    if (item->name == "cancel") {
        handler = {};
        close();
    } else if (item->name == "open-directory") {
        navigate(item->payload);
    } else if (item->name == "open-file") {
        const std::string selectedPath = item->payload;
        Handler callback = std::move(handler);
        handler = {};
        close();
        if (callback) callback(selectedPath);
    }
}

void OpenFileDialog::onPointerBack() {
    handler = {};
    Dialog::onPointerBack();
}
