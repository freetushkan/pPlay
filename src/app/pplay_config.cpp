//
// Created by cpasjuste on 22/10/18.
//

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <fstream>
#include <map>
#ifdef PPLAY_ENABLE_P2PLAY
#include <random>
#endif
#include <sstream>
#include <json.hpp>
#include "io.h"
#include "pplay_config.h"
#include "net_http.h"
#include "utility.h"

using namespace c2d;

namespace {
    // the networks changed: the paths of the io looked for again (when done)
    struct NetworksChanged {
        ~NetworksChanged() {
            if (pplay::Io::get() != nullptr) {
                pplay::Io::get()->forgetNetworks();
            }
        }
    };

    const char *networkSuffixes[] = {"",         "_LAST",       "_NAME", "_TYPE",      "_USER",
                                     "_PASSWORD", "_TIMEOUT", "_TLS_VERIFY", "_SYNC", "_SMB_BUFFER", "_TOKEN",
                                     "_INSTANCE", "_EXTERNAL_URL", "_OWNER_PASSWORD", "_HTTP_PORT", "_LOOPBACK_ONLY",
                                     "_BUFFER_MB", "_OWNER_TOKEN"};
    const int NETWORK_FIELDS = 18;
    // integers from this one, up to this one
    const int NETWORK_INTS = 6;
    const int NETWORK_INTS_END = 10;

    bool isIntField(int field) {
        return (field >= NETWORK_INTS && field < NETWORK_INTS_END) ||
#ifdef PPLAY_ENABLE_P2PLAY
               (field >= 14 && field < 16) ||
#endif
               field == 16;
    }

#ifdef PPLAY_ENABLE_P2PLAY
    std::string randomOwnerPassword() {
        static const char hex[] = "0123456789abcdef";
        std::random_device random;
        std::uniform_int_distribution<int> nibble(0, 15);
        std::string password;
        password.reserve(32);
        for (int i = 0; i < 32; ++i) password.push_back(hex[nibble(random)]);
        return password;
    }

    std::string randomOwnerToken() {
        static const char hex[] = "0123456789abcdef";
        std::random_device random;
        std::uniform_int_distribution<int> nibble(0, 15);
        std::string token;
        token.reserve(64);
        for (int i = 0; i < 64; ++i) token.push_back(hex[nibble(random)]);
        return token;
    }
#endif

    // the json keys of a network
    const char *networkKeys[] = {"url",      "last",    "name",       "type", "user",
                                 "password", "timeout", "tls_verify", "sync", "smb_buffer", "token",
                                 "instance", "external_url", "owner_password", "http_port", "loopback_only", "buffer_mb",
                                 "owner_token"};

    // names kept for the program life: pointers given out (a deque does not move them)
    const char *networkOptionName(int index, int suffix) {
        static std::deque<std::string> names[NETWORK_FIELDS];
        index = std::max(1, index);
        while ((int) names[suffix].size() < index) {
            names[suffix].push_back("NETWORK" + std::to_string(names[suffix].size() + 1) + networkSuffixes[suffix]);
        }
        return names[suffix][(size_t) index - 1].c_str();
    }

    // the file groups, as in the menu; the others in "state"
    const std::vector<std::pair<const char *, std::vector<const char *>>> &groups() {
        static const std::vector<std::pair<const char *, std::vector<const char *>>> list = {
                {"playback", {OPT_PLAYBACK_MODE, OPT_PLAYBACK_TYPE_FILTER, OPT_NETWORK_RETRIES, OPT_RESTORE_SESSION,
                              OPT_RESTORE_LOCATION, OPT_SEEK_PREVIEW, OPT_SLEEP_TIMER}},
                {"progress", {OPT_PROGRESS_MIN_LENGTH, OPT_WATCHED_TOLERANCE, OPT_PROGRESS_INTERVAL,
                              OPT_PROGRESS_LINE, OPT_FOLDER_MARKS, OPT_TS_PROGRESS}},
                {"audio_and_subtitles", {OPT_AUDIO_LANGUAGE, OPT_SUB_LANGUAGE, OPT_EXTERNAL_TRACKS, OPT_SUB_ASS_PLAIN,
                                         OPT_SUB_POSITION, OPT_SUB_FONT_SIZE, OPT_SUB_COLOR, OPT_SUB_OUTLINE_COLOR,
                                         OPT_AUDIO_CHANNELS, OPT_AUDIO_NORMALIZE, OPT_AUDIO_VISUALIZER}},
                {"video", {OPT_VIDEO_QUALITY, OPT_AUTO_DROPS, OPT_AUTO_DROPS_TIME, OPT_AUTO_QUALITY_DELAY,
                           OPT_AUTO_SWITCH_PAUSE, OPT_HW_DECODING, OPT_AUTO_HW_RETRY, OPT_AUTO_HW_RETRIES, OPT_DITHER}},
                {"interface", {OPT_LANGUAGE, OPT_PS5_UI_4K, OPT_TEXT_ENCODING, OPT_ACCENT_COLOR, OPT_SHOW_HIDDEN,
                               OPT_SHOW_ALL_FILES, OPT_SHOW_LOCAL, OPT_SHOW_SAVED, OPT_SHOW_PLAYLISTS, OPT_MEDIA_PROBE,
                               OPT_OSD_HIDE_TIME, OPT_SWAP_CONTROLS, OPT_UI_SCALE, OPT_OSD_SCALE, OPT_MENU_SCALE,
                               OPT_SHOW_MENU_BUTTON
#ifdef __LINUX__
                               , OPT_LINUX_MOUSE_TOUCH_EMULATION
#endif
#ifdef __ANDROID__
                               , OPT_ANDROID_SHOW_KEY_HINTS, OPT_ANDROID_TOUCH_MODE, OPT_ANDROID_SHOW_BATTERY
#endif
                              }},
                {"networks", {OPT_NETWORK_TIMEOUT, OPT_TLS_VERIFY, OPT_TS_VIEWED_SYNC, OPT_CACHE_MB,
#ifdef __SMB2__
                              OPT_SMB_READ_BUFFER_MB
#endif
                             }},
                {"saved_files", {OPT_SAVE_THREADS, OPT_SAVE_KEEP_DAYS, OPT_SAVE_MAX_GB}},
                {"system", {OPT_HOME_PATH, OPT_STANDBY_TIME, OPT_ANDROID_BACKGROUND, OPT_CPU_BOOST,
                            OPT_PS5_KEEP_IN_REST, OPT_LOG_LEVEL}},
        };
        return list;
    }

    std::string keyOf(const std::string &option) {
        std::string key = option;
        std::transform(key.begin(), key.end(), key.begin(), [](unsigned char c) { return std::tolower(c); });
        return key;
    }

