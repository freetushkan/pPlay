//
// Main: the local / network / usb module shown, the last location saved.
//

#include <cstdlib>

#include "main.h"
#include "paths.h"
#include "saved.h"
#include "playlists.h"
#include "torrserve.h"
#include "platform.h"
#include "pplay_config.h"
#include "io.h"
#include "p2play.h"

using namespace c2d;
using namespace pplay;

static int parseNetworkModule(const std::string &module, int networks) {
    if (module.rfind("NETWORK", 0) != 0) {
        return -1;
    }
    int index = std::atoi(module.substr(7).c_str());
    return index >= 1 && index <= networks ? index : -1;
}

static std::string networkModuleName(int index) {
    return "NETWORK" + std::to_string(index);
}

static std::string p2playRestoreLocation(const std::string &root, const std::string &sourcePath) {
    // A media file is not a stable Filer location. Resolve it to its owning torrent
    // folder, then reject History, catalog and transient action directories.
    const std::string path = pplay::P2Play::directoryForRestore(sourcePath);
    if (!pplay::P2Play::isLibraryListingPath(path) &&
        !pplay::P2Play::isLibraryDirectoryPath(path)) {
        return root;
    }
    return path;
}

void Main::showLast(bool showWaitOverlay) {
    setCurrentModuleIndex(parseNetworkModule(config->getOption(OPT_LAST_MODULE)->getString(), config->getNetworkCount()));
    if (!showWaitOverlay && currentModuleIndex > 0) {
        const std::string networkRoot = config->getOption(PPLAYConfig::networkOption(currentModuleIndex))->getString();
        if (pplayIo->isEmbeddedNetwork(networkRoot) && !pplayIo->embeddedReady()) {
            // Let the first frame render while the embedded core starts. The listing
            // and any saved playback session are restored when onUpdate sees it ready.
            startupP2PlayRestorePending = true;
            return;
        }
    }
#ifdef __SWITCH__
    if (config->getOption(OPT_LAST_MODULE)->getString() == "USB") {
        show(MenuType::Usb, showWaitOverlay);
        return;
    }
#endif
    if (config->getOption(OPT_LAST_MODULE)->getString() == "SAVED") {
        show(MenuType::Saved, showWaitOverlay);
        return;
    }
    if (config->getOption(OPT_LAST_MODULE)->getString() == "PLAYLISTS") {
        show(MenuType::Playlists, showWaitOverlay);
        return;
    }
    show(currentModuleIndex > 0 ? MenuType::Network : MenuType::Local, showWaitOverlay);
}

