//
// Created by cpasjuste on 07/12/18.
//

#include <utility>
#include <algorithm>
#include <cstdlib>
#include <map>

#include "platform.h"
#include "main.h"
#include "menu_main.h"
#include "menu_file_editor.h"
#include "menu_main_items.h"
#include "io.h"
#include "i18n.h"
#include "saved.h"
#include "playlists.h"
#ifdef __P2PLAY__
#include "p2play.h"
#endif
#include "net_http.h"
#include "format_rate.h"

using namespace c2d;

using Submenu = MenuMainOptionsSubmenu;
using namespace pplay::MenuMainItems;

namespace {
    std::string userRoleName(int rank) {
        if (rank >= 100) return pplay::tr("Owner");
        if (rank >= 50) return pplay::tr("Administrator");
        if (rank >= 10) return pplay::tr("User");
        return pplay::tr("Guest");
    }

    // applyConfig() refreshes network menus after every setting change. Rebuilding
    // an unchanged visible network group from inside its own Left/Right handler
    // invalidates the focused row and makes the selection jump. Only replace the
    // buttons when their actual structure changes; visibility and values are
    // refreshed by MenuMainOptionsSubmenu::refresh().
    bool sameNetworkMenuStructure(const std::vector<MenuItem> &current,
                                  const std::vector<MenuItem> &next) {
        if (current.size() != next.size()) return false;
        for (size_t i = 0; i < current.size(); ++i) {
            const auto &a = current[i];
            const auto &b = next[i];
            if (a.name != b.name || a.position != b.position || a.id != b.id ||
                a.data_str != b.data_str || a.line != b.line ||
                a.activateOnPointerDown != b.activateOnPointerDown ||
                a.badge != b.badge || a.badgeChars != b.badgeChars ||
                (!b.label.empty() && a.label != b.label) ||
                (!b.icon.empty() && a.icon != b.icon) ||
                (!b.selectable && a.selectable) || (!b.enabled && a.enabled)) {
                return false;
            }
        }
        // enabled/selectable, value and slider are intentionally not compared in
        // the reverse direction: refreshValues() changes them according to current
        // network type and settings, without changing the row structure.
        return true;
    }
}