    std::string groupOf(const std::string &option) {
        static std::map<std::string, std::string> of;
        if (of.empty()) {
            for (auto &group: groups()) {
                for (auto *name: group.second) {
                    of[name] = group.first;
                }
            }
        }
        auto it = of.find(option);
        return it != of.end() ? it->second : "state";
    }

    bool isNetworkOption(const std::string &name) {
        return name.rfind("NETWORK", 0) == 0 && name.size() > 7 && std::isdigit((unsigned char) name[7]);
    }

    nlohmann::ordered_json valueOf(config::Option &option) {
        switch (option.getType()) {
            case config::Option::Type::Integer:
                return option.getInteger();
            case config::Option::Type::Float:
                return option.getFloat();
            default:
                return option.getString();
        }
    }

    void setValue(config::Option *option, const nlohmann::json &value) {
        if (option == nullptr) {
            return;
        }
        if (option->getType() == config::Option::Type::Integer) {
            if (value.is_number()) {
                option->setInteger(value.get<int>());
            } else if (value.is_string()) {
                option->setInteger(std::atoi(value.get<std::string>().c_str()));
            }
        } else if (option->getType() == config::Option::Type::Float) {
            if (value.is_number()) {
                option->setFloat(value.get<float>());
            }
        } else if (value.is_string()) {
            option->setString(value.get<std::string>());
        } else if (value.is_number_integer()) {
            option->setString(std::to_string(value.get<int>()));
        }
    }

    bool networkFieldApplies(int field, pplay::Io::NetworkType type, const std::string &url,
                             const std::string &instance) {
        using NetworkType = pplay::Io::NetworkType;
#ifndef PPLAY_ENABLE_P2PLAY
        (void) instance;
#endif
        switch (field) {
            case 4:
            case 5:
                return type != NetworkType::Dlna;
            case 7:
                return Utility::startWith(url, "https://");
            case 8:
                return type == NetworkType::TorrServe || type == NetworkType::TorrServeSilo;
            case 9:
                return type == NetworkType::Smb || Utility::startWith(url, "smb://") ||
                       Utility::startWith(url, "smb2://");
            case 16:
                return type != NetworkType::Smb
#ifdef PPLAY_ENABLE_P2PLAY
                       && type != NetworkType::P2PlayEmbedded &&
                       !(type == NetworkType::P2Play && instance == "Built-in")
#endif
                       && !Utility::startWith(url, "smb://") && !Utility::startWith(url, "smb2://");
            case 10:
                return type == NetworkType::TorrServe || type == NetworkType::TorrServeSilo;
#ifdef PPLAY_ENABLE_P2PLAY
            case 11:
            case 12:
            case 13:
            case 14:
            case 15:
                return type == NetworkType::P2Play || type == NetworkType::P2PlayEmbedded;
            case 17:
                return type == NetworkType::P2Play && instance == "Built-in";
#else
            case 11:
            case 12:
            case 13:
            case 14:
            case 15:
            case 17:
                return false;
#endif
            default:
                return true;
        }
    }
}

const char *PPLAYConfig::networkOption(int index) {
    return networkOptionName(index, 0);
}

const char *PPLAYConfig::networkLastOption(int index) {
    return networkOptionName(index, 1);
}

const char *PPLAYConfig::networkNameOption(int index) {
    return networkOptionName(index, 2);
}

const char *PPLAYConfig::networkTypeOption(int index) {
    return networkOptionName(index, 3);
}

const char *PPLAYConfig::networkUserOption(int index) {
    return networkOptionName(index, 4);
}

const char *PPLAYConfig::networkPasswordOption(int index) {
    return networkOptionName(index, 5);
}

const char *PPLAYConfig::networkTimeoutOption(int index) {
    return networkOptionName(index, 6);
}

const char *PPLAYConfig::networkTlsOption(int index) {
    return networkOptionName(index, 7);
}

const char *PPLAYConfig::networkSyncOption(int index) {
    return networkOptionName(index, 8);
}

const char *PPLAYConfig::networkSmbBufferOption(int index) {
    return networkOptionName(index, 9);
}

const char *PPLAYConfig::networkBufferOption(int index) {
    return networkOptionName(index, 16);
}

const char *PPLAYConfig::networkTokenOption(int index) {
    return networkOptionName(index, 10);
}

#ifdef PPLAY_ENABLE_P2PLAY
const char *PPLAYConfig::networkInstanceOption(int index) {
    return networkOptionName(index, 11);
}

const char *PPLAYConfig::networkExternalUrlOption(int index) {
    return networkOptionName(index, 12);
}

const char *PPLAYConfig::networkOwnerPasswordOption(int index) {
    return networkOptionName(index, 13);
}

const char *PPLAYConfig::networkPortOption(int index) {
    return networkOptionName(index, 14);
}

const char *PPLAYConfig::networkLoopbackOption(int index) {
    return networkOptionName(index, 15);
}

const char *PPLAYConfig::networkOwnerTokenOption(int index) {
    return networkOptionName(index, 17);
}

std::string PPLAYConfig::generateOwnerPassword() {
    return randomOwnerPassword();
}

std::string PPLAYConfig::generateOwnerToken() {
    return randomOwnerToken();
}
#endif

// the user and password of an url (scheme://user[:password]@host...): smb "domain.user" as "domain\user"
static bool credentialsOfUrl(const std::string &url, std::string *user, std::string *password) {
    size_t scheme = url.find("://");
    if (scheme == std::string::npos) {
        return false;
    }
    size_t end = url.find_first_of("/?#", scheme + 3);
    std::string authority = url.substr(scheme + 3, end == std::string::npos ? std::string::npos : end - scheme - 3);
    size_t at = authority.rfind('@');
    if (at == std::string::npos || at == 0) {
        return false;
    }
    std::string info = authority.substr(0, at);
    size_t colon = info.find(':');
    *user = info.substr(0, colon);
    *password = colon == std::string::npos ? "" : info.substr(colon + 1);
    if (Utility::startWith(url, "smb://")) {
        size_t dot = user->find('.');
        if (dot != std::string::npos) {
            (*user)[dot] = '\\';
        }
    } else {
        *user = pplay::Http::unescape(*user);
        *password = pplay::Http::unescape(*password);
    }
    return !user->empty();
}

// the user info part of an url: [start, end) of "user[:password]@", false if none
static bool userInfoOf(const std::string &url, size_t *start, size_t *end) {
    size_t scheme = url.find("://");
    if (scheme == std::string::npos) {
        return false;
    }
    *start = scheme + 3;
    size_t host = url.find_first_of("/?#", *start);
    size_t at = url.rfind('@', host == std::string::npos ? std::string::npos : host);
    if (at == std::string::npos || at < *start) {
        *end = *start;
        return false;
    }
    *end = at + 1;
    return true;
}