void Main::show(MenuType type, bool showWaitOverlay) {
    if (showWaitOverlay) startupP2PlayRestorePending = false;
    if (player->getMpv()->isStopped() && player->isFullscreen()) {
        player->setFullscreen(false);
    }

    filer->setVisibility(Visibility::Visible, true);
    if (type == MenuType::Local && config->getOption(OPT_SHOW_LOCAL)->getInteger() == 0) {
        // No recursion through failed/empty sources. Settings and Exit remain usable
        // even on a fresh configuration with every content section hidden.
        for (int i = 1; i <= config->getNetworkCount(); ++i) {
            if (!config->getOption(PPLAYConfig::networkOption(i))->getString().empty()) {
                setCurrentModuleIndex(i);
                show(MenuType::Network, showWaitOverlay);
                return;
            }
        }
        if (config->getOption(OPT_SHOW_SAVED)->getInteger() != 0 && pplay::Saved::any()) {
            show(MenuType::Saved, showWaitOverlay);
            return;
        }
        if (config->getOption(OPT_SHOW_PLAYLISTS)->getInteger() != 0 && pplay::Playlists::any()) {
            show(MenuType::Playlists, showWaitOverlay);
            return;
        }
        setCurrentModuleIndex(0);
        filer->getDir("", showWaitOverlay);
        filer->clearHistory();
        return;
    }
    if (type == MenuType::Local) {
#ifdef __SWITCH__
        usbExit();
#endif
        setCurrentModuleIndex(-1);
        std::string path = Paths::normalizePath(config->getOption(OPT_LAST_LOCAL_PATH)->getString());
        if (path.empty()) {
            path = config->getOption(OPT_HOME_PATH)->getString();
        }
        std::string dirPath = Paths::extractDirPath(path);
        if (!filer->getDir(dirPath, showWaitOverlay)) {
            if (filer->getDir(config->getOption(OPT_HOME_PATH)->getString(), showWaitOverlay)) {
                filer->clearHistory();
            }
        } else {
            filer->selectByPath(path);
        }
    } else if (type == MenuType::Saved) {
#ifdef __SWITCH__
        usbExit();
#endif
        setCurrentModuleIndex(MODULE_SAVED);
        std::string root = c2d::Utility::removeLastSlash(pplay::Saved::root());
        if (!pplayIo->exist(root)) {
            pplayIo->create(root);
        }
        std::string path = config->getOption(OPT_LAST_SAVED_PATH)->getString();
        if (!pplay::Saved::isInside(path)) {
            path = root;
        }
        std::string dir = Paths::extractDirPath(path);
        if (path == root || !pplay::Saved::hasDir(dir) || !filer->getDir(dir, showWaitOverlay)) {
            filer->getDir(root, showWaitOverlay);
        } else {
            filer->selectByPath(path);
        }
        filer->clearHistory();
    } else if (type == MenuType::Playlists) {
#ifdef __SWITCH__
        usbExit();
#endif
        setCurrentModuleIndex(MODULE_PLAYLISTS);
        std::string root = pplay::Playlists::root();
        if (!pplayIo->exist(root)) {
            pplayIo->create(root);
        }
        std::string path = config->getOption(OPT_LAST_PLAYLISTS_PATH)->getString();
        std::string dir = Paths::extractDirPath(path);
        dir = c2d::Utility::removeLastSlash(dir);
        // the last playlist opened, else the list
        if (pplay::Playlists::isPlaylist(dir) && pplayIo->exist(dir) && filer->getDir(dir, showWaitOverlay)) {
            filer->setSelection(std::atoi(Paths::getLeafName(path).c_str()));
        } else {
            filer->getDir(root, showWaitOverlay);
            filer->selectByPath(path);
        }
        filer->clearHistory();
#ifdef __SWITCH__
    } else if (type == MenuType::Usb) {
        setCurrentModuleIndex(-2);
        usbInit();
        usbWaitForDevice();
        pplay::Utility::log(pplay::Utility::LogLevel::Info, "Main::usb path=ums_list");
        if (!filer->getDir("ums_list", showWaitOverlay)) {
            show(MenuType::Local, showWaitOverlay);
            return;
        }
#endif
    } else {
#ifdef __SWITCH__
        usbExit();
#endif
        std::string network = config->getOption(PPLAYConfig::networkOption(currentModuleIndex))->getString();
        if (network.empty()) {
            show(MenuType::Local, showWaitOverlay);
            return;
        }
        std::string root = Paths::ensureTrailingSlash(network);
        const char *lastOption = PPLAYConfig::networkLastOption(currentModuleIndex);
        std::string path = config->getOption(lastOption)->getString();
        const auto networkType = pplayIo->getNetworkType(root);
        const bool p2playNetwork = networkType == pplay::Io::NetworkType::P2Play ||
                                   networkType == pplay::Io::NetworkType::P2PlayEmbedded;
        if (pplayIo->getDeviceType(path) == pplay::Io::DeviceType::Local ||
            !c2d::Utility::startWith(path, root) || path.empty()) {
            path = root;
        }
        if (p2playNetwork) {
            path = p2playRestoreLocation(root, path);
            config->getOption(lastOption)->setString(path);
        }
        std::string dirPath = p2playNetwork ? path : std::string();
        if (dirPath.empty()) dirPath = Paths::extractDirPath(path);
        if (!filer->getDir(dirPath, showWaitOverlay)) {
            if (!filer->getDir(root, showWaitOverlay)) {
                showMessage(pplay::tr("ERROR"), filer->getError(), pplay::tr("OK"));
                setCurrentModuleIndex(0);
                filer->getDir("", showWaitOverlay);
            }
        } else {
            filer->selectByPath(path);
        }
        filer->clearHistory();
    }
}