MenuMain::MenuMain(Main *main, const c2d::FloatRect &rect, const std::vector<MenuItem> &items)
    : Menu(main, rect, "pPlay v" APP_VERSION, items, true) {
    using Pos = MenuItem::Position;
    // settings by category (menu key, items)
    std::vector<std::pair<std::string, std::vector<MenuItem>>> categories;
    categories.push_back({"Playback",
                          {
                                  MenuItem("Playback mode", "pl_mode.png", Pos::Top),
                                  MenuItem("Match media type", "file_audio.png", Pos::Top),
                                  MenuItem("Playback retry", "pl_retry.png", Pos::Top),
                                  MenuItem("Seek preview", "btn_seek_forward.png", Pos::Top),
                                  MenuItem("Restore last file", "restore.png", Pos::Top),
                                  MenuItem("Browse position after restore", "restore.png", Pos::Top),
                          }});
    categories.push_back({"Progress",
                          {
                                  MenuItem("Keep progress from", "progress_from.png", Pos::Top),
                                  MenuItem("End margin", "progress_from.png", Pos::Top),
                                  MenuItem("Progress save interval", "time.png", Pos::Top),
                                  MenuItem("Progress line", "progress_line.png", Pos::Top),
                                  MenuItem("Folder marks", "progress_end.png", Pos::Top),
                                  MenuItem("Progress source", "progress_from.png", Pos::Top),
                          }});
    categories.push_back({"Audio and subtitles",
                          {
                                  MenuItem("Audio language", "audio.png", Pos::Top),
                                  MenuItem("Subtitles language", "subtitles.png", Pos::Top),
                                  MenuItem("External tracks", "external.png", Pos::Top),
                                  MenuItem("Styled subtitles", "sub_style.png", Pos::Top),
                                  MenuItem("Subtitle position", "subtitles.png", Pos::Top),
                                  MenuItem("Subtitle size", "interface.png", Pos::Top),
                                  MenuItem("Subtitle color", "color.png", Pos::Top),
                                  MenuItem("Subtitle outline", "sub_style.png", Pos::Top),
                                  MenuItem("Audio channels", "audio_channels.png", Pos::Top),
                                  MenuItem("Volume normalization", "normalize.png", Pos::Top),
                                  MenuItem("Visualization", "visualizer.png", Pos::Top),
                          }});
    categories.push_back({"Video",
                          {
                                  MenuItem("Video quality", "quality.png", Pos::Top),
                                  MenuItem("Drop threshold", "quality.png", Pos::Top),
                                  MenuItem("Drop check period", "time.png", Pos::Top),
                                  MenuItem("Delay after decoder switch", "time.png", Pos::Top),
                                  MenuItem("Pause on switch", "btn_pause.png", Pos::Top),
#ifdef PPLAY_HW_DECODING
                                  MenuItem("Hardware decoding", "gpu.png", Pos::Top),
                                  MenuItem("Hardware retry", "gpu.png", Pos::Top),
                                  MenuItem("Hardware attempts", "gpu.png", Pos::Top),
#endif
                                  MenuItem("Dithering", "dither.png", Pos::Top),
                          }});
    categories.push_back({"Interface",
                          {
                                  MenuItem("Language", "translate.png", Pos::Top),
                                  MenuItem("Main screen size", "interface.png", Pos::Top),
                                  MenuItem("Player OSD size", "interface.png", Pos::Top),
                                  MenuItem("Menu size", "interface.png", Pos::Top),
#ifdef __PS5__
                                  MenuItem("Resolution", "interface.png", Pos::Top),
#endif
                                  MenuItem("Text encoding", "encoding.png", Pos::Top),
                                  MenuItem("Accent color", "color.png", Pos::Top),
                                  MenuItem("Hidden files", "hidden.png", Pos::Top),
                                  MenuItem("Other files", "file_other.png", Pos::Top),
                                  MenuItem("Local section", "home.png", Pos::Top),
                                  MenuItem("Saved section", "saved.png", Pos::Top),
                                  MenuItem("Playlists section", "playlist.png", Pos::Top),
                                  MenuItem("Media information", "media_info.png", Pos::Top),
                                  MenuItem("Player panel", "time.png", Pos::Top),
                                  MenuItem("Main menu button", "options.png", Pos::Top),
#ifdef __LINUX__
                                  MenuItem("Mouse touch emulation", "interface.png", Pos::Top),
#endif
#ifdef __ANDROID__
                                  MenuItem("Button hints", "interface.png", Pos::Top),
                                  MenuItem("Touch mode", "interface.png", Pos::Top),
#endif
#if !defined(__ANDROID__) && !defined(__LINUX__)
                                  MenuItem("Bumpers and triggers", "swap.png", Pos::Top),
#endif
                          }});
    categories.push_back({"Networks", networkCategoryItems()});
    categories.push_back({"Saved files",
                          {
                                  MenuItem("Saving threads", "save_threads.png", Pos::Top),
                                  MenuItem("Retention period", "calendar.png", Pos::Top),
                                  MenuItem("Storage limit", "storage.png", Pos::Top),
                          }});
    std::vector<MenuItem> system = {
            MenuItem("Local home path", "home.png", Pos::Top),
            MenuItem("Edit files", "edit.png", Pos::Top),
            MenuItem("Clear cache", "clear_cache.png", Pos::Top),
            MenuItem("Standby", "awake.png", Pos::Top),
#ifdef __ANDROID__
            MenuItem("Background behavior", "exit.png", Pos::Top),
#endif
    };
#ifdef __SWITCH__
    system.emplace_back("CPU boost", "cpu.png", Pos::Top);
#endif
#if defined(__PS5__) && defined(PPLAY_PS5_KEEP_IN_REST)
    system.emplace_back("Keep in rest mode", "rest.png", Pos::Top);
#endif
    system.emplace_back("Logging", "log.png", Pos::Top);
    system.emplace_back("View log", "log.png", Pos::Top);
    system.emplace_back("Clear log", "clear_cache.png", Pos::Top);
    categories.push_back({"System", system});

    std::vector<MenuItem> it = {
            MenuItem("Playback", "pl_mode.png", Pos::Top), MenuItem("Progress", "time.png", Pos::Top),
            MenuItem("Audio and subtitles", "audio.png", Pos::Top), MenuItem("Video", "video.png", Pos::Top),
            MenuItem("Interface", "interface.png", Pos::Top), MenuItem("Networks", "network.png", Pos::Top),
            MenuItem("Saved files", "saved.png", Pos::Top), MenuItem("System", "system.png", Pos::Top),
            MenuItem("About", "info.png", Pos::Top),
    };
    for (auto &item: it) {
        item.opens = true;
    }
    // the settings: wider, the values on the right
    const Vector2f menuScale = main->getMenuScaling();
    wide = {-420 * menuScale.x, rect.top, 420 * menuScale.x, rect.height};

    menuMainOptions = new MenuMainOptions(main, wide, it);
    // over the shade under the menus (see Main)
    menuMainOptions->setLayer(3);
    menuMainOptions->setVisibility(Visibility::Hidden, false);
    main->add(menuMainOptions);

    // no submenus behind these items: A does nothing, the selection scrolls long texts
    addSubmenu("About", "About", "", makeAboutItems(main));
    menuMainOptionsSubmenus["About"]->setCompact(true);

    for (auto &category: categories) {
        addSubmenu(category.first, category.first, "", category.second);
        for (auto &item: category.second) {
            parents[item.name] = category.first;
        }
    }

    auto addTextSubmenu = [&](const std::string &name, const std::string &title, const std::string &optionName) {
        addSubmenu(name, title, optionName, {MenuItem("", "", MenuItem::Position::Top)}, Submenu::ValueType::String,
                   Submenu::MenuType::TextInput);
    };

    for (int i = 1; i <= main->getConfig()->getNetworkCount(); i++) {
        addNetworkMenus(i);
    }
    std::vector<MenuItem> languageItems;
    for (const auto &language: pplay::I18n::list()) {
        MenuItem item(language.code, "", MenuItem::Position::Top);
        item.label = language.name;
        languageItems.push_back(item);
    }
    addSubmenu("Language", "Language", OPT_LANGUAGE, languageItems, Submenu::ValueType::String);
    addSubmenu("Text encoding", "Old tags and file names", OPT_TEXT_ENCODING,
               makeIntItems({{"Auto", 0},
                             {"Central European (1250)", 1250},
                             {"Cyrillic (1251)", 1251},
                             {"Western (1252)", 1252},
                             {"Greek (1253)", 1253},
                             {"Turkish (1254)", 1254},
                             {"Hebrew (1255)", 1255},
                             {"Arabic (1256)", 1256},
                             {"Baltic (1257)", 1257}}),
               Submenu::ValueType::Integer);
    addTextSubmenu("Local home path", "Local home path", OPT_HOME_PATH);
#if defined(__PS5__) && defined(PPLAY_PS5_KEEP_IN_REST)
    addSubmenu("Keep in rest mode", "Keep the player running in rest mode (unstable)", OPT_PS5_KEEP_IN_REST,
               makeIntItems({{"Off", 0}, {"On (unstable)", 1}}), Submenu::ValueType::Integer);
#endif

#ifdef __SWITCH__
    addSubmenu("CPU boost", "CPU boost", OPT_CPU_BOOST,
               {MenuItem("Disabled", "", MenuItem::Position::Top), MenuItem("Enabled", "", MenuItem::Position::Top)});
#endif

    addSubmenu("Progress source", "Preferred progress source", OPT_SERVER_PROGRESS,
               makeIntItems({{"Off", 0}, {"Local first", 1}, {"Server data first", 2}}), Submenu::ValueType::Integer);
    addSubmenu("Playback retry", "Playback retry", OPT_NETWORK_RETRIES, makeAdjustItems(), Submenu::ValueType::Integer,
               Submenu::MenuType::Adjust, 0.0f, 10.0f, 1.0f);
    addSubmenu("Playback mode", "Playback mode", OPT_PLAYBACK_MODE,
               makeIntItems({{"Pause at end", 0}, {"Sequential", 1}, {"Loop file", 2}, {"Loop queue", 3},
                             {"Shuffle", 4}}),
               Submenu::ValueType::Integer);
    addSubmenu("Match media type", "Only files of the current audio or video type are added to queue",
               OPT_PLAYBACK_TYPE_FILTER, makeIntItems({{"Off", 0}, {"On", 1}}), Submenu::ValueType::Integer);
#if !defined(__ANDROID__) && !defined(__LINUX__)
    addSubmenu("Bumpers and triggers", "Bumpers and triggers", OPT_SWAP_CONTROLS,
               makeIntItems({{"Normal", 0}, {"Swapped", 1}, {"Off", 2}}), Submenu::ValueType::Integer);
#endif
    addSubmenu("Keep progress from", "Keep progress of files from", OPT_PROGRESS_MIN_LENGTH, makeAdjustItems(),
               Submenu::ValueType::Integer, Submenu::MenuType::Adjust, 0.0f, 60.0f, 1.0f, "min");
    addSubmenu("Progress save interval", "Progress save interval", OPT_PROGRESS_INTERVAL, makeAdjustItems(),
               Submenu::ValueType::Integer, Submenu::MenuType::Adjust, 5.0f, 120.0f, 5.0f, "s");
    addSubmenu("End margin", "Watched with this left", OPT_WATCHED_TOLERANCE,
               makeAdjustItems(), Submenu::ValueType::Integer, Submenu::MenuType::Adjust, 0.0f, 600.0f, 5.0f, "s");
    getMenuMainOptionsSubmenu("End margin")->setZeroLabel("Off");
    addSubmenu("Progress line", "Progress line always on screen", OPT_PROGRESS_LINE,
               makeIntItems({{"Off", 0}, {"On", 1}}), Submenu::ValueType::Integer);
    addSubmenu("Player panel", "Player panel hidden after", OPT_OSD_HIDE_TIME, makeAdjustItems(),
               Submenu::ValueType::Integer, Submenu::MenuType::Adjust, 0.0f, 30.0f, 1.0f, "s");
    getMenuMainOptionsSubmenu("Player panel")->setZeroLabel("Never");
    addSubmenu("Folder marks", "Folders watched in the list", OPT_FOLDER_MARKS,
               makeIntItems({{"Off", 0}, {"By marks", 1}, {"By progress", 2}}), Submenu::ValueType::Integer);
    addSubmenu("Audio language", "Audio language", OPT_AUDIO_LANGUAGE, makeTrackLanguageItems("Auto"),
               Submenu::ValueType::String);
    addSubmenu("Subtitles language", "Subtitles language", OPT_SUB_LANGUAGE, makeTrackLanguageItems("Off"),
               Submenu::ValueType::String);
    addSubmenu("External tracks", "External audio and subtitles", OPT_EXTERNAL_TRACKS,
               makeIntItems({{"Off", 0}, {"On", 1}}), Submenu::ValueType::Integer);
    addSubmenu("Styled subtitles", "ASS subtitles: their own look, or the plain one", OPT_SUB_ASS_PLAIN,
               makeIntItems({{"As made", 0}, {"Plain", 1}}), Submenu::ValueType::Integer);
    addSubmenu("Subtitle position", "Subtitle position", OPT_SUB_POSITION, makeAdjustItems(),
               Submenu::ValueType::Integer, Submenu::MenuType::Adjust, 0.0f, 2160.0f, 10.0f, "px");
    getMenuMainOptionsSubmenu("Subtitle position")->setZeroLabel("Bottom");
    addSubmenu("Subtitle size", "Subtitle size", OPT_SUB_FONT_SIZE, makeAdjustItems(), Submenu::ValueType::Integer,
               Submenu::MenuType::Adjust, 20.0f, 120.0f, 2.0f);
    auto subtitleColors = makeAccentColorItems();
    subtitleColors.insert(subtitleColors.begin(),
                          MenuItem("Black", "", Pos::Top, 0, true, "#000000"));
    subtitleColors.insert(subtitleColors.begin(),
                          MenuItem("White", "", Pos::Top, 0, true, "#FFFFFF"));
    addSubmenu("Subtitle color", "Subtitle color", OPT_SUB_COLOR, subtitleColors, Submenu::ValueType::String);
    addSubmenu("Subtitle outline", "Subtitle outline", OPT_SUB_OUTLINE_COLOR, subtitleColors, Submenu::ValueType::String);
    addSubmenu("Subtitle appearance", "Subtitle appearance", "",
               {MenuItem("Subtitle position", "subtitles.png", Pos::Top),
                MenuItem("Subtitle size", "interface.png", Pos::Top),
                MenuItem("Subtitle color", "color.png", Pos::Top),
                MenuItem("Subtitle outline", "sub_style.png", Pos::Top)});
    addSubmenu("Audio channels", "Audio output channels (more ones: if the device takes them)", OPT_AUDIO_CHANNELS,
               makeIntItems({{"Stereo", 0}, {"Auto", 1}, {"5.1", 2}, {"7.1", 3}}), Submenu::ValueType::Integer);
    addSubmenu("Volume normalization", "Volume normalization", OPT_AUDIO_NORMALIZE,
               makeIntItems({{"Off", 0}, {"Normalize", 1}, {"Night mode", 2}}), Submenu::ValueType::Integer);
    addSubmenu("Visualization", "Audio files screen", OPT_AUDIO_VISUALIZER,
               makeIntItems({{"Cover > visualizer", 0}, {"Visualizer", 1}, {"Icon only", 2}}),
               Submenu::ValueType::Integer);
    addSubmenu("Media information", "Media information read by itself", OPT_MEDIA_PROBE,
               makeIntItems({{"Panel opened only", 0}, {"Selected file", 2}, {"Selected, with progress", 1}}),
               Submenu::ValueType::Integer);
    addSubmenu("Video quality", "Video quality", OPT_VIDEO_QUALITY,
               makeIntItems({{"Auto", 3}, {"Best", 0}, {"Balanced", 1}, {"Fast", 2}}), Submenu::ValueType::Integer);
    addSubmenu("Dithering", "Smoother color gradients, a bit more GPU work", OPT_DITHER,
               makeIntItems({{"Off", 0}, {"Ordered", 1}, {"Fruit", 2}}), Submenu::ValueType::Integer);
    addSubmenu("Drop threshold", "Quality lowered when this share of frames is dropped", OPT_AUTO_DROPS,
               makeAdjustItems(), Submenu::ValueType::Integer, Submenu::MenuType::Adjust, 1.0f, 50.0f, 1.0f, "%");
    addSubmenu("Drop check period", "Dropped frames counted over", OPT_AUTO_DROPS_TIME,
               makeAdjustItems(), Submenu::ValueType::Integer, Submenu::MenuType::Adjust, 5.0f, 60.0f, 5.0f, "s");
    addSubmenu("Pause on switch", "A short pause while the decoder or quality switches",
               OPT_AUTO_SWITCH_PAUSE, makeIntItems({{"Off", 0}, {"On", 1}}), Submenu::ValueType::Integer);
    addSubmenu("Delay after decoder switch", "Quality not checked after a decoder switch for",
               OPT_AUTO_QUALITY_DELAY, makeAdjustItems(), Submenu::ValueType::Integer, Submenu::MenuType::Adjust,
               0.0f, 120.0f, 5.0f, "s");
#ifdef PPLAY_HW_DECODING
    addSubmenu("Hardware decoding", "Hardware video decoding", OPT_HW_DECODING,
               makeIntItems({{"Auto", 2}, {"On", 1}, {"Off", 0}}), Submenu::ValueType::Integer);
    addSubmenu("Hardware retry", "Hardware decoding retried after (doubled each time, 0: never)",
               OPT_AUTO_HW_RETRY, makeAdjustItems(), Submenu::ValueType::Integer, Submenu::MenuType::Adjust, 0.0f,
               30.0f, 1.0f, "min");
    addSubmenu("Hardware attempts", "Hardware decoding attempts per file", OPT_AUTO_HW_RETRIES,
               makeAdjustItems(), Submenu::ValueType::Integer, Submenu::MenuType::Adjust, 1.0f, 10.0f, 1.0f);
#endif
#ifdef __PS5__
    addSubmenu("Resolution", "Preferred resolution", OPT_PS5_UI_4K,
               makeIntItems({{"1080p", 0}, {"4K", 1}}), Submenu::ValueType::Integer);
#endif
#ifdef __ANDROID__
    addSubmenu("Background behavior", "Application behavior when minimized", OPT_ANDROID_BACKGROUND,
               makeIntItems({{"Keep in memory", 0}, {"Save state and close", 1}}), Submenu::ValueType::Integer);
#endif
    addSubmenu("Standby", "Standby when idle", OPT_STANDBY_TIME,
               makeMinuteItems({5, 10, 15, 30, 60, 120, 180, 360, 720}, {{"By system", 0}}, {{"Never", -1}}),
               Submenu::ValueType::Integer);
    addSubmenu("Restore last file", "The file playing at the exit opened at the start", OPT_RESTORE_SESSION,
#ifdef __PS5__
               makeIntItems({{"Off", 0}, {"After rest mode", 1}, {"Always", 2}}),
#else
               makeIntItems({{"Off", 0}, {"Always", 2}}),
#endif
               Submenu::ValueType::Integer);
    addSubmenu("Seek preview", "Play at seek position", OPT_SEEK_PREVIEW,
               makeIntItems({{"Always", 2}, {"Local files only", 1}, {"Off", 0}}), Submenu::ValueType::Integer);
    addSubmenu("Browse position after restore", "Browse position after the last file restored", OPT_RESTORE_LOCATION,
               makeIntItems({{"At the current file", 1}, {"At the last location", 0}}), Submenu::ValueType::Integer);
    addSubmenu("Local section", "The Local section in the menu", OPT_SHOW_LOCAL,
               makeIntItems({{"Off", 0}, {"On", 1}}), Submenu::ValueType::Integer);
    addSubmenu("Saved section", "The Saved section in the menu", OPT_SHOW_SAVED,
               makeIntItems({{"If not empty", 1}, {"Not shown", 0}}), Submenu::ValueType::Integer);
    addSubmenu("Playlists section", "The Playlists section in the menu", OPT_SHOW_PLAYLISTS,
               makeIntItems({{"If not empty", 1}, {"Not shown", 0}}), Submenu::ValueType::Integer);
    addSubmenu("Hidden files", "Files and folders starting with a dot", OPT_SHOW_HIDDEN,
               makeIntItems({{"Hidden", 0}, {"Shown", 1}}), Submenu::ValueType::Integer);
    addSubmenu("Other files", "Files that are not media", OPT_SHOW_ALL_FILES,
               makeIntItems({{"Hidden", 0}, {"Shown", 1}}), Submenu::ValueType::Integer);
    addSubmenu("Saving threads", "Files saved at once", OPT_SAVE_THREADS, makeAdjustItems(),
               Submenu::ValueType::Integer, Submenu::MenuType::Adjust, 1.0f, 4.0f, 1.0f);
    addSubmenu("Retention period", "Delete files not opened for this long", OPT_SAVE_KEEP_DAYS, makeAdjustItems(),
               Submenu::ValueType::Integer, Submenu::MenuType::Adjust, 0.0f, 365.0f, 1.0f, "d");
    getMenuMainOptionsSubmenu("Retention period")->setZeroLabel("∞");
    addSubmenu("Storage limit", "Delete oldest files when the storage limit is exceeded", OPT_SAVE_MAX_GB,
               makeAdjustItems(), Submenu::ValueType::Integer, Submenu::MenuType::Adjust, 0.0f, 2000.0f, 1.0f, "GB");
    getMenuMainOptionsSubmenu("Storage limit")->setZeroLabel("∞");
    addSubmenu("Logging", "Log to file", OPT_LOG_LEVEL,
               makeIntItems({{"Off", 0}, {"Error", 1}, {"Info", 2}, {"Debug", 3}, {"Trace", 4}}),
               Submenu::ValueType::Integer);
    addSubmenu("Accent color", "Accent color", OPT_ACCENT_COLOR, makeAccentColorItems(), Submenu::ValueType::String);
    addSubmenu("Main menu button", "Show the main menu shortcut in the path bar", OPT_SHOW_MENU_BUTTON,
               makeIntItems({{"Shown", 1}, {"Hidden", 0}}), Submenu::ValueType::Integer);
    addSubmenu("Main screen size", "Size of the main screen interface", OPT_UI_SCALE,
               makeAdjustItems(), Submenu::ValueType::Float, Submenu::MenuType::Adjust, 0.8f, 2.0f, 0.1f, "x");
    addSubmenu("Player OSD size", "Size of the player controls", OPT_OSD_SCALE,
               makeAdjustItems(), Submenu::ValueType::Float, Submenu::MenuType::Adjust, 0.8f, 2.0f, 0.1f, "x");
    addSubmenu("Menu size", "Size of menus and their elements", OPT_MENU_SCALE,
               makeAdjustItems(), Submenu::ValueType::Float, Submenu::MenuType::Adjust, 0.8f, 1.5f, 0.1f, "x");
#ifdef __LINUX__
    addSubmenu("Mouse touch emulation",
               "Left mouse button follows the touch and swipe input route; right mouse button goes Back",
               OPT_LINUX_MOUSE_TOUCH_EMULATION, makeIntItems({{"Off", 0}, {"On", 1}}), Submenu::ValueType::Integer);
#endif
#ifdef __ANDROID__
    addSubmenu("Button hints", "Show keyboard and controller glyphs in the details panel",
               OPT_ANDROID_SHOW_KEY_HINTS, makeIntItems({{"Automatic", -1}, {"Hidden", 0}, {"Shown", 1}}), Submenu::ValueType::Integer);
    addSubmenu("Touch mode", "Automatic device detection or an explicit touch mode",
               OPT_ANDROID_TOUCH_MODE, makeIntItems({{"Automatic", -1}, {"Off", 0}, {"On", 1}}), Submenu::ValueType::Integer);
#ifdef __ANDROID__
    addSubmenu("Battery indicator", "Automatically show the battery indicator on handheld Android devices",
               OPT_ANDROID_SHOW_BATTERY,
               makeIntItems({{"Automatic", -1}, {"Off", 0}, {"On", 1}}), Submenu::ValueType::Integer);
#endif
#endif


    fileEditor = new MenuFileEditor(main, rect);
    fileEditor->setLayer(3);
    fileEditor->setVisibility(Visibility::Hidden, false);
    main->add(fileEditor);

    networkItems = main->getConfig()->getNetworkCount();
    updateNetworkLabels();
}

