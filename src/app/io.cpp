//
// Created by cpasjuste on 31/03/19.
//

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <chrono>
#include <vector>

#include "io.h"
#include "offline.h"
#include "utility.h"
#include "pplay_config.h"
#include "net_http.h"
#include "torrserve.h"
#ifdef PPLAY_ENABLE_P2PLAY
#include "p2play.h"
#include "p2play_embedded.h"
#endif
#include "saved.h"
#include "dlna.h"
#include "ftp.h"
#ifdef __SWITCH__
#include "usbfs.h"
#endif

using namespace pplay;

#ifdef __LINUX__
#include <climits>
#include <sys/stat.h>
#include <unistd.h>

std::string Io::getDataPath() {
    static std::string path;
    if (path.empty()) {
        const char *xdg = getenv("XDG_CONFIG_HOME");
        const char *home = getenv("HOME");
        std::string base = xdg && xdg[0] == '/' ? xdg : std::string(home && home[0] ? home : ".") + "/.config";
        path = base + "/pplay/";
        // the parents too
        for (size_t i = 1; i < path.size(); i++) {
            if (path[i] == '/') {
                mkdir(path.substr(0, i).c_str(), 0755);
            }
        }
    }
    return path;
}

std::string Io::getRomFsPath() {
    static std::string path;
    if (path.empty()) {
        std::string dir = "./";
        char exe[PATH_MAX];
        ssize_t len = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
        if (len > 0) {
            exe[len] = '\0';
            std::string exePath = exe;
            dir = exePath.substr(0, exePath.find_last_of('/') + 1);
        }
        path = dir + "data_romfs/";
    }
    return path;
}
#endif

static Io *g_io = nullptr;

Io::Io() : c2d::C2DIo() {
    g_io = this;
    Http::init();
    Ftp::init();
}

Io *Io::get() {
    return g_io;
}

#ifdef PPLAY_ENABLE_P2PLAY
bool Io::updateEmbedded() {
    const bool wasReady = P2PlayEmbedded::isReady();
    P2PlayEmbedded::update();
    return wasReady != P2PlayEmbedded::isReady();
}

bool Io::embeddedReady() const {
    return P2PlayEmbedded::isReady();
}

bool Io::waitUntilEmbeddedReady(int timeoutSeconds) {
    return P2PlayEmbedded::waitUntilReady(timeoutSeconds);
}
#endif

const std::vector<std::string> &Io::networkTypeNames() {
#ifdef PPLAY_ENABLE_P2PLAY
    static const std::vector<std::string> names = {"TorrServer", "Samba", "FTP", "HTTP", "WebDAV", "DLNA", "P2Play"};
#else
    static const std::vector<std::string> names = {"TorrServer", "Samba", "FTP", "HTTP", "WebDAV", "DLNA"};
#endif
    return names;
}

std::string Io::networkTypeName(NetworkType type) {
    switch (type) {
        case NetworkType::TorrServe:
            return "TorrServer";
        case NetworkType::TorrServeSilo:
            return "TorrServer.Silo";
#ifdef PPLAY_ENABLE_P2PLAY
        case NetworkType::P2Play:
        case NetworkType::P2PlayEmbedded:
            return "P2Play";
#endif
        case NetworkType::Smb:
            return "Samba";
        case NetworkType::Ftp:
            return "FTP";
        case NetworkType::Http:
            return "HTTP";
        case NetworkType::WebDav:
            return "WebDAV";
        case NetworkType::Dlna:
            return "DLNA";
        default:
            return "";
    }
}