// as typed in the older urls: only what would break the url escaped
static std::string escapeUserInfo(const std::string &value) {
    static const char *hex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c: value) {
        if (c <= ' ' || c >= 0x7F || std::strchr("@:/?#%", c) != nullptr) {
            out += '%';
            out += hex[c >> 4];
            out += hex[c & 15];
        } else {
            out += (char) c;
        }
    }
    return out;
}

std::string PPLAYConfig::withoutCredentials(const std::string &url) {
    size_t start, end;
    return userInfoOf(url, &start, &end) ? url.substr(0, start) + url.substr(end) : url;
}

std::string PPLAYConfig::withNetworkCredentials(int index, const std::string &url) {
    std::string plain = withoutCredentials(url);
    std::string user = getOption(networkUserOption(index))->getString();
    std::string password = getOption(networkPasswordOption(index))->getString();
    size_t start = 0, end = 0;
    userInfoOf(plain, &start, &end);
    pplay::Io::NetworkType type = pplay::Io::parseNetworkType(getOption(networkTypeOption(index))->getString());
#ifdef PPLAY_ENABLE_P2PLAY
    const bool builtIn = type == pplay::Io::NetworkType::P2Play &&
                         getOption(networkInstanceOption(index))->getString() == "Built-in";
    if (builtIn) return plain;
#endif
    // DLNA: no login
    if (user.empty() || plain.find("://") == std::string::npos || type == pplay::Io::NetworkType::Dlna) {
        return plain;
    }
    std::string info;
    if (type == pplay::Io::NetworkType::TorrServe || type == pplay::Io::NetworkType::TorrServeSilo) {
        // TorrServer identifies users in virtual paths, but passwords and tokens never appear there.
        info = escapeUserInfo(user);
    } else if (Utility::startWith(plain, "smb://")) {
        // "domain\user" as "domain.user"
        size_t slash = user.find('\\');
        if (slash != std::string::npos) {
            user[slash] = '.';
        }
        info = user + (password.empty() ? "" : ":" + password);
    } else {
        info = escapeUserInfo(user) + (password.empty() ? "" : ":" + escapeUserInfo(password));
    }
    return plain.substr(0, start) + info + "@" + plain.substr(start);
}

int PPLAYConfig::networkOf(const std::string &option, const char *suffix) {
    if (option.rfind("NETWORK", 0) != 0) {
        return 0;
    }
    char *end = nullptr;
    long index = std::strtol(option.c_str() + 7, &end, 10);
    return index > 0 && end != nullptr && std::strcmp(end, suffix) == 0 ? (int) index : 0;
}

void PPLAYConfig::setNetworkUrl(int index, const std::string &url) {
    NetworksChanged changed;
    std::string user, password;
    const auto type = pplay::Io::parseNetworkType(getOption(networkTypeOption(index))->getString());
#ifdef PPLAY_ENABLE_P2PLAY
    const bool builtIn = type == pplay::Io::NetworkType::P2Play &&
                         getOption(networkInstanceOption(index))->getString() == "Built-in";
#else
    const bool builtIn = false;
#endif
    if (!builtIn && credentialsOfUrl(url, &user, &password)) {
        getOption(networkUserOption(index))->setString(user);
        getOption(networkPasswordOption(index))->setString(password);
    }
    const std::string plain = withoutCredentials(url);
    getOption(networkOption(index))->setString(plain);
#ifdef PPLAY_ENABLE_P2PLAY
    if (type == pplay::Io::NetworkType::P2Play && !builtIn) {
        getOption(networkExternalUrlOption(index))->setString(plain);
    }
#endif
    updateNetworkCredentials(index);
}

void PPLAYConfig::updateNetworkCredentials(int index) {
    NetworksChanged changed;
    if (index < 1 || index > networkCount) {
        return;
    }
    config::Option *url = getOption(networkOption(index));
    url->setString(withNetworkCredentials(index, url->getString()));
    // the last location: on that network only
    config::Option *last = getOption(networkLastOption(index));
    std::string plain = withoutCredentials(last->getString());
    if (Utility::startWith(plain, withoutCredentials(url->getString()))) {
        last->setString(withNetworkCredentials(index, plain));
    }
}

// old ts:// and tss:// TorrServe urls
static bool migrateTorrServeUrl(std::string &url) {
    if (Utility::startWith(url, "tss://")) {
        url = "https://" + url.substr(6);
        return true;
    }
    if (Utility::startWith(url, "ts://")) {
        url = "http://" + url.substr(5);
        return true;
    }
    return false;
}