void MenuMain::addSubmenu(const std::string &name, const std::string &title, const std::string &optionName,
                          const std::vector<MenuItem> &submenuItems, Submenu::ValueType valueType,
                          Submenu::MenuType menuType, float minValue, float maxValue, float stepValue,
                          const std::string &unit) {
    auto *submenu = new MenuMainOptionsSubmenu(main, wide, title, submenuItems, optionName, valueType, menuType,
                                               minValue, maxValue, stepValue, unit);
    submenu->setLayer(3);
    submenu->setVisibility(Visibility::Hidden, false);
    submenu->setKey(name);
    submenu->refresh();
    main->add(submenu);
    menuMainOptionsSubmenus[name] = submenu;
}

void MenuMain::addNetworkMenus(int i, bool showEngineSettings, bool showUserManagement) {
#ifndef __P2PLAY__
    (void) showEngineSettings;
    (void) showUserManagement;
#endif
    using Pos = MenuItem::Position;
    const bool createSubmenus = i > networkMenus;
    if (createSubmenus) networkMenus = i;

    const std::string name = networkKey(i);
    parents[name] = "Networks";
    std::vector<MenuItem> items;
    for (const char *suffix: {" type", " instance", " name", " url", " user", " password", " owner password", " token",
                              " port", " loopback", " timeout", " tls", " sync", " buffer", " smb", " search", " users", " share", " up", " down", " delete"}) {
#ifndef __SMB2__
        if (std::string(suffix) == " smb") continue;
#endif
#ifndef __P2PLAY__
        if (std::string(suffix) == " instance" || std::string(suffix) == " owner password" ||
            std::string(suffix) == " port" || std::string(suffix) == " loopback" ||
            std::string(suffix) == " users") continue;
#endif
        items.emplace_back(name + suffix, "", Pos::Top);
        parents[name + suffix] = name;
    }

    for (auto &item: items) {
        if (item.name == name + " share") {
            item.line = true;
            item.label = pplay::tr("Share network");
        }
    }
#ifdef __P2PLAY__
    // Server engine settings belong only to P2Play endpoints. Rebuild this list
    // when the network type changes so the entries appear/disappear immediately.
    const auto networkType = pplay::Io::parseNetworkType(
            main->getConfig()->getOption(PPLAYConfig::networkTypeOption(i))->getString());
    const bool p2play = networkType == pplay::Io::NetworkType::P2Play ||
                        networkType == pplay::Io::NetworkType::P2PlayEmbedded;
    items.erase(std::remove_if(items.begin(), items.end(), [&](const MenuItem &item) {
        return item.name == name + " users" && (!p2play || !showUserManagement);
    }), items.end());
    for (auto &item: items) {
        if (item.name == name + " users" || item.name == name + " share") item.line = true;
        if (item.name == name + " share") item.label = pplay::tr("Share network");
    }
    if (p2play && showEngineSettings) {
        for (const char *section : {"server cache", "server storage", "server bittorrent", "server covers", "server MediaMesh"}) {
            MenuItem entry(name + " " + section, "", Pos::Top);
            entry.opens = true;
            entry.label = pplay::tr(std::string(section) == "server MediaMesh" ? "MediaMesh discovery" :
                                    std::string(section) == "server cache" ? "Server cache" :
                                    std::string(section) == "server storage" ? "Server storage" :
                                    std::string(section) == "server covers" ? "Cover extraction" : "BitTorrent");
            entry.line = std::string(section) == "server cache";
            items.push_back(entry);
            parents[entry.name] = name;
        }
    }
#endif

    if (createSubmenus) {
        addSubmenu(name, name, "", items, Submenu::ValueType::String);
#ifdef __P2PLAY__
        addSubmenu(name + " users", "Users", "", {});
        parents[name + " users"] = name;
        addSubmenu(name + " server cache", "Server cache", "", {});
        addSubmenu(name + " server storage", "Server storage", "", {});
        addSubmenu(name + " server bittorrent", "BitTorrent", "", {});
        addSubmenu(name + " server covers", "Cover extraction", "", {});
        addSubmenu(name + " server MediaMesh", "MediaMesh discovery", "", {});
        for (const char *section : {"server cache", "server storage", "server bittorrent", "server covers", "server MediaMesh"})
            parents[name + " " + section] = name;
#endif

        // the servers found (DLNA, TorrServer, Samba): one picked sets the url
        addSubmenu(name + " search", name + " search", PPLAYConfig::networkOption(i), {}, Submenu::ValueType::String);
        auto addText = [&](const std::string &key, const char *option) {
            addSubmenu(key, key, option, {MenuItem("", "", Pos::Top)}, Submenu::ValueType::String,
                       Submenu::MenuType::TextInput);
        };
        addText(name + " name", PPLAYConfig::networkNameOption(i));
        addText(name + " url", PPLAYConfig::networkOption(i));
        addText(name + " user", PPLAYConfig::networkUserOption(i));
        addText(name + " password", PPLAYConfig::networkPasswordOption(i));
        addText(name + " token", PPLAYConfig::networkTokenOption(i));
#ifdef __P2PLAY__
        addText(name + " owner password", PPLAYConfig::networkOwnerPasswordOption(i));
        addText(name + " port", PPLAYConfig::networkPortOption(i));
        addSubmenu(name + " loopback", "Local access only", PPLAYConfig::networkLoopbackOption(i),
                   makeIntItems({{"On", 1}, {"Off", 0}}), Submenu::ValueType::Integer);
        std::vector<MenuItem> instanceItems;
        for (const char *instanceName: {"External", "Built-in"}) {
            MenuItem instanceItem(instanceName, "", Pos::Top);
            instanceItem.label = pplay::tr(instanceName);
            instanceItems.push_back(instanceItem);
        }
        addSubmenu(name + " instance", "Instance", PPLAYConfig::networkInstanceOption(i), instanceItems,
                   Submenu::ValueType::String);
#endif
        std::vector<MenuItem> typeItems;
        for (auto &typeName: pplay::Io::networkTypeNames()) {
            MenuItem typeItem(typeName, "", Pos::Top);
            typeItem.label = pplay::tr(typeName);
            typeItems.push_back(typeItem);
        }
        addSubmenu(name + " type", name + " type", PPLAYConfig::networkTypeOption(i), typeItems,
                   Submenu::ValueType::String);
        addSubmenu(name + " timeout", "Connection timeout", PPLAYConfig::networkTimeoutOption(i), makeAdjustItems(),
                   Submenu::ValueType::Integer, Submenu::MenuType::Adjust, 1.0f, 300.0f, 5.0f, "s");
        addSubmenu(name + " tls", "TLS certificates checked (HTTPS)", PPLAYConfig::networkTlsOption(i),
                   makeIntItems({{"On", 1}, {"Off", 0}}), Submenu::ValueType::Integer);
        addSubmenu(name + " sync", "Torrents and watched marks refreshed every", PPLAYConfig::networkSyncOption(i),
                   makeAdjustItems(), Submenu::ValueType::Integer, Submenu::MenuType::Adjust, 10.0f, 600.0f, 10.0f, "s");
        addSubmenu(name + " buffer", "Buffer memory", PPLAYConfig::networkBufferOption(i), makeAdjustItems(),
                   Submenu::ValueType::Integer, Submenu::MenuType::Adjust, 10.0f, (float) CACHE_MB_MAX, 10.0f, "MB");
#ifdef __SMB2__
        addSubmenu(name + " smb", "Buffer memory", PPLAYConfig::networkSmbBufferOption(i), makeAdjustItems(),
                   Submenu::ValueType::Integer, Submenu::MenuType::Adjust, 1.0f, 100.0f, 1.0f, "MB");
#endif
    } else {
        auto *submenu = getMenuMainOptionsSubmenu(name);
        if (submenu != nullptr) {
            std::vector<MenuItem> current;
            for (auto *button : submenu->getButtons()) current.push_back(button->item);
            if (!sameNetworkMenuStructure(current, items)) {
                MenuItem *selected = submenu->getSelection();
                const std::string selectedName = selected != nullptr ? selected->name : "";
                submenu->setItems(items);
                if (!selectedName.empty()) submenu->select(selectedName);
            }
            // Refresh dynamic values and visibility without rebuilding an unchanged
            // list. This keeps focus stable while an adjusted network value is saved.
            submenu->refresh();
        }
    }
}