Io::NetworkType Io::parseNetworkType(const std::string &name) {
    const std::string n = c2d::Utility::toLower(name);
    if (n == "torrserver.silo" || n == "ts_silo" || n == "silo") {
        return NetworkType::TorrServeSilo;
    }
    if (n == "torrserver.matrix" || n == "torrserver" || n == "torrserve" || n == "ts_matrix") {
        return NetworkType::TorrServe;
    }
#ifdef PPLAY_ENABLE_P2PLAY
    if (n == "p2play" || n == "p2play_embedded" || n == "p2play-embedded") {
        return NetworkType::P2Play;
    }
#endif
    if (n == "samba" || n == "smb") {
        return NetworkType::Smb;
    }
    if (n == "ftp") {
        return NetworkType::Ftp;
    }
    if (n == "http" || n == "https") {
        return NetworkType::Http;
    }
    if (n == "webdav" || n == "dav") {
        return NetworkType::WebDav;
    }
    if (n == "dlna" || n == "upnp") {
        return NetworkType::Dlna;
    }
    return NetworkType::Auto;
}

void Io::setCurrentNetwork(int index) {
#ifdef PPLAY_ENABLE_P2PLAY
    if (index > 0 && config != nullptr && index <= config->getNetworkCount() &&
        parseNetworkType(config->getOption(PPLAYConfig::networkTypeOption(index))->getString()) == NetworkType::P2Play) {
        lastP2PlayNetwork = index;
    }
#endif
    if (currentNetwork != index) {
        currentNetwork = index;
        forgetNetworks();
    }
}

#ifdef PPLAY_ENABLE_P2PLAY
int Io::lastP2PlayNetworkIndex() {
    if (config == nullptr) return 0;
    auto valid = [&](int index) {
        return index > 0 && index <= config->getNetworkCount() &&
               !config->getOption(PPLAYConfig::networkOption(index))->getString().empty() &&
               parseNetworkType(config->getOption(PPLAYConfig::networkTypeOption(index))->getString()) == NetworkType::P2Play;
    };
    const int last = lastP2PlayNetwork.load();
    if (valid(last)) return last;
    for (int i = config->getNetworkCount(); i >= 1; --i) {
        if (valid(i)) { lastP2PlayNetwork = i; return i; }
    }
    lastP2PlayNetwork = 0;
    return 0;
}
#endif

std::vector<c2d::Io::File> Io::getDirList(const pplay::Io::DeviceType &type, const std::vector<std::string> &extensions,
                                          const std::string &path, int timeout, bool sort, bool showHidden) {

    pplay::Utility::log(pplay::Utility::LogLevel::Info, "Io::getDirList path=" + path);
    lastError.clear();

    std::vector<c2d::Io::File> files = list(type, path, timeout, &lastError, sort, showHidden);
    if (sort && type != DeviceType::Local) {
        std::sort(files.begin(), files.end(), compare);
    }

    // remove items by extensions, if provided
    if (!extensions.empty()) {
        files.erase(std::remove_if(files.begin(), files.end(),
                                   [extensions](const Io::File &file) {
                                       std::string action;
#ifdef PPLAY_ENABLE_P2PLAY
                                       if (P2Play::libraryAction(file.path, &action)) return false;
#endif
                                       for (auto &ext: extensions) {
                                           if (c2d::Utility::endsWith(file.name, ext, false)) {
                                               return false;
                                           }
                                       }
                                       return file.type == c2d::Io::Type::File;
                                   }),
                    files.end());
    }

    return files;
}