PPLAYConfig::PPLAYConfig(pplay::Io *_io, int version)
    : Config("PPLAY", _io->getDataPath() + "pplay_config.json", version), io(_io) {
    // the options not moved (read by other threads) while networks are added
    getOptions()->reserve(2048);

    std::string homePath = defaultHomePath();
    addOption({OPT_HOME_PATH, homePath});
    addOption({OPT_LAST_LOCAL_PATH, homePath});
    addOption({OPT_LAST_MODULE, "LOCAL"});
    addOption({OPT_NETWORK_TIMEOUT, (int) 15});
    addOption({OPT_TLS_VERIFY, (int) 1});
    addOption({OPT_WATCHED_TOLERANCE, (int) 0});
    addOption({OPT_NETWORK_RETRIES, (int) 3});
#ifdef __SMB2__
    addOption({OPT_SMB_READ_BUFFER_MB, (int) 10});
#endif
    addOption({OPT_PLAYBACK_MODE, (int) 1});
    addOption({OPT_PLAYBACK_TYPE_FILTER, (int) 1});
    addOption({OPT_LOG_LEVEL, (int) 0}); // 0 OFF, 1 ERROR, 2 INFO, 3 DEBUG, 4 TRACE
    addOption({OPT_SWAP_CONTROLS, (int) 0});
    addOption({OPT_UI_SCALE, 1.0f});
    addOption({OPT_OSD_SCALE, 1.0f});
    addOption({OPT_MENU_SCALE, 1.0f});
#ifdef __LINUX__
    addOption({OPT_LINUX_MOUSE_TOUCH_EMULATION, (int) 0}); // Off unless explicitly enabled for debugging
#endif
#ifdef __ANDROID__
    // Keep glyphs on TV/remotes; hide by default only on touch-first devices.
    // Config::load() still overrides this default when the user has an explicit value.
    addOption({OPT_ANDROID_SHOW_KEY_HINTS, (int) -1}); // -1: device-aware Auto, 0: Hidden, 1: Shown
    addOption({OPT_ANDROID_SHOW_KEY_HINTS_SET, (int) 0});
    addOption({OPT_ANDROID_TOUCH_MODE, (int) -1}); // -1: Auto, 0: Off, 1: On
    addOption({OPT_ANDROID_SHOW_BATTERY, (int) -1}); // -1: Auto, 0: Off, 1: On
#endif
    addOption({OPT_SHOW_LOCAL, (int) 1});
    addOption({OPT_SHOW_MENU_BUTTON, (int) 1});
#ifdef __SWITCH__
    addOption({OPT_CPU_BOOST, "Disabled"}); // Disabled, Enabled
#endif
#ifdef PPLAY_HW_DECODING
    addOption({OPT_HW_DECODING, (int) 1});
#endif
    addOption({OPT_ACCENT_COLOR, "#1078C8"});
    addOption({OPT_LANGUAGE, "en"});
    addOption({OPT_AUDIO_LANGUAGE, "Auto"});
    addOption({OPT_SUB_LANGUAGE, "Off"});
    addOption({OPT_SUB_POSITION, (int) 0});
    addOption({OPT_SUB_FONT_SIZE, (int) 55});
    addOption({OPT_SUB_COLOR, "#FFFFFF"});
    addOption({OPT_SUB_OUTLINE_COLOR, "#000000"});
    addOption({OPT_EXTERNAL_TRACKS, (int) 1});
#if defined(__PS4__) || defined(__PS5__)
    addOption({OPT_SUB_ASS_PLAIN, (int) 1});
#else
    addOption({OPT_SUB_ASS_PLAIN, (int) 0});
#endif
    addOption({OPT_AUDIO_NORMALIZE, (int) 0});
    addOption({OPT_AUDIO_CHANNELS, (int) 0});
    addOption({OPT_VOLUME, (int) -1});
    addOption({OPT_CACHE_MB, (int) 150});
    addOption({OPT_VIDEO_QUALITY, (int) 1});
    addOption({OPT_DITHER, (int) 0});
    addOption({OPT_AUTO_DROPS, (int) 10});
    addOption({OPT_AUTO_DROPS_TIME, (int) 10});
    addOption({OPT_AUTO_QUALITY_DELAY, (int) 30});
    addOption({OPT_AUTO_HW_RETRY, (int) 1});
    addOption({OPT_AUTO_HW_RETRIES, (int) 3});
    addOption({OPT_AUTO_SWITCH_PAUSE, (int) 0});
    addOption({OPT_TS_VIEWED_SYNC, (int) 30});
    addOption({OPT_MEDIA_PROBE, (int) 1});
    addOption({OPT_AUDIO_VISUALIZER, (int) 0});
    addOption({OPT_TEXT_ENCODING, (int) 0});
    addOption({OPT_TS_PROGRESS, (int) 2});
    addOption({OPT_PROGRESS_LINE, (int) 1});
    addOption({OPT_OSD_HIDE_TIME, (int) 4});
    addOption({OPT_FOLDER_MARKS, (int) 1});
    addOption({OPT_SHOW_SAVED, (int) 1});
    addOption({OPT_ANDROID_BACKGROUND, (int) 0});
    addOption({OPT_SHOW_PLAYLISTS, (int) 1});
    addOption({OPT_PROGRESS_MIN_LENGTH, (int) 5});
    addOption({OPT_PROGRESS_INTERVAL, (int) 10});
    addOption({OPT_PS5_KEEP_IN_REST, (int) 0});
    addOption({OPT_REST_SESSION, ""});
    addOption({OPT_RESTORE_SESSION, (int) 2});
    addOption({OPT_RESTORE_LOCATION, (int) 1});
    addOption({OPT_SEEK_PREVIEW, (int) 2});
#ifdef __SWITCH__
    addOption({OPT_SAVE_THREADS, (int) 1});
#else
    addOption({OPT_SAVE_THREADS, (int) 2});
#endif
    addOption({OPT_SAVE_KEEP_DAYS, (int) 0});
    addOption({OPT_SAVE_MAX_GB, (int) 0});
    addOption({OPT_LAST_SAVED_PATH, ""});
    addOption({OPT_SHOW_HIDDEN, (int) 0});
    addOption({OPT_SHOW_ALL_FILES, (int) 0});
    // idle minutes before standby, 0: system timers, -1: never
#ifdef __SWITCH__
    addOption({OPT_STANDBY_TIME, (int) 0});
#else
    addOption({OPT_STANDBY_TIME, (int) 60});
#endif
    // minutes, -1: end of file, 0: off
    addOption({OPT_SLEEP_TIMER, (int) 0});
#ifdef __PS5__
    addOption({OPT_PS5_UI_4K, (int) 0});
#endif
    addOption({OPT_LAST_PLAYLIST, ""});
    addOption({OPT_LAST_PLAYLISTS_PATH, ""});

    // Apply device DPI scaling only when no current or legacy settings file exists.
    // Once a configuration has been created, the user's UI_SCALE remains authoritative.
    // Preserve the constructor defaults separately: load() overwrites the live values.
    for (auto &option: *getOptions()) {
        if (option.getType() == config::Option::Type::Float) {
            defaultNumbers[option.getName()] = option.getFloat();
        } else if (option.getType() == config::Option::Type::Integer) {
            defaultNumbers[option.getName()] = (float) option.getInteger();
        }
    }

    // DPI is applied only when the current JSON has no explicit UI_SCALE. The legacy
    // pplay.cfg is intentionally ignored here: it never stored this setting.
    bool hasUiScale = false;
    bool hasOsdScale = false;
    {
        std::ifstream in(getPath(), std::ios::binary);
        if (in.is_open()) {
            std::stringstream jsonText;
            jsonText << in.rdbuf();
            const nlohmann::json root = nlohmann::json::parse(jsonText.str(), nullptr, false);
            if (root.is_object()) {
                auto interface = root.find("interface");
                if (interface != root.end() && interface->is_object()) {
                    hasUiScale = interface->contains("ui_scale");
                    hasOsdScale = interface->contains("osd_scale");
                }
            }
        }
    }
    load();
    firstRun = !hasUiScale;
    if (hasUiScale && !hasOsdScale) {
        // Existing JSON configurations used one shared interface scale.
        getOption(OPT_OSD_SCALE)->setFloat(getOption(OPT_UI_SCALE)->getFloat());
    }
    sanitize();
    // the new options written
    save();
}