std::vector<MenuItem> MenuMain::networkCategoryItems() {
    std::vector<MenuItem> items;
    for (int i = 1; i <= main->getConfig()->getNetworkCount(); i++) {
        items.emplace_back(networkKey(i), networkIcon(main->getConfig(), i), MenuItem::Position::Top);
    }
    items.emplace_back("Add network", "net_add.png", MenuItem::Position::Top);
    items.back().label = pplay::tr("Add network");
    size_t settings = items.size();
    items.insert(items.end(), networkSettings.begin(), networkSettings.end());
    // the settings apart from the networks
    items[settings].line = true;
    for (auto &item: items) {
        parents[item.name] = "Networks";
    }
    return items;
}

void MenuMain::updateNetworks(bool force) {
    int count = main->getConfig()->getNetworkCount();
    // Refresh every existing network menu too: its type may have changed between
    // P2Play and another protocol, which controls whether server settings are shown.
    for (int i = 1; i <= count; i++) {
        addNetworkMenus(i);
    }
    if (force || count != networkItems) {
        networkItems = count;
        auto category = menuMainOptionsSubmenus.find("Networks");
        if (category != menuMainOptionsSubmenus.end()) {
            MenuItem *selected = category->second->getSelection();
            std::string name = selected != nullptr ? selected->name : "";
            category->second->setItems(networkCategoryItems());
            category->second->select(name);
        }
        setItems(main->moduleItems());
    }
    updateNetworkLabels();
    reloadModules();
}