std::vector<c2d::Io::File> Io::list(const DeviceType &type, const std::string &path, int timeout, std::string *error,
                                    bool sort, bool showHidden) {
    std::vector<c2d::Io::File> files;
    if (type == DeviceType::Local) {
#ifdef __SWITCH__
        if (path == "ums_list") {
            for (const auto &mountName: usbGetMountNames()) {
                files.emplace_back(c2d::Utility::removeLastSlash(mountName), mountName, Io::Type::Directory, 0);
            }
            pplay::Utility::log(pplay::Utility::LogLevel::Info, "Io::UsbList entries=" + std::to_string(files.size()));
            return files;
        }
#endif
        files = c2d::C2DIo::getDirList(path, sort, showHidden);
        pplay::Utility::log(pplay::Utility::LogLevel::Info,
                            "Io::Local path=" + path + " entries=" + std::to_string(files.size()));
        return files;
    }
    std::string failed;
    if (type == DeviceType::Http || type == DeviceType::WebDav) {
        files = type == DeviceType::Http ? Http::listIndex(path, timeout, &failed)
                                         : Http::listWebDav(path, timeout, &failed);
    } else if (type == DeviceType::TorrServe) {
        files = pplay::TorrServe::getDirList(path, timeout, &failed);
        pplay::Utility::log(pplay::Utility::LogLevel::Info,
                            "Io::" + networkTypeName(getNetworkType(path)) + " path=" + path
                                    + " entries=" + std::to_string(files.size()));
#ifdef PPLAY_ENABLE_P2PLAY
    } else if (type == DeviceType::P2Play) {
        if (isEmbeddedNetwork(path) && !waitUntilEmbeddedReady(timeout)) {
            failed = "Embedded P2Play did not become ready; check the owner password and server settings";
        } else {
            files = pplay::P2Play::getDirList(path, timeout, &failed);
        }
        pplay::Utility::log(pplay::Utility::LogLevel::Info,
                            "Io::P2Play path=" + path + " entries=" + std::to_string(files.size()));
#endif
    } else if (type == DeviceType::Ftp) {
        files = Ftp::list(path, timeout, &failed);
    } else if (type == DeviceType::Dlna) {
        files = Dlna::list(path, timeout, &failed);
    }
#ifdef __SMB2__
    else if (type == DeviceType::Smb) {
        files = Smb::list(path, timeout, &failed);
    }
#endif
    // Refused credentials / unavailable embedded server: do not display a stale offline cache.
    bool refused = failed.find(" 401") != std::string::npos || failed.find(" 403") != std::string::npos;
#ifdef PPLAY_ENABLE_P2PLAY
    refused = refused || (isEmbeddedNetwork(path) && !P2PlayEmbedded::isReady());
#endif
#ifdef __SMB2__
    refused = refused || Smb::isRefusal(failed);
#endif
    // the network listing kept; failed: the kept one shown (offline)
    if (failed.empty()) {
        Offline::store(path, files);
    } else if ((refused || !Offline::load(path, &files)) && error != nullptr) {
        *error = failed;
    }
    return files;
}

static Io::DeviceType deviceTypeFromScheme(const std::string &path) {
    if (c2d::Utility::startWith(path, "http://") || c2d::Utility::startWith(path, "https://")) {
        return Io::DeviceType::Http;
    } else if (c2d::Utility::startWith(path, "ftp://")) {
        return Io::DeviceType::Ftp;
    } else if (c2d::Utility::startWith(path, "smb://")) {
        return Io::DeviceType::Smb;
    } else if (c2d::Utility::startWith(path, "tss://") || c2d::Utility::startWith(path, "ts://")) {
        // legacy TorrServe pseudo schemes
        return Io::DeviceType::TorrServe;
    }
    return Io::DeviceType::Local;
}

// url without user info, lower case host, no trailing slash
static std::string comparableUrl(const std::string &url) {
    std::string u = url;
    size_t scheme = u.find("://");
    if (scheme == std::string::npos) {
        return u;
    }
    size_t slash = u.find('/', scheme + 3);
    size_t at = u.find('@', scheme + 3);
    if (at != std::string::npos && (slash == std::string::npos || at < slash)) {
        u.erase(scheme + 3, at - (scheme + 3) + 1);
        slash = u.find('/', scheme + 3);
    }
    size_t hostEnd = slash == std::string::npos ? u.size() : slash;
    std::transform(u.begin(), u.begin() + (long) hostEnd, u.begin(), [](unsigned char c) { return std::tolower(c); });
    std::replace(u.begin(), u.end(), '\\', '/');
    while (u.size() > scheme + 3 && c2d::Utility::endsWith(u, "/")) {
        u.pop_back();
    }
    return u;
}

// the user of an url ("" if none)
static std::string userOf(const std::string &url) {
    size_t scheme = url.find("://");
    if (scheme == std::string::npos) {
        return "";
    }
    size_t end = url.find_first_of("/?#", scheme + 3);
    size_t at = url.rfind('@', end == std::string::npos ? std::string::npos : end);
    if (at == std::string::npos || at < scheme + 3) {
        return "";
    }
    std::string info = url.substr(scheme + 3, at - scheme - 3);
    return info.substr(0, info.find(':'));
}