void Main::openLink(const std::string &url, const std::string &name) {
    // current network first: one host may be in several networks
    std::vector<int> order;
    if (currentModuleIndex > 0) {
        order.push_back(currentModuleIndex);
    }
    for (int i = 1; i <= config->getNetworkCount(); i++) {
        if (i != currentModuleIndex) {
            order.push_back(i);
        }
    }
    // TS Silo: the network of its token, if one has it (its user's torrents)
    const std::string token = TorrServe::linkToken(url);
    if (!token.empty()) {
        std::vector<int> owners;
        for (int i: order) {
            std::string network =
                    Paths::ensureTrailingSlash(config->getOption(PPLAYConfig::networkOption(i))->getString());
            int timeout = config->getOption(PPLAYConfig::networkTimeoutOption(i))->getInteger();
            if (network != "/" && TorrServe::isLinkOf(network, url) && TorrServe::siloToken(network, timeout) == token) {
                owners.push_back(i);
            }
        }
        if (!owners.empty()) {
            order = owners;
        }
    }
    for (int i: order) {
        int timeout = config->getOption(PPLAYConfig::networkTimeoutOption(i))->getInteger();
        std::string network = Paths::ensureTrailingSlash(config->getOption(PPLAYConfig::networkOption(i))->getString());
        if (network == "/" || pplayIo->getDeviceType(network) != pplay::Io::DeviceType::TorrServe
            || !TorrServe::isLinkOf(network, url)) {
            continue;
        }
        c2d::Io::File found;
        if (!TorrServe::findLinkFile(network, url, timeout, &found)) {
            continue;
        }
        setCurrentModuleIndex(i);
        // not over a fullscreen player (its keys would go to the filer)
        if (!player->isFullscreen()) {
            filer->setVisibility(Visibility::Visible, true);
        }
        if (filer->getDir(Paths::extractDirPath(found.path))) {
            filer->selectByPath(found.path);
            filer->clearHistory();
            MediaFile file = filer->getSelection();
            if (file.path == found.path) {
                pplay::Utility::log(pplay::Utility::LogLevel::Info, "Main: link of network " + std::to_string(i)
                                                                            + ": " + found.path);
                syncLastLocation();
                player->setFullscreen(true);
                player->load(file);
                return;
            }
        }
    }
    c2d::Io::File file(name, url, c2d::Io::Type::File, 0);
    player->setFullscreen(true);
    player->load(MediaFile(file, MediaInfo(file)));
}

int Main::moduleOf(const std::string &path) {
    if (pplayIo->getDeviceType(path) == pplay::Io::DeviceType::Local) {
        return pplay::Saved::isInside(path) ? MODULE_SAVED : -1;
    }
    for (int i = 1; i <= config->getNetworkCount(); i++) {
        std::string network = config->getOption(PPLAYConfig::networkOption(i))->getString();
        if (!network.empty() && c2d::Utility::startWith(path, Paths::ensureTrailingSlash(network))) {
            return i;
        }
    }
    return -1;
}

void Main::closeForRest() {
    resting = true;
    quit();
}

void Main::startSleepCountdown() {
    sleepCountdown = true;
    countdownShown = -1;
    countdownClock.restart();
}

void Main::goToSleep() {
    if (!pplay::Platform::hasStandby()) {
        blackout->setVisibility(Visibility::Visible);
        return;
    }
    // the app may not get a suspend event
    resting = true;
    keepSession();
    config->save();
    resting = false;
    pplay::Platform::sleepNow();
}