void MenuMain::showNetwork(int index, const std::string &select) {
    if (index < 1 || index > main->getConfig()->getNetworkCount()) return;
    bool showEngineSettings = false;
    bool showUserManagement = false;
#ifdef __P2PLAY__
    auto *config = main->getConfig();
    const auto type = pplay::Io::parseNetworkType(
        config->getOption(PPLAYConfig::networkTypeOption(index))->getString());
    const bool p2play = type == pplay::Io::NetworkType::P2Play ||
                        type == pplay::Io::NetworkType::P2PlayEmbedded;
    if (p2play) {
        const std::string context = config->getOption(PPLAYConfig::networkOption(index))->getString();
        const int timeout = config->getOption(PPLAYConfig::networkTimeoutOption(index))->getInteger();
        bool ready = true;
        if (pplay::Io::get()->isEmbeddedNetwork(context)) {
            pplay::Io::get()->setCurrentNetwork(index);
            ready = pplay::Io::get()->waitUntilEmbeddedReady(timeout);
        }
        if (ready) {
            // A successful engine-settings response proves owner-level access and
            // also implies user-management access. Otherwise query the current rank
            // to expose user management only to admins (rank >= 50).
            pplay::P2Play::EngineSettings settings;
            std::string error;
            showEngineSettings = pplay::P2Play::getEngineSettings(context, timeout, &settings, &error);
            showUserManagement = showEngineSettings;
            // Only follow an authorization denial with a rank query. A timeout,
            // DNS failure or offline server should not double the menu-open delay.
            if (!showUserManagement && error.find("403") != std::string::npos) {
                int rank = 0;
                error.clear();
                showUserManagement = pplay::P2Play::getCurrentUserRank(context, timeout, &rank, &error)
                                     && rank >= 50;
            }
        }
    }
#endif

    addNetworkMenus(index, showEngineSettings, showUserManagement);
    MenuMainOptionsSubmenu *submenu = getMenuMainOptionsSubmenu(networkKey(index));
    if (submenu == nullptr) return;
    submenu->setReturnMenu(menuMainOptions);
    submenu->setVisibility(Visibility::Visible, true);
    if (!select.empty()) submenu->select(select);
}

#ifdef __P2PLAY__
void MenuMain::showNetworkEngineSettings(int index, const std::string &section, Menu *returnMenu) {
    if (index < 1 || index > main->getConfig()->getNetworkCount()) return;
    auto *config = main->getConfig();
    const auto type = pplay::Io::parseNetworkType(config->getOption(PPLAYConfig::networkTypeOption(index))->getString());
    if (type != pplay::Io::NetworkType::P2Play && type != pplay::Io::NetworkType::P2PlayEmbedded) return;
    const std::string context = config->getOption(PPLAYConfig::networkOption(index))->getString();
    const int timeout = config->getOption(PPLAYConfig::networkTimeoutOption(index))->getInteger();
    if (pplay::Io::get()->isEmbeddedNetwork(context)) {
        pplay::Io::get()->setCurrentNetwork(index);
#ifdef __P2PLAY__

        if (!pplay::Io::get()->waitUntilEmbeddedReady(timeout)) {
            main->getStatus()->show("Error", pplay::tr("Embedded P2Play did not become ready; check the owner password."));
            return;
        }
#endif
    }
    pplay::P2Play::EngineSettings settings;
    std::string error;
    if (!pplay::P2Play::getEngineSettings(context, timeout, &settings, &error)) {
        main->getStatus()->show("Error", error);
        return;
    }

    using Pos = MenuItem::Position;
    std::vector<MenuItem> items;
    auto add = [&](const char *key, const char *label, const std::string &value) {
        MenuItem item(label, "", Pos::Top, 0, true, key);
        item.label = pplay::tr(label);
        item.value = value;
        item.valueAccent = true;
        // Boolean rows are immediate switches, but are not submenus: activate
        // them on the first pointer/touch press without drawing a chevron.
        const std::string setting(key);
        item.activateOnPointerDown = setting == "UseDisk" || setting == "DiskCacheEnabled" ||
                                     setting == "DisableUpload" || setting == "DisableTCP" ||
                                     setting == "DisableUTP" || setting == "DisableDHT" ||
                                     setting == "DisablePEX" || setting == "EnableIPv6" ||
                                     setting == "EnableLPD" || setting == "LPDIPv6" ||
                                     setting == "ForceEncrypt" || setting == "AllowPrivateDhtNodes" ||
                                     setting == "PublisherProxyEnabled" || setting == "PublisherProxyClearCredentials" ||
                                     setting == "DisableUPNP" || setting == "CoverFiles" ||
                                     setting == "CoverEmbedded" || setting == "CoverProbe" || setting == "CoverMode" ||
                                     setting == "DisableMeshDirectory";
        items.push_back(item);
    };
    constexpr int64_t mib = 1024ll * 1024;
    if (section == "cache") {
        add("CacheSize", "RAM cache size (MiB)", std::to_string(settings.cacheSize / mib));
        add("CacheTtlDays", "Metadata/query cache TTL (days)", std::to_string(settings.cacheTtlDays));
        add("ReaderReadAHead", "Read-ahead cache (%)", std::to_string(settings.readAhead));
        add("PreloadCache", "Preload cache (%)", std::to_string(settings.preloadCache));
    } else if (section == "storage") {
        add("UseDisk", "Use disk storage instead of RAM", settings.useDisk ? pplay::tr("On") : pplay::tr("Off"));
        add("DiskCacheEnabled", "Limited disk cache", settings.diskCacheEnabled ? pplay::tr("On") : pplay::tr("Off"));
        if (settings.diskCacheEnabled)
            add("DiskCacheSize", "Disk cache size (MiB)", std::to_string(settings.diskCacheSize / mib));
        // TorrentsSavePath belongs to the legacy unlimited disk-storage mode, not the
        // bounded cache (whose location is managed internally by the server).
        if (settings.useDisk)
            add("TorrentsSavePath", "Torrent storage path", settings.savePath.empty() ? pplay::tr("<default>") : settings.savePath);
    } else if (section == "bittorrent") {
        add("PeersListenPort", "BitTorrent port (0 = random)", std::to_string(settings.listenPort));
        add("TorrentDisconnectTimeout", "Idle torrent timeout (s)", std::to_string(settings.disconnectTimeout));
        add("ConnectionsLimit", "Connection limit", std::to_string(settings.connectionsLimit));
        add("DownloadRateLimit", "Download limit",
            settings.downloadRateLimit == 0 ? pplay::tr("Unlimited")
                : pplay::RateFormat::bytesPerSecond(static_cast<double>(settings.downloadRateLimit) * 1024.0));
        add("UploadRateLimit", "Upload limit",
            settings.uploadRateLimit == 0 ? pplay::tr("Unlimited")
                : pplay::RateFormat::bytesPerSecond(static_cast<double>(settings.uploadRateLimit) * 1024.0));
        add("DisableUpload", "Disable upload", settings.disableUpload ? pplay::tr("On") : pplay::tr("Off"));
        add("DisableTCP", "Disable TCP", settings.disableTcp ? pplay::tr("On") : pplay::tr("Off"));
        add("DisableUTP", "Disable uTP", settings.disableUtp ? pplay::tr("On") : pplay::tr("Off"));
        add("DisableDHT", "Disable public DHT", settings.disableDht ? pplay::tr("On") : pplay::tr("Off"));
        add("DisablePEX", "Disable peer exchange (PEX)", settings.disablePex ? pplay::tr("On") : pplay::tr("Off"));
        add("EnableIPv6", "Enable IPv6 peer connections (restart required)", settings.enableIpv6 ? pplay::tr("On") : pplay::tr("Off"));
        add("EnableLPD", "Enable local peer discovery (LAN)", settings.enableLsd ? pplay::tr("On") : pplay::tr("Off"));
        add("LPDIPv6", "Enable IPv6 local peer discovery (LPD IPv6)", settings.enableLsdIpv6 ? pplay::tr("On") : pplay::tr("Off"));
        add("ForceEncrypt", "Force BitTorrent encryption (MSE/PE)", settings.forceEncrypt ? pplay::tr("On") : pplay::tr("Off"));
        add("DisableUPNP", "Disable UPnP / NAT-PMP", settings.disableUpnp ? pplay::tr("On") : pplay::tr("Off"));
        add("P2PDhtBootstrap", "Public DHT bootstrap peers", settings.dhtBootstrap.empty() ? pplay::tr("<default>") : settings.dhtBootstrap);
        add("AllowPrivateDhtNodes", "Allow private / loopback DHT nodes", settings.allowPrivateDhtNodes ? pplay::tr("On") : pplay::tr("Off"));
        add("PublisherProxyEnabled", "SOCKS5 proxy", settings.proxyEnabled ? pplay::tr("On") : pplay::tr("Off"));
        add("PublisherProxyEndpoint", "SOCKS5 endpoint", settings.proxyHost.empty() ? pplay::tr("<not set>") : settings.proxyHost + ":" + std::to_string(settings.proxyPort));
        add("PublisherProxyCredentials", "SOCKS5 credentials", settings.proxyCredentialsSet ? pplay::tr("Configured") : pplay::tr("Not set"));
        if (settings.proxyCredentialsSet)
            add("PublisherProxyClearCredentials", "Clear SOCKS5 credentials", pplay::tr("Clear"));
    } else if (section == "covers") {
        const std::string coverModeLabel = settings.coverMode == "all" ? pplay::tr("Enabled everywhere") :
                                           settings.coverMode == "off" ? pplay::tr("Off") :
                                           pplay::tr("Library only");
        add("CoverMode", "Temporary torrent activation", coverModeLabel);
        add("CoverFiles", "Find artwork in torrent files", settings.coverFiles ? pplay::tr("On") : pplay::tr("Off"));
        add("CoverEmbedded", "Extract embedded artwork", settings.coverEmbedded ? pplay::tr("On") : pplay::tr("Off"));
        add("CoverProbe", "Extract video frame posters", settings.coverProbe ? pplay::tr("On") : pplay::tr("Off"));
    } else if (section == "MediaMesh") {
        add("DisableMeshDirectory", "Do not use MediaMesh (restart)", settings.disableMeshDirectory ? pplay::tr("On") : pplay::tr("Off"));
    } else {
        return;
    }

    const std::string parentKey = networkKey(index);
    const std::string key = parentKey + " server " + (section == "MediaMesh" ? "MediaMesh" : section);
    const std::string title = section == "MediaMesh" ? "MediaMesh discovery" :
                              section == "cache" ? "Server cache" : section == "storage" ? "Server storage" :
                              section == "covers" ? "Cover extraction" : "BitTorrent";
    auto *submenu = getMenuMainOptionsSubmenu(key);
    if (submenu == nullptr) {
        addSubmenu(key, title, "", items);
        submenu = getMenuMainOptionsSubmenu(key);
        parents[key] = parentKey;
    } else {
        submenu->setItems(items);
    }
    submenu->setTitle(title);
    submenu->setSide(!menuMainOptions->fromPlayer);
    submenu->setReturnMenu(returnMenu);
    if (returnMenu != nullptr) returnMenu->setVisibility(Visibility::Hidden, true);
    submenu->setVisibility(Visibility::Visible, true);
}