void Io::forgetNetworks() {
    {
        std::lock_guard<std::mutex> lock(networkCacheMutex);
        networkCache[0].clear();
        networkCache[1].clear();
    }
#ifdef PPLAY_ENABLE_P2PLAY
    P2Play::forgetFailures();
#endif
    const int index = currentNetwork.load();
    const bool torrServeActive = config != nullptr && index > 0 && index <= config->getNetworkCount() &&
        (parseNetworkType(config->getOption(PPLAYConfig::networkTypeOption(index))->getString()) == NetworkType::TorrServe ||
         parseNetworkType(config->getOption(PPLAYConfig::networkTypeOption(index))->getString()) == NetworkType::TorrServeSilo);
    TorrServe::setNetworkActive(torrServeActive);
#ifdef PPLAY_ENABLE_P2PLAY
    if (config != nullptr && index > 0 && index <= config->getNetworkCount() &&
        parseNetworkType(config->getOption(PPLAYConfig::networkTypeOption(index))->getString()) == NetworkType::P2Play &&
        config->getOption(PPLAYConfig::networkInstanceOption(index))->getString() == "Built-in") {
        auto *ownerTokenOption = config->getOption(PPLAYConfig::networkOwnerTokenOption(index));
        std::string ownerToken = ownerTokenOption->getString();
        if (ownerToken.empty()) {
            ownerToken = PPLAYConfig::generateOwnerToken();
            ownerTokenOption->setString(ownerToken);
            // Persist identity before the first core start so an interrupted first run
            // cannot silently create a different library directory on the next launch.
            config->save();
        }
        const std::string dataDir = getDataPath() + "p2play_embedded/" +
                                    Utility::sha256hash(ownerToken) + "/";
        create(dataDir);
        const std::string password = config->getOption(PPLAYConfig::networkOwnerPasswordOption(index))->getString();
        const int httpPort = config->getOption(PPLAYConfig::networkPortOption(index))->getInteger();
        const bool loopbackOnly = config->getOption(PPLAYConfig::networkLoopbackOption(index))->getInteger() != 0;
        P2PlayEmbedded::activate(dataDir, password, ownerToken, httpPort, loopbackOnly);
    } else {
        P2PlayEmbedded::deactivate();
    }
#endif
}

int Io::findNetwork(const std::string &path, bool typedOnly) {
    if (path.find("://") == std::string::npos) {
        return -1;
    }
    if (config == nullptr) {
        return -1;
    }
    auto &cache = networkCache[typedOnly ? 0 : 1];
    {
        std::lock_guard<std::mutex> lock(networkCacheMutex);
        auto known = cache.find(path);
        if (known != cache.end()) {
            return known->second;
        }
    }
    int index = searchNetwork(path, typedOnly);
    std::lock_guard<std::mutex> lock(networkCacheMutex);
    if (cache.size() > 4096) {
        cache.clear();
    }
    cache[path] = index;
    return index;
}

int Io::searchNetwork(const std::string &path, bool typedOnly) {
    const std::string target = comparableUrl(path);
    // the same address in several networks: the one of the path user
    const std::string user = userOf(path);
    int best = -1;
    size_t bestLen = 0;
    bool bestUser = false;
    for (int i = 1; i <= config->getNetworkCount(); i++) {
        const std::string network = config->getOption(PPLAYConfig::networkOption(i))->getString();
        if (network.empty()) {
            continue;
        }
        if (typedOnly
            && parseNetworkType(config->getOption(PPLAYConfig::networkTypeOption(i))->getString())
                       == NetworkType::Auto) {
            continue;
        }
        const std::string root = comparableUrl(network);
        if (target == root
            || (c2d::Utility::startWith(target, root) && (target[root.size()] == '/' || target[root.size()] == '?'))) {
            // longest match wins, then the same user, then the filer one
            bool sameUser = userOf(network) == user;
            if (root.size() > bestLen || (root.size() == bestLen && sameUser && !bestUser)
                || (root.size() == bestLen && sameUser == bestUser && i == currentNetwork)) {
                best = i;
                bestLen = root.size();
                bestUser = sameUser;
            }
        }
    }
    return best;
}