void PPLAYConfig::allocateNetworks(int count) {
    while (networkSlots < count) {
        networkSlots++;
        addOption({networkOption(networkSlots), ""});
        addOption({networkLastOption(networkSlots), "/"});
        // "": "Network n"
        addOption({networkNameOption(networkSlots), ""});
        // Visible types: TorrServer and P2Play; old dialects/modes are read and migrated.
        addOption({networkTypeOption(networkSlots), "TorrServer"});
        addOption({networkUserOption(networkSlots), ""});
        addOption({networkPasswordOption(networkSlots), ""});
        addOption({networkTokenOption(networkSlots), ""});
#ifdef PPLAY_ENABLE_P2PLAY
        addOption({networkInstanceOption(networkSlots), "External"});
        addOption({networkExternalUrlOption(networkSlots), ""});
        addOption({networkOwnerPasswordOption(networkSlots), ""});
        addOption({networkOwnerTokenOption(networkSlots), ""});
#endif
        for (int s = NETWORK_INTS; s < NETWORK_INTS_END; s++) {
            addOption({networkOptionName(networkSlots, s), (int) 0});
        }
#ifdef PPLAY_ENABLE_P2PLAY
        addOption({networkPortOption(networkSlots), 8660});
        addOption({networkLoopbackOption(networkSlots), 1});
#endif
        addOption({networkBufferOption(networkSlots), (int) 150});
    }
}

// new networks: the settings of the older versions (one for all), else their defaults
int PPLAYConfig::networkDefault(int field) {
    const char *global = field == 6   ? OPT_NETWORK_TIMEOUT
                         : field == 7 ? OPT_TLS_VERIFY
                         : field == 8 ? OPT_TS_VIEWED_SYNC
                         : field == 9 ? "SMB_READ_BUFFER_MB"
                         : field == 16 ? OPT_CACHE_MB : nullptr;
    config::Option *option = global != nullptr ? getOption(global) : nullptr;
#ifdef PPLAY_ENABLE_P2PLAY
    if (field == 14) return 8660;
    if (field == 15) return 1;
#endif
    if (field == 16) return option != nullptr ? option->getInteger() : 150;
    return option != nullptr ? option->getInteger() : field == 6 ? 15 : field == 7 ? 1 : field == 8 ? 30 : 10;
}

void PPLAYConfig::clearNetwork(int index) {
    NetworksChanged changed;
    getOption(networkOption(index))->setString("");
    getOption(networkLastOption(index))->setString("/");
    getOption(networkNameOption(index))->setString("");
    getOption(networkTypeOption(index))->setString("TorrServer");
    getOption(networkUserOption(index))->setString("");
    getOption(networkPasswordOption(index))->setString("");
    getOption(networkTokenOption(index))->setString("");
#ifdef PPLAY_ENABLE_P2PLAY
    getOption(networkInstanceOption(index))->setString("Built-in");
    getOption(networkExternalUrlOption(index))->setString("");
    getOption(networkOwnerPasswordOption(index))->setString(randomOwnerPassword());
    getOption(networkOwnerTokenOption(index))->setString(randomOwnerToken());
#endif
    for (int s = NETWORK_INTS; s < NETWORK_INTS_END; s++) {
        getOption(networkOptionName(index, s))->setInteger(networkDefault(s));
    }
#ifdef PPLAY_ENABLE_P2PLAY
    for (int s = 14; s < 16; s++) {
        getOption(networkOptionName(index, s))->setInteger(networkDefault(s));
    }
#endif
    getOption(networkBufferOption(index))->setInteger(networkDefault(16));
}

void PPLAYConfig::copyNetwork(int from, int to) {
    NetworksChanged changed;
    for (int s = 0; s < NETWORK_FIELDS; s++) {
        config::Option *source = getOption(networkOptionName(from, s)), *target = getOption(networkOptionName(to, s));
        if (source == nullptr || target == nullptr) continue;
        if (!isIntField(s)) {
            target->setString(source->getString());
        } else {
            target->setInteger(source->getInteger());
        }
    }
}

int PPLAYConfig::addNetwork() {
    NetworksChanged changed;
    allocateNetworks(networkCount + 1);
    networkCount++;
    clearNetwork(networkCount);
    return networkCount;
}

void PPLAYConfig::removeNetwork(int index) {
    NetworksChanged changed;
    if (index < 1 || index > networkCount) {
        return;
    }
    for (int i = index; i < networkCount; i++) {
        copyNetwork(i + 1, i);
    }
    clearNetwork(networkCount);
    networkCount--;
}

bool PPLAYConfig::moveNetwork(int index, int direction) {
    NetworksChanged changed;
    int other = index + direction;
    if (index < 1 || index > networkCount || other < 1 || other > networkCount) {
        return false;
    }
    // (a free slot to swap through)
    allocateNetworks(networkCount + 1);
    copyNetwork(index, networkCount + 1);
    copyNetwork(other, index);
    copyNetwork(networkCount + 1, other);
    clearNetwork(networkCount + 1);
    return true;
}

std::string PPLAYConfig::networkName(int index) {
    std::string name = index >= 1 && index <= networkCount ? getOption(networkNameOption(index))->getString() : "";
    return name.empty() ? "Network " + std::to_string(index) : name;
}