#endif

#ifdef __P2PLAY__
bool MenuMain::importNetworkLink(const std::string &url) {
    const std::string prefix = "pplay://network";
    if (url.compare(0, prefix.size(), prefix) != 0 ||
        (url.size() > prefix.size() && url[prefix.size()] != '?')) return false;

    std::map<std::string, std::string> values;
    const size_t queryAt = url.find('?');
    if (queryAt != std::string::npos) {
        size_t start = queryAt + 1;
        while (start <= url.size()) {
            const size_t end = url.find('&', start);
            const std::string item = url.substr(start, end == std::string::npos ? std::string::npos : end - start);
            const size_t equal = item.find('=');
            if (equal != std::string::npos) {
                const std::string key = pplay::Http::unescape(item.substr(0, equal));
                const std::string value = pplay::Http::unescape(item.substr(equal + 1));
                if (!key.empty()) values[key] = value;
            }
            if (end == std::string::npos) break;
            start = end + 1;
        }
    }

    const int version = values.count("version") ? std::atoi(values["version"].c_str()) : 0;
    const std::string typeName = values["type"];
    const auto type = pplay::Io::parseNetworkType(typeName);
    const std::string name = values["name"];
    const std::string address = PPLAYConfig::withoutCredentials(values["url"]);
    if (version != 1 || type == pplay::Io::NetworkType::Auto || address.empty()) {
        main->showMessage(pplay::tr("Import network"), pplay::tr("This network link is invalid or unsupported."),
                          pplay::tr("OK"));
        return true;
    }

    const std::string summary = (name.empty() ? typeName : name) + "\n" + typeName + "\n" + address;
    if (main->showMessage(pplay::tr("Import network"), summary,
                          pplay::tr("Add"), pplay::tr("Cancel")) != c2d::MessageBox::LEFT) {
        return true;
    }

    PPLAYConfig *config = main->getConfig();
    const int index = config->addNetwork();
    auto setString = [&](const char *optionName, const std::string &value) {
        auto *option = config->getOption(optionName);
        option->setType(c2d::config::Option::Type::String);
        option->setString(value);
    };
    auto setInteger = [&](const char *optionName, int value) {
        auto *option = config->getOption(optionName);
        option->setType(c2d::config::Option::Type::Integer);
        option->setInteger(value);
    };

    // Never import a loopback URL as a built-in instance on another device.
    setString(PPLAYConfig::networkTypeOption(index), typeName);
    setString(PPLAYConfig::networkInstanceOption(index), "External");
    setString(PPLAYConfig::networkNameOption(index), name);
    setString(PPLAYConfig::networkUserOption(index), values["user"]);
    setString(PPLAYConfig::networkPasswordOption(index), values["password"]);
    setString(PPLAYConfig::networkOwnerPasswordOption(index), values["owner"]);
    setString(PPLAYConfig::networkTokenOption(index), values["token"]);
    setInteger(PPLAYConfig::networkTimeoutOption(index),
               values.count("timeout") ? std::max(1, std::min(300, std::atoi(values["timeout"].c_str()))) : 15);
    setInteger(PPLAYConfig::networkTlsOption(index),
               values.count("tls") ? std::atoi(values["tls"].c_str()) != 0 : 1);
    setInteger(PPLAYConfig::networkSyncOption(index),
               values.count("sync") ? std::max(10, std::min(600, std::atoi(values["sync"].c_str()))) : 60);
#ifdef __SMB2__
    setInteger(PPLAYConfig::networkSmbBufferOption(index),
               values.count("smb") ? std::max(1, std::min(100, std::atoi(values["smb"].c_str()))) : 10);
#endif
    setInteger(PPLAYConfig::networkBufferOption(index),
               values.count("buffer") ? std::max(10, std::min(CACHE_MB_MAX, std::atoi(values["buffer"].c_str()))) : 150);
    config->setNetworkUrl(index, address);
    config->save();
    main->applyConfig();
    updateNetworks(true);
    showNetwork(index);
    main->getStatus()->show("Info", pplay::tr("Network imported"));
    return true;
}
#endif

#ifdef __P2PLAY__
void MenuMain::showNetworkUsers(int index, const std::string &select) {
    if (index < 1 || index > main->getConfig()->getNetworkCount()) return;
    const auto type = pplay::Io::parseNetworkType(
            main->getConfig()->getOption(PPLAYConfig::networkTypeOption(index))->getString());
    if (type != pplay::Io::NetworkType::P2Play && type != pplay::Io::NetworkType::P2PlayEmbedded) return;
    const std::string configuredUrl = main->getConfig()->getOption(PPLAYConfig::networkOption(index))->getString();
    const std::string context = configuredUrl;
    const int timeout = main->getConfig()->getOption(PPLAYConfig::networkTimeoutOption(index))->getInteger();
    if (pplay::Io::get()->isEmbeddedNetwork(configuredUrl)) {
        pplay::Io::get()->setCurrentNetwork(index);
#ifdef __P2PLAY__

        if (!pplay::Io::get()->waitUntilEmbeddedReady(timeout)) {
            main->getStatus()->show("Error", pplay::tr("Embedded P2Play did not become ready; check the owner password."));
            return;
        }
#endif
    }
    std::vector<pplay::P2Play::ServerUser> users;
    int actorRank = 0;
    std::string error;
    if (!pplay::P2Play::getUsers(context, timeout, &users, &actorRank, &error)) {
        main->getStatus()->show("Error", error);
        return;
    }

    const std::string network = networkKey(index);
    const std::string key = network + " users";
    auto found = menuMainOptionsSubmenus.find(key);
    if (found == menuMainOptionsSubmenus.end()) {
        addSubmenu(key, "Users", "", {});
        found = menuMainOptionsSubmenus.find(key);
    }
    std::vector<MenuItem> items;
    for (const auto &user : users) {
        MenuItem item(user.id, "", MenuItem::Position::Top, 0, true, user.id);
        item.label = user.username + " — " + userRoleName(user.rank);
        if (user.banned) item.label += " — " + pplay::tr("Banned");
        item.opens = true;
        item.line = items.empty();
        items.push_back(item);
    }
    MenuItem add("Add user", "net_add.png", MenuItem::Position::Top);
    add.line = true;
    items.push_back(add);

    parents[key] = network;
    found->second->setTitle(pplay::tr("Users"));
    found->second->setItems(items);
    found->second->setSide(!menuMainOptions->fromPlayer);
    found->second->setVisibility(Visibility::Visible, true);
    if (!select.empty()) found->second->select(select);
}