std::string Io::getNetworkRoot(const std::string &path) {
    int index = findNetwork(path, false);
    if (index < 1) {
        return {};
    }
    std::string root = config->getOption(PPLAYConfig::networkOption(index))->getString();
    std::replace(root.begin(), root.end(), '\\', '/');
    if (!c2d::Utility::endsWith(root, "/")) {
        root += "/";
    }
    return root;
}

Io::NetworkType Io::getNetworkType(const std::string &path) {
    int index = findNetwork(path, true);
    return index > 0 ? parseNetworkType(config->getOption(PPLAYConfig::networkTypeOption(index))->getString())
                     : NetworkType::Auto;
}

std::string Io::siloToken(const std::string &url) {
    int index = findNetwork(url, true);
    return index > 0 ? config->getOption(PPLAYConfig::networkTokenOption(index))->getString() : std::string();
}

#ifdef PPLAY_ENABLE_P2PLAY
std::string Io::ownerToken(const std::string &url) {
    int index = findNetwork(url, false);
    if (index < 1 || !isEmbeddedNetwork(url)) return {};
    return config->getOption(PPLAYConfig::networkOwnerTokenOption(index))->getString();
}
#endif

bool Io::loginOf(const std::string &url, std::string *user, std::string *password) {
    int index = findNetwork(url, false);
    if (index < 1) {
        return false;
    }
#ifdef PPLAY_ENABLE_P2PLAY
    if (isEmbeddedNetwork(url)) {
        *user = "owner";
        *password = config->getOption(PPLAYConfig::networkOwnerPasswordOption(index))->getString();
    } else
#endif
    {
        *user = config->getOption(PPLAYConfig::networkUserOption(index))->getString();
        *password = config->getOption(PPLAYConfig::networkPasswordOption(index))->getString();
    }
    return true;
}

bool Io::credentialsOf(const std::string &url, std::string *user, std::string *password) {
    int index = findNetwork(url, false);
    if (index < 1) {
        return false;
    }
    // Dialect is discovered from TorrServer's public endpoints. Silo uses a Bearer token;
    // MatriX uses Basic credentials.
    NetworkType type = parseNetworkType(config->getOption(PPLAYConfig::networkTypeOption(index))->getString());
    if (type == NetworkType::Dlna || type == NetworkType::TorrServeSilo ||
        (type == NetworkType::TorrServe && TorrServe::isSiloServer(url))) {
        return false;
    }
    return loginOf(url, user, password) && !user->empty();
}

int Io::networkTimeout(const std::string &path) {
    int index = findNetwork(path, false);
    return index > 0 ? config->getOption(PPLAYConfig::networkTimeoutOption(index))->getInteger() : 15;
}

bool Io::tlsVerify(const std::string &url, const std::string &context) {
    int index = findNetwork(url, false);
    if (index < 1 && !context.empty()) {
        index = findNetwork(context, false);
    }
    return index < 1 || config->getOption(PPLAYConfig::networkTlsOption(index))->getInteger() != 0;
}

#ifdef PPLAY_ENABLE_P2PLAY
bool Io::isEmbeddedNetwork(const std::string &path) {
    const int index = findNetwork(path, false);
    return index > 0 &&
           parseNetworkType(config->getOption(PPLAYConfig::networkTypeOption(index))->getString()) == NetworkType::P2Play &&
           config->getOption(PPLAYConfig::networkInstanceOption(index))->getString() == "Built-in";
}
#endif

int Io::networkSync(const std::string &root) {
    int index = findNetwork(root, false);
    return index > 0 ? config->getOption(PPLAYConfig::networkSyncOption(index))->getInteger() : 30;
}