bool PPLAYConfig::load(const std::string &overridePath) {
    NetworksChanged changed;
    std::string path = overridePath.empty() ? getPath() : overridePath;
    std::ifstream in(path, std::ios::binary);
    if (!in.is_open()) {
        return importOld();
    }
    std::stringstream text;
    text << in.rdbuf();
    nlohmann::json root = nlohmann::json::parse(text.str(), nullptr, false);
    if (root.is_discarded() || !root.is_object()) {
        printf("PPLAYConfig::load: %s: not valid json\n", path.c_str());
        return false;
    }
    for (auto &option: *getOptions()) {
        const std::string &name = option.getName();
        if (name == "VERSION" || isNetworkOption(name)) {
            continue;
        }
        auto group = root.find(groupOf(name));
        if (group != root.end() && group->is_object()) {
            auto value = group->find(keyOf(name));
            // New names win; preserve settings written by older dev builds.
            if (value == group->end() && name == OPT_PLAYBACK_MODE) {
                value = group->find("autoplay_mode");
            }
            if (value == group->end() && name == OPT_PLAYBACK_TYPE_FILTER) {
                value = group->find("autoplay_type_filter");
            }
            if (value != group->end()) {
                setValue(&option, *value);
            }
        }
    }

    // SUB_POSITION used to be a binary Top/Bottom switch. The pixel slider stores
    // its value under a new key; preserve the old choice when loading an existing
    // JSON config instead of interpreting Top (1) as one pixel above the bottom.
    const auto subtitleGroup = root.find("audio_and_subtitles");
    if (subtitleGroup != root.end() && subtitleGroup->is_object()) {
        const auto currentPosition = subtitleGroup->find(keyOf(OPT_SUB_POSITION));
        const auto legacyPosition = subtitleGroup->find("sub_position");
        if (currentPosition == subtitleGroup->end() && legacyPosition != subtitleGroup->end()) {
            int oldPosition = 0;
            if (legacyPosition->is_number()) {
                oldPosition = legacyPosition->get<int>();
            } else if (legacyPosition->is_string()) {
                oldPosition = std::atoi(legacyPosition->get<std::string>().c_str());
            }
            getOption(OPT_SUB_POSITION)->setInteger(oldPosition == 0 ? 0 : 2160);
        }
    }

#ifdef __ANDROID__
    // Earlier builds wrote the touch-first default (Hidden) into the normal config,
    // making it look like an explicit user choice on Android TV. Migrate that legacy
    // implicit value to Auto. A previously selected Shown value is preserved; from
    // this build onward all manual choices carry an explicit marker.
    const auto state = root.find("state");
    const bool hasHintModeMarker = state != root.end() && state->is_object()
            && state->contains(keyOf(OPT_ANDROID_SHOW_KEY_HINTS_SET));
    if (!hasHintModeMarker) {
        const auto interface = root.find("interface");
        const bool hasLegacyHintValue = interface != root.end() && interface->is_object()
                && interface->contains(keyOf(OPT_ANDROID_SHOW_KEY_HINTS));
        if (!hasLegacyHintValue || getOption(OPT_ANDROID_SHOW_KEY_HINTS)->getInteger() == 0) {
            getOption(OPT_ANDROID_SHOW_KEY_HINTS)->setInteger(-1);
        } else {
            // The old default was Hidden, so Shown was necessarily an intentional choice.
            getOption(OPT_ANDROID_SHOW_KEY_HINTS_SET)->setInteger(1);
        }
    }
#endif
    networkCount = 0;
    auto networks = root.find("networks");
    if (networks != root.end() && networks->is_object()) {
        auto list = networks->find("list");
        if (list != networks->end() && list->is_array()) {
            for (auto &entry: *list) {
                if (!entry.is_object()) {
                    continue;
                }
                int index = addNetwork();
                for (int s = 0; s < NETWORK_FIELDS; s++) {
                    auto value = entry.find(networkKeys[s]);
                    if (value != entry.end()) {
                        setValue(getOption(networkOptionName(index, s)), *value);
                    }
                }
                // The old global MPV memory value seeds each network once. Newer files
                // persist buffer_mb directly in the network object.
                if (entry.find("buffer_mb") == entry.end()) {
                    getOption(networkBufferOption(index))->setInteger(networkDefault(16));
                }
                // typed in the file: theirs over the options
                setNetworkUrl(index, getOption(networkOption(index))->getString());
            }
        }
    }
    return true;
}

bool PPLAYConfig::save() {
    NetworksChanged changed;
    // in the menu order
    nlohmann::ordered_json root = nlohmann::ordered_json::object();
    root["version"] = getAppVersion();
    for (auto &group: groups()) {
        root[group.first] = nlohmann::ordered_json::object();
        for (auto *name: group.second) {
            config::Option *option = getOption(name);
            // (now per network: read from an older file only)
            bool perNetwork = std::strcmp(name, OPT_NETWORK_TIMEOUT) == 0 || std::strcmp(name, OPT_TLS_VERIFY) == 0
                              || std::strcmp(name, OPT_TS_VIEWED_SYNC) == 0
                              || std::strcmp(name, OPT_CACHE_MB) == 0
                              || std::strcmp(name, "SMB_READ_BUFFER_MB") == 0;
            if (option != nullptr && !perNetwork) {
                root[group.first][keyOf(name)] = valueOf(*option);
            }
        }
    }
    root["state"] = nlohmann::ordered_json::object();
    nlohmann::ordered_json list = nlohmann::ordered_json::array();
    for (int i = 1; i <= networkCount; i++) {
        nlohmann::ordered_json entry = nlohmann::ordered_json::object();
        const auto type = pplay::Io::parseNetworkType(getOption(networkTypeOption(i))->getString());
        const std::string url = getOption(networkOption(i))->getString();
#ifdef PPLAY_ENABLE_P2PLAY
        const std::string instance = getOption(networkInstanceOption(i))->getString();
#else
        const std::string instance;
#endif
        for (int s: {2, 3, 0, 4, 5, 10, 11, 12, 13, 17, 14, 15, 6, 7, 8, 9, 16, 1}) {
            if (!networkFieldApplies(s, type, url, instance)) {
                continue;
            }
            config::Option *option = getOption(networkOptionName(i, s));
            if (isIntField(s)) {
                entry[networkKeys[s]] = option->getInteger();
            } else {
                // Credentials are kept in their own fields; URLs and last paths stay clean.
                entry[networkKeys[s]] = s <= 1 ? withoutCredentials(option->getString()) : option->getString();
            }
        }
        list.push_back(entry);
    }
    root["networks"]["list"] = list;
    for (auto &option: *getOptions()) {
        const std::string &name = option.getName();
        if (name == "VERSION" || isNetworkOption(name) || groupOf(name) != "state") {
            continue;
        }
        root["state"][keyOf(name)] = valueOf(option);
    }

    // written aside, then in place (not left half written)
    std::string path = getPath(), temp = path + ".tmp";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        if (!out.is_open()) {
            return false;
        }
        out << root.dump(2) << "\n";
        if (!out.good()) {
            return false;
        }
    }
    if (std::rename(temp.c_str(), path.c_str()) != 0) {
        std::remove(path.c_str());
        return std::rename(temp.c_str(), path.c_str()) == 0;
    }
    return true;
}