void MenuMain::showNetworkUserDetails(int index, const std::string &userId) {
    if (index < 1 || index > main->getConfig()->getNetworkCount() || userId.empty()) return;
    const std::string context = main->getConfig()->getOption(PPLAYConfig::networkOption(index))->getString();
    const int timeout = main->getConfig()->getOption(PPLAYConfig::networkTimeoutOption(index))->getInteger();
    std::vector<pplay::P2Play::ServerUser> users;
    int actorRank = 0;
    std::string error;
    if (!pplay::P2Play::getUsers(context, timeout, &users, &actorRank, &error)) {
        main->getStatus()->show("Error", error);
        return;
    }
    auto user = std::find_if(users.begin(), users.end(), [&](const pplay::P2Play::ServerUser &candidate) {
        return candidate.id == userId;
    });
    if (user == users.end()) {
        main->getStatus()->show("Error", pplay::tr("User not found"));
        showNetworkUsers(index);
        return;
    }

    const std::string usersKey = networkKey(index) + " users";
    const std::string detailKey = networkKey(index) + " user " + userId;
    std::vector<MenuItem> details;
    if (user->id == "owner" || user->rank >= 100) {
        details.emplace_back("Owner account is protected", "", MenuItem::Position::Top, 0, false);
    } else if (actorRank <= user->rank) {
        details.emplace_back("Insufficient permissions", "", MenuItem::Position::Top, 0, false);
    } else {
        details.emplace_back("Change password", "", MenuItem::Position::Top, 0, true, userId);
        MenuItem role("Role", "", MenuItem::Position::Top, 0, true, userId);
        role.label = pplay::tr("Role") + ": " + userRoleName(user->rank);
        role.opens = true;
        details.push_back(role);
        details.emplace_back("Delete user", "", MenuItem::Position::Top, 0, true, userId);
    }

    auto setDynamic = [&](const std::string &key, const std::string &titleText,
                          const std::string &parent, const std::vector<MenuItem> &items) {
        auto it = menuMainOptionsSubmenus.find(key);
        if (it == menuMainOptionsSubmenus.end()) {
            addSubmenu(key, titleText, "", items);
            it = menuMainOptionsSubmenus.find(key);
        } else {
            it->second->setTitle(titleText);
            it->second->setItems(items);
        }
        parents[key] = parent;
        it->second->setSide(!menuMainOptions->fromPlayer);
        return it->second;
    };

    const std::string roleKey = detailKey + " role";
    std::vector<MenuItem> roles;
    const std::pair<const char *, int> roleOptions[] = {
            {"Administrator", 50}, {"User", 10}, {"Guest", 1}};
    for (const auto &role : roleOptions) {
        if (role.second >= actorRank || role.second == user->rank) continue;
        MenuItem item(role.first, "", MenuItem::Position::Top, role.second, true, userId);
        roles.push_back(item);
    }
    if (roles.empty()) {
        roles.emplace_back("No other role can be assigned", "", MenuItem::Position::Top, 0, false);
    }
    setDynamic(roleKey, pplay::tr("Role"), detailKey, roles);
    auto *detail = setDynamic(detailKey, user->username, usersKey, details);
    detail->setVisibility(Visibility::Visible, true);
}

#endif

void MenuMain::updateNetworkLabels() {
    for (int i = 1; i <= main->getConfig()->getNetworkCount(); i++) {
        const std::string key = networkKey(i);
        const std::string name = main->getConfig()->getOption(PPLAYConfig::networkNameOption(i))->getString();
        const std::string url =
                PPLAYConfig::withoutCredentials(main->getConfig()->getOption(PPLAYConfig::networkOption(i))->getString());
        // the item name stays the menu key
        std::string label = pplay::tr("Network") + " " + std::to_string(i);
        if (!url.empty() && !name.empty() && name != key) {
            label += " (" + name + ")";
        }
        for (auto *button: getMenuMainOptionsSubmenu("Networks")->getButtons()) {
            if (button->item.name == key) {
                button->item.label = label;
                button->setIcon(networkIcon(main->getConfig(), i));
                button->refreshText();
            }
        }
        auto submenu = menuMainOptionsSubmenus.find(key);
        if (submenu != menuMainOptionsSubmenus.end()) {
            submenu->second->setTitle(label);
            for (auto *button: submenu->second->getButtons()) {
                if (button->item.name == key + " name") {
                    button->item.label = pplay::tr("Network name");
                } else if (button->item.name == key + " url") {
                    button->item.label = pplay::tr("URL");
                } else if (button->item.name == key + " type") {
                    button->item.label = pplay::tr("Type");
                } else if (button->item.name == key + " user") {
                    button->item.label = pplay::tr("User");
                } else if (button->item.name == key + " password") {
                    button->item.label = pplay::tr("Password");
                } else if (button->item.name == key + " owner password") {
                    button->item.label = pplay::tr("Owner password");
                } else if (button->item.name == key + " port") {
                    button->item.label = pplay::tr("Embedded HTTP port");
                } else if (button->item.name == key + " loopback") {
                    button->item.label = pplay::tr("Local access only");
                } else if (button->item.name == key + " instance") {
                    button->item.label = pplay::tr("Instance");
                } else if (button->item.name == key + " token") {
                    button->item.label = pplay::tr("Token");
                } else if (button->item.name == key + " search") {
                    button->item.label = pplay::tr("Search servers");
                } else if (button->item.name == key + " users") {
                    button->item.label = pplay::tr("Users");
                } else if (button->item.name == key + " timeout") {
                    button->item.label = pplay::tr("Connection timeout");
                } else if (button->item.name == key + " tls") {
                    button->item.label = pplay::tr("Certificate check");
                } else if (button->item.name == key + " sync") {
                    button->item.label = pplay::tr("Synchronization");
                } else if (button->item.name == key + " buffer") {
                    button->item.label = pplay::tr("MPV buffer");
                } else if (button->item.name == key + " smb") {
                    button->item.label = pplay::tr("SMB buffer");
                } else if (button->item.name == key + " up") {
                    button->item.label = pplay::tr("Move up");
                } else if (button->item.name == key + " down") {
                    button->item.label = pplay::tr("Move down");
                } else if (button->item.name == key + " delete") {
                    button->item.label = pplay::tr("Delete network");
                }
                button->refreshText();
            }
        }
        for (const char *suffix: {" name", " url", " user", " password", " owner password", " token", " instance", " type", " tls", " search", " users", " port", " loopback"}) {
            auto sub = menuMainOptionsSubmenus.find(key + suffix);
            if (sub != menuMainOptionsSubmenus.end()) {
                std::string what = std::string(suffix) == " name"       ? "Network name"
                                   : std::string(suffix) == " url"      ? "URL"
                                   : std::string(suffix) == " user"     ? "User"
                                   : std::string(suffix) == " password" ? "Password"
                                   : std::string(suffix) == " owner password" ? "Owner password"
                                   : std::string(suffix) == " token"    ? "Token"
                                   : std::string(suffix) == " instance" ? "Instance"
                                   : std::string(suffix) == " type"     ? "Type"
                                   : std::string(suffix) == " tls"      ? "Certificate check"
                                   : std::string(suffix) == " users"    ? "Users"
                                   : std::string(suffix) == " port"     ? "Embedded HTTP port"
                                   : std::string(suffix) == " loopback" ? "Local access only"
                                                                        : "Search servers";
                sub->second->setTitle(label + ": " + pplay::tr(what));
            }
        }
    }
}

void MenuMain::openSettings(bool fromPlayer) {
    menuMainOptions->fromPlayer = fromPlayer;
    menuMainOptions->setSide(!fromPlayer);
    for (auto &submenu: menuMainOptionsSubmenus) {
        submenu.second->setSide(!fromPlayer);
    }
    if (fileEditor != nullptr) {
        fileEditor->setSide(!fromPlayer);
    }
    menuMainOptions->setVisibility(Visibility::Visible);
}