int Io::smbBuffer(const std::string &url) {
    int index = findNetwork(url, false);
    return index > 0 ? config->getOption(PPLAYConfig::networkSmbBufferOption(index))->getInteger() : 10;
}

int Io::mpvBuffer(const std::string &url) {
    const DeviceType device = getDeviceType(url);
    const NetworkType type = getNetworkType(url);
    bool dedicatedBuffer = device == DeviceType::Smb || type == NetworkType::Smb ||
        c2d::Utility::startWith(url, "smb://") || c2d::Utility::startWith(url, "smb2://");
#ifdef PPLAY_ENABLE_P2PLAY
    dedicatedBuffer = dedicatedBuffer || type == NetworkType::P2PlayEmbedded || isEmbeddedNetwork(url);
#endif
    if (dedicatedBuffer) {
        // SMB and the embedded P2Play engine have their own buffers. Keep MPV's
        // demux cache small and intentionally hidden from the per-network setting.
        return 10;
    }
    const int index = findNetwork(url, false);
    if (index > 0 && config != nullptr) {
        return std::max(10, std::min(CACHE_MB_MAX,
            config->getOption(PPLAYConfig::networkBufferOption(index))->getInteger()));
    }
    return 150;
}

std::string Io::withCredentials(const std::string &url) {
    std::string user, password;
    bool http = c2d::Utility::startWith(url, "http://") || c2d::Utility::startWith(url, "https://");
    const NetworkType networkType = getNetworkType(url);
    if (http && (networkType == NetworkType::TorrServeSilo ||
                 (networkType == NetworkType::TorrServe && TorrServe::isSiloServer(url)))) {
        // its user (in its paths) not sent, its token instead
        std::string token = TorrServe::tokenOf(url);
        std::string plain = url;
        size_t scheme = plain.find("://") + 3;
        size_t end = plain.find_first_of("/?#", scheme);
        size_t at = plain.rfind('@', end == std::string::npos ? std::string::npos : end);
        if (at != std::string::npos && at >= scheme) {
            plain.erase(scheme, at + 1 - scheme);
        }
        if (token.empty() || plain.find("token=") != std::string::npos) {
            return plain;
        }
        return plain + (plain.find('?') == std::string::npos ? "?" : "&") + "token=" + Http::escape(token);
    }
    if ((!http && !c2d::Utility::startWith(url, "ftp://")) || !credentialsOf(url, &user, &password)) {
        return url;
    }
    size_t scheme = url.find("://") + 3;
    size_t end = url.find_first_of("/?#", scheme);
    size_t at = url.rfind('@', end == std::string::npos ? std::string::npos : end);
    size_t host = at != std::string::npos && at >= scheme ? at + 1 : scheme;
    return url.substr(0, scheme) + Http::escape(user) + ":" + Http::escape(password) + "@" + url.substr(host);
}

std::string Io::originalPath(const std::string &path) {
#ifdef PPLAY_ENABLE_P2PLAY
    if (getDeviceType(path) == DeviceType::P2Play) return path;
#endif
    return Saved::originalOf(path);
}

std::string Io::localCopy(const std::string &path) {
#ifdef PPLAY_ENABLE_P2PLAY
    if (getDeviceType(originalPath(path)) == DeviceType::P2Play) return {};
#endif
    return Saved::localCopy(path);
}

void Io::touchSavedFile(const std::string &path) {
#ifdef PPLAY_ENABLE_P2PLAY
    if (getDeviceType(originalPath(path)) != DeviceType::P2Play) Saved::touch(path);
#else
    Saved::touch(path);
#endif
}

std::string Io::streamUrl(const std::string &path) {
    const std::string original = originalPath(path);
#ifdef PPLAY_ENABLE_P2PLAY
    if (getDeviceType(original) == DeviceType::P2Play) return P2Play::toStreamUrl(original);
#endif
    return TorrServe::toStreamUrl(path);
}

bool Io::needsDurationProbe(const std::string &path) {
#ifdef PPLAY_ENABLE_P2PLAY
    const std::string original = originalPath(path);
    return getDeviceType(original) == DeviceType::P2Play && P2Play::isLibraryFilePath(original);
#else
    (void) path;
    return false;
#endif
}