void Main::keepSession() {
    std::string session;
    if (!player->getMpv()->isStopped()) {
        player->keepProgressNow();
        // flags: fullscreen, R: closed for the rest mode
        session = std::string(player->isFullscreen() ? "1" : "0") + (resting ? "R" : "") + "|"
                  + player->getFile().path;
        // the last location: the playing file (the list may show another one), else kept
        std::string path = player->getFile().path;
        int module = moduleOf(path);
        if (config->getOption(OPT_RESTORE_LOCATION)->getInteger() != 0) {
            if (module > 0) {
                config->getOption(OPT_LAST_MODULE)->setString(networkModuleName(module));
                const std::string networkRoot = Paths::ensureTrailingSlash(
                    config->getOption(PPLAYConfig::networkOption(module))->getString());
                const auto networkType = pplayIo->getNetworkType(networkRoot);
                const bool p2playNetwork = networkType == pplay::Io::NetworkType::P2Play ||
                                           networkType == pplay::Io::NetworkType::P2PlayEmbedded;
                const std::string lastLocation = p2playNetwork
                    ? p2playRestoreLocation(networkRoot, path) : path;
                config->getOption(PPLAYConfig::networkLastOption(module))->setString(lastLocation);
            } else if (module == MODULE_SAVED) {
                config->getOption(OPT_LAST_MODULE)->setString("SAVED");
                config->getOption(OPT_LAST_SAVED_PATH)->setString(path);
            } else {
                config->getOption(OPT_LAST_MODULE)->setString("LOCAL");
                config->getOption(OPT_LAST_LOCAL_PATH)->setString(path);
            }
        }
        pplay::Utility::log(pplay::Utility::LogLevel::Info, "Main: session kept: " + path);
    }
    config->getOption(OPT_REST_SESSION)->setString(session);
}

void Main::restoreSession(bool showWaitOverlay) {
    if (startupP2PlayRestorePending && !showWaitOverlay) return;
    std::string session = config->getOption(OPT_REST_SESSION)->getString();
    if (session.size() < 3) {
        return;
    }
    // once: a file failing here is not retried at each start
    config->getOption(OPT_REST_SESSION)->setString("");
    config->save();
    size_t bar = session.find('|');
    if (bar == std::string::npos) {
        return;
    }
    bool fullscreen = session[0] == '1';
    bool rest = session.substr(0, bar).find('R') != std::string::npos;
    std::string path = session.substr(bar + 1);
    int mode = config->getOption(OPT_RESTORE_SESSION)->getInteger();
    if (mode == 0 || (mode == 1 && !rest)) {
        return;
    }
    // the list kept at the last location: the file listed for a while (its neighbors played next)
    int listModule = currentModuleIndex;
    std::string listPath = filer->getPath();
    std::string listSelection = filer->getSelection().path;
    bool away = filer->getSelection().path != path;
    if (away) {
        setCurrentModuleIndex(moduleOf(path));
        std::string resumeDir = pplay::Io::get()->getDeviceType(path) == pplay::Io::DeviceType::P2Play
                                    ? pplay::P2Play::libraryDirectoryForFile(path)
                                    : std::string();
        if (resumeDir.empty()) resumeDir = Paths::extractDirPath(path);
        if (filer->getDir(resumeDir, showWaitOverlay)) {
            filer->selectByPath(path);
        }
    }
    MediaFile file = filer->getSelection();
    auto back = [&] {
        if (away) {
            setCurrentModuleIndex(listModule);
            filer->getDir(listPath, showWaitOverlay);
            filer->selectByPath(listSelection);
            filer->clearHistory();
        }
    };
    // gone meanwhile (a removed torrent, an unreachable share): the list only
    if (file.path != path || !pplay::Utility::isMedia(file)) {
        pplay::Utility::log(pplay::Utility::LogLevel::Info, "Main: session not restored: " + path);
        back();
        return;
    }
    pplay::Utility::log(pplay::Utility::LogLevel::Info, "Main: session restored: " + path);
    // its position: the usual choice (local / TorrServer, asked now)
    player->setFullscreen(true);
    player->loadPausedOnce();
    player->load(file);
    back();
    if (!fullscreen) {
        player->setFullscreen(false);
    }
}