// pplay.cfg (kept as it is for the older versions): the networks set apart, theirs only (with
// an url), their users and passwords out of the urls
bool PPLAYConfig::importOld() {
    NetworksChanged changed;
    const int oldNetworks = 9;
    std::string cfg = io->getDataPath() + "pplay.cfg";
    if (!io->exist(cfg)) {
        return false;
    }
    allocateNetworks(oldNetworks);
    networkCount = oldNetworks;
    addOption({"AUTOPLAY_MODE", getOption(OPT_PLAYBACK_MODE)->getInteger()});
    addOption({"AUTOPLAY_TYPE_FILTER", getOption(OPT_PLAYBACK_TYPE_FILTER)->getInteger()});
    addOption({"SUB_POSITION", 0});
    const bool loaded = Config::load(cfg);
    getOption(OPT_PLAYBACK_MODE)->setInteger(getOption("AUTOPLAY_MODE")->getInteger());
    getOption(OPT_PLAYBACK_TYPE_FILTER)->setInteger(getOption("AUTOPLAY_TYPE_FILTER")->getInteger());
    if (loaded) {
        // The legacy config used 0=Bottom and 1=Top.
        getOption(OPT_SUB_POSITION)->setInteger(
            getOption("SUB_POSITION")->getInteger() == 0 ? 0 : 2160);
    }
    auto *options = getOptions();
    options->erase(std::remove_if(options->begin(), options->end(), [](const config::Option &option) {
        return option.getName() == "AUTOPLAY_MODE" || option.getName() == "AUTOPLAY_TYPE_FILTER" ||
               option.getName() == "SUB_POSITION";
    }), options->end());
    if (!loaded) {
        networkCount = 0;
        for (int i = 1; i <= oldNetworks; i++) {
            clearNetwork(i);
        }
        return false;
    }
    printf("PPLAYConfig::importOld: %s\n", cfg.c_str());
    if (getConfigVersion() < 2) {
#ifndef __LINUX__
        std::string home = defaultHomePath();
        getOption(OPT_HOME_PATH)->setString(home);
        getOption(OPT_LAST_LOCAL_PATH)->setString(home);
#endif
    }
    std::string lastModule = getOption(OPT_LAST_MODULE)->getString();
    int lastNetwork = lastModule.rfind("NETWORK", 0) == 0 ? std::atoi(lastModule.c_str() + 7) : 0;
    int kept = 0;
    bool lastKept = lastNetwork == 0;
    for (int i = 1; i <= oldNetworks; i++) {
        std::string url = getOption(networkOption(i))->getString();
        if (url.empty()) {
            continue;
        }
        kept++;
        if (kept != i) {
            copyNetwork(i, kept);
        }
        if (lastNetwork == i) {
            getOption(OPT_LAST_MODULE)->setString("NETWORK" + std::to_string(kept));
            lastKept = true;
        }
        // the old default names: shown as such
        if (getOption(networkNameOption(kept))->getString() == "Network " + std::to_string(i)) {
            getOption(networkNameOption(kept))->setString("");
        }
        // no "Auto" type any more: the one its url gave
        if (pplay::Io::parseNetworkType(getOption(networkTypeOption(kept))->getString()) == pplay::Io::NetworkType::Auto) {
            std::string type = Utility::startWith(url, "smb://")   ? "Samba"
                               : Utility::startWith(url, "ftp://") ? "FTP"
                               : Utility::startWith(url, "http")   ? "HTTP"
                                                                   : "TorrServer.MatriX";
            getOption(networkTypeOption(kept))->setString(type);
        }
        if (migrateTorrServeUrl(url)) {
            getOption(networkOption(kept))->setString(url);
            getOption(networkTypeOption(kept))->setString("TorrServer.MatriX");
            std::string last = getOption(networkLastOption(kept))->getString();
            if (migrateTorrServeUrl(last)) {
                getOption(networkLastOption(kept))->setString(last);
            }
        }
        std::string user, password;
        if (getOption(networkUserOption(kept))->getString().empty() && credentialsOfUrl(url, &user, &password)) {
            getOption(networkUserOption(kept))->setString(user);
            getOption(networkPasswordOption(kept))->setString(password);
        }
    }
    for (int i = 1; i <= kept; i++) {
        updateNetworkCredentials(i);
        for (int s = NETWORK_INTS; s < NETWORK_INTS_END; s++) {
            getOption(networkOptionName(i, s))->setInteger(networkDefault(s));
        }
    }
    for (int i = kept + 1; i <= oldNetworks; i++) {
        clearNetwork(i);
    }
    networkCount = kept;
    if (!lastKept) {
        getOption(OPT_LAST_MODULE)->setString("LOCAL");
    }
    return true;
}

std::string PPLAYConfig::defaultHomePath() const {
#ifdef __LINUX__
    // the user home, not the settings directory
    const char *home = getenv("HOME");
    if (home && home[0] == '/') {
        return std::string(home) + "/";
    }
    return io->getDataPath();
#else
#if defined(__SWITCH__)
    std::string path = "/media/"; // sdmc
#elif defined(__ANDROID__)
    // the shared storage (all files access asked at the start)
    std::string path = "/storage/emulated/0/";
#else
    std::string path = "/data/media/";
#endif
    if (!io->exist(path)) {
        io->create(path);
    }
    return io->exist(path) ? path : io->getDataPath();
#endif
}

bool PPLAYConfig::reload() {
    NetworksChanged changed;
    bool ok = load();
    sanitize();
    return ok;
}