void MenuMain::openSettingsSubmenuFromPlayer(const std::string &name, Menu *returnMenu) {
    MenuMainOptionsSubmenu *submenu = getMenuMainOptionsSubmenu(name);
    if (submenu == nullptr || returnMenu == nullptr) {
        return;
    }
    openSettings(true);
    menuMainOptions->setVisibility(Visibility::Hidden, true);
    submenu->setReturnMenu(returnMenu);
    submenu->setVisibility(Visibility::Visible, true);
}

void MenuMain::closePlayerSettings() {
    if (!menuMainOptions->fromPlayer) {
        return;
    }
    menuMainOptions->setVisibility(Visibility::Hidden, true);
    for (auto &submenu: menuMainOptionsSubmenus) {
        submenu.second->setReturnMenu(nullptr);
        submenu.second->setVisibility(Visibility::Hidden, true);
    }
    if (fileEditor != nullptr) {
        fileEditor->setVisibility(Visibility::Hidden, true);
    }
}

MenuFileEditor *MenuMain::getFileEditor() {
    return fileEditor;
}

void MenuMain::reloadModules() {
    updateNetworkLabels();
    std::vector<bool> shownBefore;
    for (auto &button: buttons) {
        shownBefore.push_back(button->item.enabled);
    }
    // shown with something in them (or opened)
    for (auto &button: buttons) {
        int id = button->item.id;
        if (button->item.name == "Local") {
            bool shown = main->getConfig()->getOption(OPT_SHOW_LOCAL)->getInteger() != 0;
            button->item.enabled = shown;
            button->item.selectable = shown;
        }
        if (id == MODULE_SAVED || id == MODULE_PLAYLISTS) {
            // hidden by the settings: still there while open
            bool allowed = main->getConfig()->getOption(id == MODULE_SAVED ? OPT_SHOW_SAVED : OPT_SHOW_PLAYLISTS)
                                   ->getInteger() != 0;
            bool shown = main->getcurrentModuleIndex() == id
                         || (allowed && (id == MODULE_SAVED ? pplay::Saved::any() : pplay::Playlists::any()));
            button->item.enabled = shown;
            button->item.selectable = shown;
        }
    }
    for (auto &button: buttons) {
        if (button->item.id < 1 || button->item.id > main->getConfig()->getNetworkCount()) {
            continue;
        }

        const int networkIndex = button->item.id;
        const std::string url = main->getConfig()->getOption(PPLAYConfig::networkOption(networkIndex))->getString();
        std::string name = main->getConfig()->getOption(PPLAYConfig::networkNameOption(networkIndex))->getString();
        if (name.empty() || name == "Network " + std::to_string(networkIndex)) {
            name = pplay::tr("Network") + " " + std::to_string(networkIndex);
        }

        button->item.label = name;
        button->setIcon(networkIcon(main->getConfig(), networkIndex));
        button->item.enabled = !url.empty();
        button->item.selectable = !url.empty();
        button->refreshText();
        button->setVisibility(!url.empty() && button->isVisible() ? Visibility::Visible : Visibility::Hidden);
    }

    // the networks apart: a line above the first one shown, another under the last one
    MenuButton *firstNetwork = nullptr;
    for (auto &button: buttons) {
        if (button->item.id >= 1 && button->item.id <= main->getConfig()->getNetworkCount() && button->item.enabled) {
            firstNetwork = firstNetwork == nullptr ? button : firstNetwork;
        }
    }
    for (auto &button: buttons) {
        bool network = button->item.id >= 1 && button->item.id <= main->getConfig()->getNetworkCount();
        button->setLine(firstNetwork != nullptr && (button == firstNetwork || (!network && button->item.name == "Settings")));
    }

    // other rows: the height (and the slide) made to them again
    for (size_t i = 0; i < buttons.size(); i++) {
        if (buttons[i]->item.enabled != shownBefore[i]) {
            fit();
            break;
        }
    }

    if (!isButtonSelectable(index)) {
        reset();
    } else {
        updateSelectionState();
        ensureSelectionVisible();
    }
    updateScroll();
    if (index >= 0 && index < (int) buttons.size()) {
        highlight->tweenTo({0, buttons[index]->getPosition().y});
    }
    updateSelectionHighlight();
}

void MenuMain::setSelection(int moduleId) {
    // id 0 belongs to the Exit command, never to an active module.
    bool found = false;
    for (auto &button: buttons) {
        if (moduleId == 0 || button->item.id != moduleId
            || !button->item.enabled || !button->item.selectable) {
            continue;
        }
        found = true;
        current->setVisibility(button->isVisible() ? Visibility::Visible : Visibility::Hidden);
        current->tweenTo(button->getPosition());
        break;
    }
    // The active module marker is separate from keyboard / pointer focus. Never leave
    // it at an old row when the active network or module is no longer in this menu.
    if (!found) {
        hideCurrent();
    }
}

void MenuMain::updateSelectionHighlight() {
    int index = main->getcurrentModuleIndex();
    pplay::Utility::log(pplay::Utility::LogLevel::Debug,
                        "MenuMain::updateSelectionHighlight index=" + std::to_string(index));
    setSelection(index);
}

void MenuMain::onOptionSelection(MenuItem *item) {
    if (item->name == "Local") {
        setVisibility(Visibility::Hidden, true);
        main->setCurrentModuleIndex(item->id);
        main->show(Main::MenuType::Local);
    } else if (item->name == "Settings") {
        setVisibility(Visibility::Hidden, true);
        openSettings(false);
    } else if (item->name == "Playlists") {
        setVisibility(Visibility::Hidden, true);
        main->setCurrentModuleIndex(item->id);
        main->show(Main::MenuType::Playlists);
    } else if (item->name == "Saved") {
        setVisibility(Visibility::Hidden, true);
        main->setCurrentModuleIndex(item->id);
        main->show(Main::MenuType::Saved);
#ifdef __SWITCH__
    } else if (item->name == "Usb") {
        setVisibility(Visibility::Hidden, true);
        main->setCurrentModuleIndex(item->id);
        main->show(Main::MenuType::Usb);
#endif
    } else if (item->id) {
        setVisibility(Visibility::Hidden, true);
        main->setCurrentModuleIndex(item->id);
        main->show(Main::MenuType::Network);
    } else if (item->name == "Exit") {
        main->quit();
    }
}

void MenuMain::setVisibility(c2d::Visibility visibility, bool tweenPlay) {
    if (visibility == Visibility::Visible) {
        reloadModules();
    }
    int index = main->getcurrentModuleIndex();
    pplay::Utility::log(pplay::Utility::LogLevel::Debug, "MenuMain::setVisibility highlight=" + std::to_string(index));
    Menu::setVisibility(visibility, tweenPlay);
    setSelection(index);
}

bool MenuMain::onInput(c2d::Input::Player *players) {
    const unsigned int keys = players[0].buttons;
    // Only the root Main menu uses horizontal navigation as a close action.
    // Its child option menus keep their own Left/Right value/focus behavior.
    if (keys & (Input::Left | Input::Right)) {
        setVisibility(Visibility::Hidden, true);
        return true;
    }
    // A opens, B goes back.
    if (keys & Input::B) {
        setVisibility(Visibility::Hidden, true);
        return true;
    }

    bool result = Menu::onInput(players);
    int index = main->getcurrentModuleIndex();
    setSelection(index);
    return result;
}

bool MenuMain::isMenuVisible() {
    if (isVisible() || menuMainOptions->isVisible()) {
        return true;
    }

    for (auto &submenu: menuMainOptionsSubmenus) {
        if (submenu.second->isVisible()) {
            return true;
        }
    }
    if (fileEditor != nullptr && fileEditor->isVisible()) {
        return true;
    }

    return false;
}

void MenuMain::showParent(const std::string &key) {
    auto parent = parents.find(key);
    if (parent != parents.end() && parent->second.rfind("Network ", 0) == 0
        && parent->second.find(' ', 8) == std::string::npos) {
        const int index = std::atoi(parent->second.c_str() + 8);
        if (index > 0) {
            showNetwork(index);
            return;
        }
    }
    MenuMainOptionsSubmenu *submenu = parent != parents.end() ? getMenuMainOptionsSubmenu(parent->second) : nullptr;
    if (submenu != nullptr) {
        submenu->setVisibility(Visibility::Visible, true);
    } else {
        menuMainOptions->setVisibility(Visibility::Visible, true);
    }
}

MenuMainOptionsSubmenu *MenuMain::getMenuMainOptionsSubmenu(const std::string &name) {
    auto submenu = menuMainOptionsSubmenus.find(name);
    if (submenu != menuMainOptionsSubmenus.end()) {
        submenu->second->refresh();
        return submenu->second;
    }

    return nullptr;
}