bool Io::syncProgressEnabled(const std::string &path) {
    if (config == nullptr || config->getOption(OPT_SERVER_PROGRESS)->getInteger() == 0) return false;
    const std::string original = originalPath(path);
    const DeviceType type = getDeviceType(original);
#ifdef PPLAY_ENABLE_P2PLAY
    return type == DeviceType::TorrServe ||
           (type == DeviceType::P2Play && P2Play::isLibraryFilePath(original));
#else
    return type == DeviceType::TorrServe;
#endif
}

bool Io::getPlaybackProgress(const std::string &path, bool wait, double *position, double *duration,
                             std::string *error) {
    if (position == nullptr || duration == nullptr) {
        if (error != nullptr) *error = "Invalid playback progress output";
        return false;
    }
    *position = 0; *duration = 0;
    if (error != nullptr) error->clear();
    const std::string original = originalPath(path);
    const DeviceType type = getDeviceType(original);
#ifdef PPLAY_ENABLE_P2PLAY
    if (type == DeviceType::P2Play) {
        if (!P2Play::isLibraryFilePath(original)) return false;
        P2Play::PlaybackProgress stored;
        std::string localError;
        std::string *failure = error != nullptr ? error : &localError;
        if (!P2Play::getFileProgress(original, networkTimeout(original), &stored, failure)) return false;
        *position = stored.position; *duration = stored.duration;
        return true;
    }
#endif
    if (type == DeviceType::TorrServe) {
        *position = TorrServe::fileProgress(path, wait);
        return true;
    }
    return false;
}

bool Io::setPlaybackProgress(const std::string &path, double position, double duration, std::string *error) {
    if (error != nullptr) error->clear();
    const std::string original = originalPath(path);
    const DeviceType type = getDeviceType(original);
#ifdef PPLAY_ENABLE_P2PLAY
    if (type == DeviceType::P2Play) {
        if (!P2Play::isLibraryFilePath(original)) return false;
        std::string localError;
        std::string *failure = error != nullptr ? error : &localError;
        return P2Play::setFileProgress(original, position, duration, networkTimeout(original), failure);
    }
#endif
    if (type == DeviceType::TorrServe) {
        TorrServe::setFileProgress(path, position, duration);
        return true;
    }
    return false;
}

void Io::flushPlaybackProgress(const std::string &path) {
    if (getDeviceType(originalPath(path)) == DeviceType::TorrServe) {
        TorrServe::flushProgress();
    }
}

std::string Io::mediaProbeUrl(const std::string &path) {
    const std::string local = localCopy(path);
    return local.empty() ? streamUrl(path) : local;
}

bool Io::prepareMediaProbe(const std::string &path) {
    return localCopy(path).empty() && getDeviceType(originalPath(path)) == DeviceType::TorrServe
           && !TorrServe::isFileViewed(path, true);
}

void Io::finishMediaProbe(const std::string &path, bool restoreTransientState) {
    if (restoreTransientState && getDeviceType(originalPath(path)) == DeviceType::TorrServe) {
        std::this_thread::sleep_for(std::chrono::milliseconds(2000));
        TorrServe::remFileViewed(path);
    }
}

Io::DeviceType Io::getDeviceType(const std::string &path) {
    int index = findNetwork(path, true);
    if (index > 0) {
        switch (parseNetworkType(config->getOption(PPLAYConfig::networkTypeOption(index))->getString())) {
            case NetworkType::TorrServe:
            case NetworkType::TorrServeSilo:
                return DeviceType::TorrServe;
#ifdef PPLAY_ENABLE_P2PLAY
            case NetworkType::P2Play:
            case NetworkType::P2PlayEmbedded:
                return DeviceType::P2Play;
#endif
            case NetworkType::Smb:
                return DeviceType::Smb;
            case NetworkType::Ftp:
                return DeviceType::Ftp;
            case NetworkType::Http:
                return DeviceType::Http;
            case NetworkType::WebDav:
                return DeviceType::WebDav;
            case NetworkType::Dlna:
                return DeviceType::Dlna;
            default:
                break;
        }
    }

    return deviceTypeFromScheme(path);
}