void Main::syncLastLocation() {
    if (currentModuleIndex == 0) return;
    MediaFile selected = filer->getSelection();
    std::string selectedPath = selected.path.empty() ? filer->getPath() + "/.." : selected.path;
    // P2Play stores only the native library location. Every other virtual catalog
    // (and temporary local file-picker path) collapses to the configured server root.
    bool p2playNetwork = false;
    std::string p2playRoot;
    if (currentModuleIndex > 0) {
        p2playRoot = Paths::ensureTrailingSlash(
            config->getOption(PPLAYConfig::networkOption(currentModuleIndex))->getString());
        const auto type = pplayIo->getNetworkType(p2playRoot);
        p2playNetwork = type == pplay::Io::NetworkType::P2Play ||
                        type == pplay::Io::NetworkType::P2PlayEmbedded;
    }
    const std::string currentPath = filer->getPath();
    const bool keepLibraryLocation = p2playNetwork &&
        (pplay::P2Play::isLibraryListingPath(currentPath) ||
         pplay::P2Play::isLibraryDirectoryPath(currentPath));
    std::string path = Paths::normalizePath(
        p2playNetwork ? (keepLibraryLocation ? currentPath : p2playRoot) : selectedPath);

    if (currentModuleIndex > 0) {
        pplay::Utility::log(
                pplay::Utility::LogLevel::Debug,
                "Main::syncLastLocation module="
                        + std::string(currentModuleIndex > 0 ? networkModuleName(currentModuleIndex) : "LOCAL")
                        + " index=" + std::to_string(currentModuleIndex) + " path=" + path);

        config->getOption(OPT_LAST_MODULE)->setString(networkModuleName(currentModuleIndex));
        const char *lastOption = PPLAYConfig::networkLastOption(currentModuleIndex);
        if (Paths::getLeafName(path).empty()) {
            config->getOption(lastOption)->setString(Paths::ensureTrailingSlash(path));
        } else {
            config->getOption(lastOption)->setString(path);
        }
    } else if (currentModuleIndex == MODULE_SAVED) {
        config->getOption(OPT_LAST_MODULE)->setString("SAVED");
        config->getOption(OPT_LAST_SAVED_PATH)->setString(path);
    } else if (currentModuleIndex == MODULE_PLAYLISTS) {
        config->getOption(OPT_LAST_MODULE)->setString("PLAYLISTS");
        // an entry: by its playlist (its own path may be anywhere)
        std::string list = filer->getPath();
        config->getOption(OPT_LAST_PLAYLISTS_PATH)->setString(
                pplay::Playlists::isPlaylist(list) ? list + "/" + std::to_string(filer->getSelectionIndex()) : path);
#ifdef __SWITCH__
    } else if (c2d::Utility::startWith(selectedPath, "ums")) {
        pplay::Utility::log(pplay::Utility::LogLevel::Debug, "Main::syncLastLocation module=USB");

        config->getOption(OPT_LAST_MODULE)->setString("USB");
#endif
    } else {
        pplay::Utility::log(pplay::Utility::LogLevel::Debug, "Main::syncLastLocation module=LOCAL path=" + path);

        config->getOption(OPT_LAST_MODULE)->setString("LOCAL");
        if (Paths::getLeafName(path).empty()) {
            config->getOption(OPT_LAST_LOCAL_PATH)->setString(Paths::ensureTrailingSlash(path));
        } else {
            config->getOption(OPT_LAST_LOCAL_PATH)->setString(path);
        }
    }
    config->save();
}