void PPLAYConfig::sanitize() {
    NetworksChanged changed;
    auto *mode = getOption(OPT_PLAYBACK_MODE);
    mode->setInteger(std::max(0, std::min(4, mode->getInteger())));

    // a missing home is kept (an unplugged drive), only an empty one is reset
    if (getOption(OPT_HOME_PATH)->getString().empty()) {
        getOption(OPT_HOME_PATH)->setString(defaultHomePath());
    }

    if (!io->exist(getOption(OPT_LAST_LOCAL_PATH)->getString())) {
        getOption(OPT_LAST_LOCAL_PATH)->setString(getOption(OPT_HOME_PATH)->getString());
    }
    for (int i = 1; i <= networkCount; i++) {
        if (getOption(networkLastOption(i))->getString().empty()) {
            getOption(networkLastOption(i))->setString("/");
        }
        // Normalize legacy public names while preserving their connection settings.
        const std::string storedType = getOption(networkTypeOption(i))->getString();
        const std::string legacyType = Utility::toLower(storedType);
#ifndef PPLAY_ENABLE_P2PLAY
        if (legacyType == "p2play" || legacyType == "p2play_embedded" ||
            legacyType == "p2play-embedded") {
            // Keep the disabled profile inert rather than treating it as TorrServer.
            continue;
        }
#endif
#ifdef PPLAY_ENABLE_P2PLAY
        const bool legacyEmbedded = legacyType == "p2play_embedded" || legacyType == "p2play-embedded";
#endif
        pplay::Io::NetworkType type = pplay::Io::parseNetworkType(storedType);
        if (type == pplay::Io::NetworkType::Auto) type = pplay::Io::NetworkType::TorrServe;
#ifdef PPLAY_ENABLE_P2PLAY
        const int embeddedPort = getOption(networkPortOption(i))->getInteger() < 1 ||
                                 getOption(networkPortOption(i))->getInteger() > 65535
                                 ? 8660 : getOption(networkPortOption(i))->getInteger();
        getOption(networkPortOption(i))->setInteger(embeddedPort);
        const std::string embeddedUrl = "http://127.0.0.1:" + std::to_string(embeddedPort);
#endif
        if (type == pplay::Io::NetworkType::TorrServeSilo) {
            getOption(networkTypeOption(i))->setString("TorrServer.Silo");
        } else if (type == pplay::Io::NetworkType::TorrServe) {
            getOption(networkTypeOption(i))->setString("TorrServer");
#ifdef PPLAY_ENABLE_P2PLAY
        } else if (type == pplay::Io::NetworkType::P2Play || type == pplay::Io::NetworkType::P2PlayEmbedded) {
            getOption(networkTypeOption(i))->setString("P2Play");
            if (legacyEmbedded) {
                // Older builds stored the built-in owner's password in NETWORKn_PASSWORD.
                if (getOption(networkOwnerPasswordOption(i))->getString().empty()) {
                    getOption(networkOwnerPasswordOption(i))->setString(getOption(networkPasswordOption(i))->getString());
                }
                getOption(networkPasswordOption(i))->setString("");
                getOption(networkUserOption(i))->setString("");
                getOption(networkInstanceOption(i))->setString("Built-in");
                // The old embedded mode always pointed at the local daemon; do not later
                // restore that local URL as though it were an external endpoint.
                if (getOption(networkOption(i))->getString() == "http://127.0.0.1:8090" ||
                    getOption(networkOption(i))->getString() == embeddedUrl) {
                    getOption(networkExternalUrlOption(i))->setString("");
                }
            }
            std::string instance = getOption(networkInstanceOption(i))->getString();
            if (instance != "Built-in") {
                instance = "External";
                getOption(networkInstanceOption(i))->setString(instance);
                const std::string currentUrl = getOption(networkOption(i))->getString();
                if (getOption(networkExternalUrlOption(i))->getString().empty() && !currentUrl.empty()) {
                    getOption(networkExternalUrlOption(i))->setString(withoutCredentials(currentUrl));
                }
                const std::string externalUrl = getOption(networkExternalUrlOption(i))->getString();
                if (!externalUrl.empty() && (currentUrl.empty() || currentUrl == "http://127.0.0.1:8090" || currentUrl == embeddedUrl)) {
                    getOption(networkOption(i))->setString(externalUrl);
                }
            } else {
                // Keep an external endpoint aside; Built-in always uses the embedded listener.
                const std::string currentUrl = withoutCredentials(getOption(networkOption(i))->getString());
                if (!currentUrl.empty() && currentUrl != "http://127.0.0.1:8090" && currentUrl != embeddedUrl &&
                    getOption(networkExternalUrlOption(i))->getString().empty()) {
                    getOption(networkExternalUrlOption(i))->setString(currentUrl);
                }
                getOption(networkOption(i))->setString(embeddedUrl);
                if (getOption(networkOwnerPasswordOption(i))->getString().empty()) {
                    getOption(networkOwnerPasswordOption(i))->setString(randomOwnerPassword());
                }
            }
#endif
        } else {
            getOption(networkTypeOption(i))->setString(pplay::Io::networkTypeName(type));
        }
        auto clampNetwork = [this](const char *name, int min, int max) {
            int value = getOption(name)->getInteger();
            getOption(name)->setInteger(std::max(min, std::min(max, value)));
        };
        clampNetwork(networkTimeoutOption(i), 1, 300);
        clampNetwork(networkTlsOption(i), 0, 1);
        clampNetwork(networkSyncOption(i), 10, 600);
        clampNetwork(networkSmbBufferOption(i), 1, 100);
        clampNetwork(networkBufferOption(i), 10, CACHE_MB_MAX);
#ifdef PPLAY_ENABLE_P2PLAY
        int port = getOption(networkPortOption(i))->getInteger();
        if (port < 1 || port > 65535) getOption(networkPortOption(i))->setInteger(8660);
        clampNetwork(networkLoopbackOption(i), 0, 1);
#endif
    }
    if (getOption(OPT_LAST_MODULE)->getString().empty()) {
        getOption(OPT_LAST_MODULE)->setString("LOCAL");
    }

#ifdef __SMB2__
    if (getOption(OPT_SMB_READ_BUFFER_MB)->getInteger() < 1) {
        getOption(OPT_SMB_READ_BUFFER_MB)->setInteger(1);
    } else if (getOption(OPT_SMB_READ_BUFFER_MB)->getInteger() > 100) {
        getOption(OPT_SMB_READ_BUFFER_MB)->setInteger(100);
    }
#endif

    auto clamp = [this](const char *name, int min, int max) {
        int value = getOption(name)->getInteger();
        if (value < min || value > max) {
            getOption(name)->setInteger(value < min ? min : max);
        }
    };
    clamp(OPT_VIDEO_QUALITY, 0, 3);
    clamp(OPT_AUDIO_CHANNELS, 0, 3);
    clamp(OPT_DITHER, 0, 2);
    clamp(OPT_AUTO_DROPS, 1, 50);
    clamp(OPT_AUTO_DROPS_TIME, 5, 60);
    clamp(OPT_AUTO_QUALITY_DELAY, 0, 120);
    clamp(OPT_AUTO_HW_RETRY, 0, 30);
    clamp(OPT_AUTO_HW_RETRIES, 1, 10);
    clamp(OPT_TS_VIEWED_SYNC, 10, 600);
#ifdef PPLAY_HW_DECODING
    clamp(OPT_HW_DECODING, 0, 2);
#endif
    clamp(OPT_PROGRESS_MIN_LENGTH, 0, 60);
    clamp(OPT_PROGRESS_INTERVAL, 5, 120);
    clamp(OPT_SAVE_THREADS, 1, 4);
    clamp(OPT_STANDBY_TIME, -1, 1440);
    clamp(OPT_OSD_HIDE_TIME, 0, 30);
    clamp(OPT_SLEEP_TIMER, -1, 1440);
    clamp(OPT_SUB_POSITION, 0, 2160);
    clamp(OPT_SUB_FONT_SIZE, 20, 120);
    clamp(OPT_SAVE_KEEP_DAYS, 0, 3650);
    clamp(OPT_SAVE_MAX_GB, 0, 100000);

    if (!pplay::Utility::isValidHexColor(getOption(OPT_ACCENT_COLOR)->getString())) {
        getOption(OPT_ACCENT_COLOR)->setString("#1078C8");
    }
    if (!pplay::Utility::isValidHexColor(getOption(OPT_SUB_COLOR)->getString())) getOption(OPT_SUB_COLOR)->setString("#FFFFFF");
    if (!pplay::Utility::isValidHexColor(getOption(OPT_SUB_OUTLINE_COLOR)->getString())) getOption(OPT_SUB_OUTLINE_COLOR)->setString("#000000");
    pplay::Utility::setAccentColor(getOption(OPT_ACCENT_COLOR)->getString());

    if (getOption(OPT_LANGUAGE)->getString().empty()) {
        getOption(OPT_LANGUAGE)->setString("en");
    }
}