// a new build: all compared by content (sizes and dates can stay the same), else only
// the missing files copied
void Io::syncRomFs() {
    const std::string romfs = getRomFsPath();
    if (romfs == getDataPath() || !exist(romfs)) {
        return;
    }
    std::string stamp;
    bool full = !readText(getDataPath() + ".romfs", stamp) || stamp != APP_VERSION_FULL;
#ifdef __ANDROID__
    std::string extracted, timeFile = romfs.substr(0, romfs.find_last_not_of('/') + 1) + ".time";
    if (readText(timeFile, extracted)) {
        pplay::Utility::log(pplay::Utility::LogLevel::Info, "Io::syncRomFs: assets extracted in " + extracted + " ms");
        remove(timeFile.c_str());
    }
#endif
    c2d::C2DClock clock;
    if (syncRomFsDir("", full) && full) {
        writeText(getDataPath() + ".romfs", APP_VERSION_FULL);
    }
    pplay::Utility::log(pplay::Utility::LogLevel::Info, std::string("Io::syncRomFs: ") + (full ? "full" : "missing files")
                                                                + ", " + std::to_string(clock.getElapsedTime().asMilliseconds()) + " ms");
}

bool Io::syncRomFsDir(const std::string &relativePath, bool full) {
    const std::string romfs = getRomFsPath();
    bool ok = true;
    auto files = c2d::C2DIo::getDirList(romfs + relativePath, false, false);
    for (const auto &file: files) {
        if (file.name == "." || file.name == ".." || file.name == "sce_sys" || file.name == "sce_module") {
            continue;
        }
        std::string relPath = relativePath.empty() ? file.name : relativePath + "/" + file.name;
        std::string target = getDataPath() + relPath;
        if (file.type == c2d::Io::Type::Directory) {
            if (!exist(target)) {
                create(target);
            }
            ok = syncRomFsDir(relPath, full) && ok;
            continue;
        }
        if (file.type != c2d::Io::Type::File || (!full && exist(target))) {
            continue;
        }
        std::string source, current;
        if (!readText(romfs + relPath, source)) {
            ok = false;
            continue;
        }
        if (readText(target, current) && current == source) {
            continue;
        }
        if (!writeText(target, source)) {
            pplay::Utility::log(pplay::Utility::LogLevel::Error, "Io::syncRomFs: can't write " + target);
            ok = false;
        }
    }
    return ok;
}

bool Io::readText(const std::string &path, std::string &out) {
    FILE *f = fopen(path.c_str(), "rb");
    if (!f) {
        return false;
    }
    out.clear();
    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) {
        out.append(buf, n);
    }
    fclose(f);
    return true;
}

bool Io::writeText(const std::string &path, const std::string &text) {
    std::string tmp = path + ".tmp";
    FILE *f = fopen(tmp.c_str(), "wb");
    if (!f) {
        return false;
    }
    bool ok = fwrite(text.data(), 1, text.size(), f) == text.size();
    ok = fclose(f) == 0 && ok;
    if (!ok) {
        remove(tmp.c_str());
        return false;
    }
    // the old file kept until replaced (rename over it fails on some file systems)
    if (rename(tmp.c_str(), path.c_str()) == 0) {
        return true;
    }
    remove(path.c_str());
    return rename(tmp.c_str(), path.c_str()) == 0;
}

Io::~Io() {
#ifdef PPLAY_ENABLE_P2PLAY
    P2PlayEmbedded::shutdown();
#endif
#ifdef __SWITCH__
    Utility::shutdownStage("Io destructor: Http::cleanup");
    Utility::shutdownStage(Http::cleanup()
                                   ? "Io destructor: Http::cleanup complete"
                                   : "Io destructor: Http::cleanup failed");
#endif
    if (g_io == this) {
        g_io = nullptr;
    }
}
