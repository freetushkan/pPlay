//
// Created by cpasjuste on 02/10/18.
//

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

#include "main.h"
#include "dialog.h"
#include "open_file_dialog.h"
#include "wait_overlay.h"
#include "message_dialog.h"
#include "round_rect.h"
#include "log_view.h"
#include "encodings.h"
#include "poster_cache.h"
#include "saved.h"
#include "folder_marks.h"
#include "torrserve.h"
#ifdef PPLAY_ENABLE_P2PLAY
#include "p2play.h"
#endif
#include "playlists.h"
#include "menu_main_items.h"
#include "i18n.h"
#include "input_map.h"
#include "io.h"
#include "net_time.h"
#include "platform.h"
#include "desktop_window.h"
#include "pointer_transform.h"
#include "modal_bounds.h"
#include "touch_mode.h"
#include "safe_area.h"
#if defined(__LINUX__) || defined(__PS5__) || defined(__SWITCH__) || defined(__ANDROID__)
#include "crashlog.h"
#endif
#include "paths.h"
#include "pplay_config.h"
#include "utility.h"

using namespace c2d;
using namespace pplay;

Main::Main(const c2d::Vector2f &size, pplay::Io *io, PPLAYConfig *cfg) : C2DRenderer(size) {

#ifndef NDEBUG
    Renderer::setPrintStats(true);
#endif

    pplayIo = io;
    config = cfg;
    Main::setIo(pplayIo);
    pplayIo->setConfig(config);
    setClearColor(COLOR_BG);

    // Keep the original display dimensions for scale calculation and video. Android
    // may narrow only the logical UI layout rectangle, without scaling the content.
    baseSize = Main::getSize();
    baseScaling = {baseSize.x / 1280.0f, baseSize.y / 720.0f};
#ifdef __ANDROID__
    // Use WindowInsets.displayCutout / rounded-corner safe insets automatically.
    horizontalInsets = Platform::safeSideInsets(baseSize.x, baseSize.y, true);
    androidGlobalMarginsApplied = horizontalInsets.x > 0.001f || horizontalInsets.y > 0.001f;

    const auto layout = pplay::SafeArea::horizontal(baseSize.x,
                                                     horizontalInsets.x, horizontalInsets.y);
    horizontalInsets = {layout.offsetX, baseSize.x - layout.offsetX - layout.width};
    Main::setSize(layout.width, baseSize.y);
    Main::setPosition(layout.offsetX, 0.0f);
    pplay::Utility::log(pplay::Utility::LogLevel::Info,
                        "Android: global horizontal margins left=" + std::to_string(horizontalInsets.x) +
                        " right=" + std::to_string(horizontalInsets.y) +
                        (androidGlobalMarginsApplied ? " (display cutout safe area)" : " (no side cutout insets)"));
    // The unused strips outside the shared UI/video viewport must be black.
    if (androidGlobalMarginsApplied) setClearColor(Color::Black);
#endif
#if defined(__ANDROID__)
    if (config->needsDpiScale()) {
        const Platform::InterfaceScales dpiScales = Platform::interfaceScales();
        config->getOption(OPT_UI_SCALE)->setFloat(dpiScales.main);
        config->getOption(OPT_OSD_SCALE)->setFloat(dpiScales.osd);
        config->getOption(OPT_MENU_SCALE)->setFloat(dpiScales.menu);
        config->save();
    }
#elif defined(__SWITCH__)
    if (config->needsDpiScale()) {
        config->getOption(OPT_UI_SCALE)->setFloat(1.4f);
        config->getOption(OPT_OSD_SCALE)->setFloat(1.2f);
        config->getOption(OPT_MENU_SCALE)->setFloat(1.1f);
        config->save();
    }
#endif
    uiScaleApplied = config->getOption(OPT_UI_SCALE)->getFloat();
    osdScale = config->getOption(OPT_OSD_SCALE)->getFloat();
    menuScale = config->getOption(OPT_MENU_SCALE)->getFloat();
    scaling = {baseScaling.x * uiScaleApplied, baseScaling.y * uiScaleApplied};
#ifdef __ANDROID__
    androidTouchDetected = Platform::isAndroidTouchDevice();
    const int touchSetting = config->getOption(OPT_ANDROID_TOUCH_MODE)->getInteger();
    const char *touchName = touchSetting > 0 ? "On" : (touchSetting == 0 ? "Off" : "Auto");
    pplay::Utility::log(pplay::Utility::LogLevel::Info,
                        std::string("pPlay ") + APP_VERSION_FULL + ": Android touch mode=" + touchName +
                        ", detected=" + (androidTouchDetected ? "true" : "false") +
                        ", effective=" + (androidTouchModeEnabled() ? "true" : "false"));
#endif
    pplay::Utility::log(pplay::Utility::LogLevel::Info, "Main: resolution " + std::to_string((int) Main::getSize().x)
                                                                + "x" + std::to_string((int) Main::getSize().y));

    Main::getInput()->setRepeatDelay(INPUT_DELAY);
#ifdef __LINUX__
    pplay::InputMap::setLinuxMouseTouchEmulation(
            config->getOption(OPT_LINUX_MOUSE_TOUCH_EMULATION)->getInteger() != 0);
#endif
    pplay::InputMap::setup(Main::getInput());
    timer = new C2DClock();

    createFont();

    statusBox = new StatusBox(this);
    statusBox->setOrigin(Origin::BottomLeft);
    statusBox->setLayer(10);
    Main::add(statusBox);

    blackout = new RectangleShape(getBaseSize());
    blackout->setPosition(-getHorizontalInsets().x, 0.0f);
    blackout->setFillColor(Color::Black);
    blackout->setLayer(1000);
    blackout->setVisibility(Visibility::Hidden);
    Main::add(blackout);

    // media information, pictures cache: what is not used for a month removed
    pplayIo->create(pplayIo->getDataPath() + "cache");
    pplay::PosterCache::cleanup(30);
    pplay::Saved::start(config);
    pplay::Playlists::start(config);
    pplay::FolderMarks::start(config);

    filer = new Filer(this, "/", {0, 0, Main::getSize().x, Main::getSize().y});
    filer->setLayer(1);
    Main::add(filer);

    statusBar = new StatusBar(this);
    statusBar->setLayer(10);
    Main::add(statusBar);
    // Without this trick the status bar is not shown on startup..
    statusBar->setVisibility(Visibility::Hidden, false);
    statusBar->setVisibility(Visibility::Visible, true);

    player = new Player(this);
    player->setLayer(2);
    Main::add(player);

    // under the menus: the rest darkened while one is open
    dim = new RectangleShape(getBaseSize());
    dim->setPosition(-getHorizontalInsets().x, 0.0f);
    dim->setFillColor(Color::Transparent);
    dim->setLayer(3);
    Main::add(dim);

    createMenus();

    // over the menus
    logView = new LogView(this);
    logView->setLayer(4);
    Main::add(logView);

    createMessageDialog();
    createTextEntryDialog();

    waitOverlay = new WaitOverlay(this);
    Main::add(waitOverlay);

    const float pickerWidth = std::min(Main::getSize().x * 0.84f, 920.0f * scaling.x);
    const float pickerHeight = Main::getSize().y * 0.84f;
    openFileDialog = new OpenFileDialog(this, {0, 0, pickerWidth, pickerHeight});
    Main::add(openFileDialog);

    pplay::Utility::log(pplay::Utility::LogLevel::Debug, "Main: ui created");

    showLast(false);
    restoreSession(false);
    // Initial focus only: subsequent menu openings preserve the menu's own focus.
    menu_main->selectId(currentModuleIndex);
}

void Main::createFont() {
    font = new Font();
    font->loadFromFile(pplayIo->getDataPath() + "skin/font.ttf");
#ifdef __LINUX__
    // the ui is scaled to the window: smoother glyphs (on whole pixels, see text_snap.cpp)
    font->setFilter(Texture::Filter::Linear);
#else
    font->setFilter(Texture::Filter::Point);
#endif
    font->setOffset({0, -4.0f});
}

std::vector<MenuItem> Main::moduleItems() {
    std::vector<MenuItem> items;
    items.emplace_back("Local", "home.png", MenuItem::Position::Top, -1);
#ifdef __SWITCH__
    items.emplace_back("Usb", "usb.png", MenuItem::Position::Top, -2);
#endif
    items.emplace_back("Saved", "saved.png", MenuItem::Position::Top, MODULE_SAVED);
    items.emplace_back("Playlists", "playlist.png", MenuItem::Position::Top, MODULE_PLAYLISTS);
    for (int i = 1; i <= config->getNetworkCount(); i++) {
        const bool active = !config->getOption(PPLAYConfig::networkOption(i))->getString().empty();
        // name: menu key, label: network name
        MenuItem item("Network " + std::to_string(i), pplay::MenuMainItems::networkIcon(config, i),
                      MenuItem::Position::Top, i, active, "", active);
        item.label = config->networkName(i);
        items.push_back(item);
    }
    MenuItem settings("Settings", "options.png", MenuItem::Position::Top);
    settings.opens = true;
    items.push_back(settings);
    items.emplace_back("Exit", "exit.png", MenuItem::Position::Bottom);
    return items;
}

void Main::renumberNetworks(const std::function<int(int)> &to) {
    std::string last = config->getOption(OPT_LAST_MODULE)->getString();
    if (last.rfind("NETWORK", 0) == 0) {
        int index = to(std::atoi(last.c_str() + 7));
        config->getOption(OPT_LAST_MODULE)->setString(index > 0 ? "NETWORK" + std::to_string(index) : "LOCAL");
    }
    if (currentModuleIndex > 0) {
        int index = to(currentModuleIndex);
        if (index > 0) {
            currentModuleIndex = index;
            pplayIo->setCurrentNetwork(index);
            // its number in the path bar
            filer->refresh();
        } else {
            // its listing gone
            show(MenuType::Local);
        }
    }
}

void Main::createMenus() {
    std::vector<MenuItem> items = moduleItems();
    // the menus float off the screen edges, the same on both sides
    const Vector2f menuScale = getMenuScaling();
    const float inset = 28 * menuScale.y;
    menu_main = new MenuMain(this, {-300 * menuScale.x, inset, 300 * menuScale.x, Main::getSize().y - 2 * inset}, items);
    menu_main->setVisibility(Visibility::Hidden, false);
    menu_main->setLayer(3);
    Main::add(menu_main);

    items.clear();
    items.emplace_back("Playback mode", "pl_mode.png", MenuItem::Position::Top);
    items.emplace_back("Playback queue", "playlist.png", MenuItem::Position::Top);
    items.emplace_back("Audio", "audio.png", MenuItem::Position::Top);
    items.emplace_back("Video", "video.png", MenuItem::Position::Top);
    items.emplace_back("Subtitles", "subtitles.png", MenuItem::Position::Top);
    items.emplace_back("Subtitle appearance", "subtitles.png", MenuItem::Position::Top);
    items.emplace_back("Volume normalization", "normalize.png", MenuItem::Position::Top);
    items.emplace_back("Visualization", "visualizer.png", MenuItem::Position::Top);
#ifdef PPLAY_HW_DECODING
    items.emplace_back("Decoder", "gpu.png", MenuItem::Position::Top);
#endif
    items.emplace_back("Video quality", "quality.png", MenuItem::Position::Top);
    items.emplace_back("Speed", "speed.png", MenuItem::Position::Top);
#ifdef __SWITCH__
    items.emplace_back("Screen brightness", "brightness.png", MenuItem::Position::Top);
#endif
    items.emplace_back("Brightness", "brightness.png", MenuItem::Position::Top);
    items.emplace_back("Progress line", "progress_line.png", MenuItem::Position::Top);
    items.emplace_back("Sleep timer", "awake.png", MenuItem::Position::Top);
    items.emplace_back("Information", "info.png", MenuItem::Position::Top);
    items.emplace_back("Settings", "options.png", MenuItem::Position::Top);
    items.emplace_back("Stop", "stop.png", MenuItem::Position::Bottom);
    menu_video = new MenuVideo(this, {Main::getSize().x, inset, 420 * menuScale.x, Main::getSize().y - 2 * inset},
                               items);
    menu_video->setVisibility(Visibility::Hidden, false);
    menu_video->setLayer(3);
    Main::add(menu_video);
}

void Main::createMessageDialog() {
    const Vector2f screen = Main::getSize();
    messageDialog = new MessageDialog(this,
        {0.0f, 0.0f, screen.x * 0.84f, screen.y * 0.84f});
    Main::add(messageDialog);
}

void Main::createTextEntryDialog() {
    const Vector2f screen = Main::getSize();
    textEntryDialog = new TextEntryDialog(this,
        {0.0f, 0.0f, screen.x * 0.84f, screen.y * 0.84f});
    Main::add(textEntryDialog);
}

void Main::retranslate() {
    for (auto *menu: Menu::all()) {
        menu->retranslate();
    }
    if (menu_main != nullptr) {
        menu_main->reloadModules();
    }
    filer->refresh();
}

void Main::setLanguage(const std::string &code) {
    pplay::I18n::load(code);
    pplay::Utility::log(pplay::Utility::LogLevel::Info, "Main: language " + pplay::I18n::current());
    retranslate();
}

// TS Silo: a token got with the user and password written next to them
void Main::keepSiloTokens() {
    bool changed = false;
    for (auto &token: pplay::TorrServe::takeTokens()) {
        for (int i = 1; i <= config->getNetworkCount(); i++) {
            std::string url =
                    pplay::Paths::ensureTrailingSlash(config->getOption(PPLAYConfig::networkOption(i))->getString());
            if (pplay::Io::parseNetworkType(config->getOption(PPLAYConfig::networkTypeOption(i))->getString())
                        == pplay::Io::NetworkType::TorrServeSilo
                && c2d::Utility::toLower(url) == c2d::Utility::toLower(token.root)
                && config->getOption(PPLAYConfig::networkUserOption(i))->getString() == token.user
                && config->getOption(PPLAYConfig::networkPasswordOption(i))->getString() == token.password) {
                config->getOption(PPLAYConfig::networkTokenOption(i))->setString(token.token);
                changed = true;
                pplay::Utility::log(pplay::Utility::LogLevel::Info,
                                    "Main: network " + std::to_string(i) + ": Silo token kept");
            }
        }
    }
    if (changed) {
        config->save();
        if (menu_main != nullptr) {
            menu_main->updateNetworks();
        }
    }
}

void Main::applyScales() {
    const float requestedUi = config->getOption(OPT_UI_SCALE)->getFloat();
    const float requestedOsd = config->getOption(OPT_OSD_SCALE)->getFloat();
    const float requestedMenu = config->getOption(OPT_MENU_SCALE)->getFloat();
    scalesPending = scalesPending
                    || std::fabs(requestedUi - uiScaleApplied) > 0.001f
                    || std::fabs(requestedOsd - osdScale) > 0.001f
                    || std::fabs(requestedMenu - menuScale) > 0.001f;
}

void Main::applyScalesNow() {
    const float requestedUi = config->getOption(OPT_UI_SCALE)->getFloat();
    const float requestedOsd = config->getOption(OPT_OSD_SCALE)->getFloat();
    const float requestedMenu = config->getOption(OPT_MENU_SCALE)->getFloat();
    const bool uiChanged = std::fabs(requestedUi - uiScaleApplied) > 0.001f;
    const bool osdChanged = std::fabs(requestedOsd - osdScale) > 0.001f;
    const bool menuChanged = std::fabs(requestedMenu - menuScale) > 0.001f;
    scalesPending = false;
    if (!uiChanged && !osdChanged && !menuChanged) {
        return;
    }

    // Update scale sources before rebuilding any cached geometry.
    uiScaleApplied = requestedUi;
    osdScale = requestedOsd;
    menuScale = requestedMenu;
    scaling = {baseScaling.x * uiScaleApplied, baseScaling.y * uiScaleApplied};

    if (uiChanged) {
        // Keep the current listing and selection; do not re-query the network or
        // discard media details merely because the user changed the interface size.
        Filer *oldFiler = filer;
        const bool filerVisible = oldFiler != nullptr && oldFiler->isVisible();
        if (oldFiler != nullptr) {
            filer = new Filer(this, oldFiler->getPath(), {0, 0, Main::getSize().x, Main::getSize().y});
            filer->copyStateFrom(*oldFiler);
            filer->setLayer(1);
            Main::add(filer);
            delete oldFiler;
            filer->setVisibility(filerVisible ? Visibility::Visible : Visibility::Hidden, false);
        }

        statusBox->applyScale();
        statusBar->applyScale();
        player->applyUiScale();

        const bool logVisible = logView != nullptr && logView->isVisible();
        if (logView != nullptr) {
            delete logView;
        }
        logView = new LogView(this);
        logView->setLayer(4);
        Main::add(logView);
        if (logVisible) {
            logView->show();
        }

    }

    if (osdChanged) {
        player->applyOsdScale();
    }
    if (menuChanged) {
        // Also includes player submenus created for the current file. Menu::applyScale
        // preserves the active pointer capture and selected row.
        const auto menus = Menu::all();
        for (auto *menu: menus) {
            if (menu != nullptr) {
                menu->applyScale();
            }
        }
    }
}

#ifdef __ANDROID__
bool Main::androidTouchModeEnabled() const {
    return pplay::touchModeEnabled(config->getOption(OPT_ANDROID_TOUCH_MODE)->getInteger(),
                                   androidTouchDetected);
}
#endif

#ifdef __ANDROID__
bool Main::androidGlobalMarginsActive() const {
    return androidGlobalMarginsApplied;
}
#endif

void Main::applyConfig() {
#ifdef __LINUX__
    pplay::InputMap::setLinuxMouseTouchEmulation(
            config->getOption(OPT_LINUX_MOUSE_TOUCH_EMULATION)->getInteger() != 0);
#endif
    pplay::Utility::setLogLevel((pplay::Utility::LogLevel) config->getOption(OPT_LOG_LEVEL)->getInteger());
    int codePage = config->getOption(OPT_TEXT_ENCODING)->getInteger();
    if (codePage != encoding::g_preferred) {
        encoding::setPreferred(codePage);
        filer->refresh();
    }
    pplay::Utility::setAccentColor(config->getOption(OPT_ACCENT_COLOR)->getString());
    player->applyConfig();
    pplay::Saved::configChanged();
    // a user, a password or the certificates check changed: the networks asked again now
    std::string access;
    for (int i = 1; i <= config->getNetworkCount(); i++) {
        access += "\n" + config->getOption(PPLAYConfig::networkUserOption(i))->getString() + "\n"
                  + config->getOption(PPLAYConfig::networkPasswordOption(i))->getString() + "\n"
                  + config->getOption(PPLAYConfig::networkTokenOption(i))->getString() + "\n"
                  + config->getOption(PPLAYConfig::networkTlsOption(i))->getString();
    }
    static std::string appliedAccess;
    static bool accessApplied = false;
    if (accessApplied && access != appliedAccess) {
        pplay::TorrServe::forgetFailures();
#ifdef PPLAY_ENABLE_P2PLAY
        pplay::P2Play::forgetFailures();
#endif
        if (filer != nullptr) {
            filer->refresh();
        }
    }
    appliedAccess = access;
    accessApplied = true;
    // (a file edited: added, removed)
    if (menu_main != nullptr) {
        menu_main->updateNetworks();
    }
    static int hidden = -1;
    int showHidden = config->getOption(OPT_SHOW_HIDDEN)->getInteger()
                     + 2 * config->getOption(OPT_SHOW_ALL_FILES)->getInteger();
    if (hidden >= 0 && showHidden != hidden && filer != nullptr) {
        MediaFile selected = filer->getSelection();
        filer->getDir(filer->getPath());
        filer->selectByPath(selected.path);
    }
    hidden = showHidden;
    if (filer != nullptr && !player->isFullscreen()
        && ((currentModuleIndex == -1 && config->getOption(OPT_SHOW_LOCAL)->getInteger() == 0)
            || (currentModuleIndex == 0 && config->getOption(OPT_SHOW_LOCAL)->getInteger() != 0))) {
        show(MenuType::Local);
    }
    applyScales();
#ifdef __ANDROID__
    if (filer != nullptr) filer->applySafeInsets();
    if (statusBox != nullptr) statusBox->applyScale();
    if (statusBar != nullptr) statusBar->applyScale();
#endif
    if (pplay::I18n::current() != c2d::Utility::toLower(config->getOption(OPT_LANGUAGE)->getString())) {
        setLanguage(config->getOption(OPT_LANGUAGE)->getString());
    } else {
        retranslate();
    }
}

Main::~Main() {
    // Renderer deletes IO before C2DObject destroys its children. In particular
    // mpv and the probe must be gone before their IO/config and the GL context.
    pplay::Utility::shutdownStage("Main destructor: player");
    delete player;
    player = nullptr;
    pplay::Utility::shutdownStage("Main destructor: filer/probe");
    delete filer;
    filer = nullptr;
    while (!getChilds().empty()) {
        delete getChilds().back();
    }
    pplay::Utility::shutdownStage("Main destructor: config/font; next Renderer/IO");
    delete config;
    delete timer;
    delete font;
}

bool Main::onInput(c2d::Input::Player *players) {
    // Close requests have priority over dialogs, menus and the fullscreen player.
    if (pplay::InputMap::takeQuitRequested()) {
        quit();
        return true;
    }
    // Keyboard/controller actions and explicit pointer-context gestures are
    // queued by InputMap and injected into the shared player stream.
    players[0].buttons |= pplay::InputMap::takePending();
    if (players[0].buttons & pplay::InputMap::PointerWheel) {
        Vector2f wheelPosition;
        int vertical = 0, horizontal = 0;
        if (pplay::InputMap::takePointerWheel(&wheelPosition, &vertical, &horizontal)) {
            wheelPosition = pplay::DesktopWindow::mapPointer(wheelPosition);
#ifdef __ANDROID__
            if (androidGlobalMarginsApplied) {
                wheelPosition.x = pplay::SafeArea::toLogicalX(
                    wheelPosition.x, {horizontalInsets.x, getSize().x});
            }
#endif
            bool handled = false;
            if (Dialog::anyVisible()) {
                handled = Dialog::routeWheel(wheelPosition, vertical, horizontal);
            } else {
                const bool overMenu = Menu::pointerOverVisibleMenu(wheelPosition);
                handled = Menu::routeWheel(wheelPosition, vertical, horizontal);
                if (!handled && !overMenu && filer != nullptr)
                    handled = filer->scrollWheelAt(wheelPosition, vertical, horizontal);
            }
            players[0].buttons &= ~pplay::InputMap::PointerWheel;
            if (!handled) {
                if (vertical != 0)
                    players[0].buttons |= vertical > 0 ? Input::Up : Input::Down;
                if (horizontal != 0)
                    players[0].buttons |= horizontal > 0 ? Input::Right : Input::Left;
            }
        }
    }
    if (players[0].buttons & pplay::InputMap::PointerContext) {
        pplay::InputMap::takePointerContext(&players[0].touch);
    }
    if (players[0].buttons & (Input::Touch | pplay::InputMap::PointerUp |
                              pplay::InputMap::PointerContext)) {
        players[0].touch = pplay::DesktopWindow::mapPointer(players[0].touch);
#ifdef __ANDROID__
        if (androidGlobalMarginsApplied) {
            players[0].touch.x = pplay::SafeArea::toLogicalX(
                    players[0].touch.x,
                    {horizontalInsets.x, getSize().x});
        }
#endif
        if (pplay::InputMap::takePointerDown()) {
            players[0].buttons |= pplay::InputMap::PointerDown;
        }
    }
    // A held confirm that already opened a long-press context menu must not
    // leak into that dialog and activate its initial selection.
    if (filer != nullptr && filer->isSelectionPressConsumed()) {
        players[0].buttons &= ~Input::A;
    }
    // (a press handled: not given again as missed)
    pplay::InputMap::noteSeen(players[0].buttons);
    // the black screen: any key brings the interface back, nothing else
    if (blackout->isVisible()) {
        unsigned int pressed = players[0].buttons;
        if (pressed != 0 && pressed != Input::Button::Delay) {
            blackout->setVisibility(Visibility::Hidden);
            idleClock.restart();
            sleepAsked = false;
        }
        return true;
    }

    if (waitOverlay != nullptr && waitOverlay->isVisible()) {
        // A synchronous catalog request is in flight; keep all controls blocked.
        return false;
    }

    unsigned int keys = players[0].buttons;
    const bool pendingMenuSelection = Menu::hasActiveSelectionPress();
    if (!pplay::KeyActivation::shouldDispatch(
            pendingMenuSelection, keys, Input::Button::Delay)) {
        return true;
    }
    // A short press completes on release, when the button mask is zero. Dispatch
    // that frame or the active gesture would keep consuming later navigation keys.
    if (keys == 0 || keys == Input::Button::Delay) {
        if (pendingMenuSelection) Menu::routeInput(players);
        return true;
    }
    idleClock.restart();
    pplay::Utility::log(pplay::Utility::LogLevel::Debug,
                        "Main::onInput keys=" + pplay::Utility::getKeysString(keys) + pplay::InputMap::toString(keys));

    // media keys: the player, whatever is shown
    if (keys & pplay::InputMap::Media) {
        player->onMediaKeys(keys);
        return true;
    }

    // Modal dialogs are routed before non-modal overlays such as LogView.
    if (Dialog::routeInput(players)) {
        return true;
    }

    if (logView->isVisible()) {
        return logView->onInput(players);
    }

    if (keys & Input::Quit) {
        if (player->isFullscreen()) {
            player->setFullscreen(false);
            filer->setVisibility(Visibility::Visible, true);
        } else {
            quit();
        }
    }

    // Menus are siblings of the player/filer. Route to the visible topmost menu first:
    // otherwise the paused player's OSD can consume the first pointer event.
    if (Menu::routeInput(players)) {
        return true;
    }

    return Renderer::onInput(players);
}

void Main::onUpdate() {
    if (pplay::InputMap::takeQuitRequested()) quit();
    unsigned int keys = getInput()->getButtons();
    if (keys != Input::Delay && keys != oldKeys) {
        oldKeys = keys;
        timer->restart();
    }
    int heldMs = oldKeys ? (int) timer->getElapsedTime().asMilliseconds() : 0;
    const bool filerNavigation = filer != nullptr && filer->isVisible()
                                 && !player->isFullscreen() && !menu_main->isMenuVisible()
                                 && (!filer->isDetailsFocused() || filer->isBreadcrumbFocused());
    pplay::InputMap::setFilerNavigation(filerNavigation);
    // Keep pointer motion live; the usual key repeat would otherwise suppress swipes.
    const bool selectionPressPending = filer != nullptr && filer->isSelectionPressActive();
    getInput()->setRepeatDelay(
        pplay::InputMap::isPointerDown() || selectionPressPending
            ? 0 : pplay::InputMap::repeatDelay(heldMs));
    // the keys of this frame: a new press fires at once, a held one after the delay
    bool held = oldKeys != 0 && heldMs >= REPEAT_DELAY / 2;

    player->updateFrame();
#ifdef PPLAY_ENABLE_P2PLAY
    const bool embeddedChanged = pplayIo->updateEmbedded();
    if (startupP2PlayRestorePending) {
        if (embeddedChanged && pplayIo->embeddedReady()) {
            startupP2PlayRestorePending = false;
            show(MenuType::Network, false);
            restoreSession(false);
        }
    } else if (embeddedChanged && currentModuleIndex > 0 &&
               pplay::Io::parseNetworkType(config->getOption(PPLAYConfig::networkTypeOption(currentModuleIndex))->getString()) ==
                       pplay::Io::NetworkType::P2PlayEmbedded) {
        filer->refresh();
    }
#endif

    // the TorrServer marks asked for a while: shown (not over a full screen video), kept while
    // it lasts
    const auto activeNetworkType = currentModuleIndex > 0 &&
        currentModuleIndex <= config->getNetworkCount()
        ? pplay::Io::parseNetworkType(
            config->getOption(PPLAYConfig::networkTypeOption(currentModuleIndex))->getString())
        : pplay::Io::NetworkType::Auto;
    const bool torrServerModuleActive =
        activeNetworkType == pplay::Io::NetworkType::TorrServe ||
        activeNetworkType == pplay::Io::NetworkType::TorrServeSilo;
    if (torrServerModuleActive && pplay::TorrServe::isSyncing() &&
        !(player->isFullscreen() && !player->getMpv()->isStopped())) {
        if (!syncing) {
            syncing = true;
            syncClock.restart();
        } else if (syncClock.getElapsedTime().asSeconds() >= 0.5f) {
            syncClock.restart();
            statusBox->show("Wait", "Syncing with TorrServer");
        }
    } else {
        if (syncing) statusBox->hideIfMessage("Syncing with TorrServer");
        syncing = false;
    }

    bool menu = false;
    for (auto *m: Menu::all()) {
        menu |= m->isVisible();
    }
    menu |= Dialog::anyVisible();
    // the player menus: no shade (brightness set there)
    if (player->isFullscreen()) {
        menu = false;
    }
    float dt = std::min(0.1f, dimClock.restart().asSeconds());
    dimAlpha += ((menu ? 110.0f : 0.0f) - dimAlpha) * std::min(1.0f, dt * 12);
    dim->setFillColor(Color(0, 0, 0, (uint8_t) std::lround(dimAlpha)));
    dim->setVisibility(dimAlpha >= 1 ? Visibility::Visible : Visibility::Hidden);

    std::string clockWarning;
    if ((messageDialog == nullptr || !messageDialog->isVisible()) &&
        (textEntryDialog == nullptr || !textEntryDialog->isVisible()) &&
        pplay::NetTime::takeWarning(&clockWarning)) {
        showMessage(pplay::tr("Clock"), clockWarning, pplay::tr("OK"));
    }

    pplay::Saved::update();
    keepSiloTokens();
#ifdef __ANDROID__
    static C2DClock viewClock;
    if (viewClock.getElapsedTime().asMilliseconds() > 500) {
        viewClock.restart();
        std::string name, url = pplay::Platform::takeViewed(&name);
        if (!url.empty()) {
            pplay::Utility::log(pplay::Utility::LogLevel::Info, "Main: opened from another app: " + url);
#ifdef PPLAY_ENABLE_P2PLAY
            if (url.rfind("torrs://", 0) == 0 || url.rfind("magnet:", 0) == 0)
                filer->openP2PlayLink(url, name);
            else if (url.rfind("pplay://network", 0) == 0)
                menu_main->importNetworkLink(url);
            else
                openLink(url, name);
#else
            openLink(url, name);
#endif
        }
        // media session: updated on state change or a seek
        static std::string lastTitle;
        static int lastState = 0;
        static long lastPosition = 0;
        Mpv *mpv = player->getMpv();
        int state = mpv->isStopped() ? 0 : mpv->isPaused() ? 1 : 2;
        std::string title = state == 0 ? "" : player->getFile().name;
        long position = state == 0 ? 0 : (long) (std::max(0.0, mpv->getTime()) * 1000);
        long expected = lastPosition + (lastState == 2 ? 500 : 0);
        if (state != lastState || title != lastTitle || std::labs(position - expected) > 2000) {
            pplay::Platform::mediaState(title, state, position, mpv->getDuration() * 1000);
            lastTitle = title;
            lastState = state;
        }
        lastPosition = position;
    }
    for (std::string command = pplay::Platform::takeMediaCommand(); !command.empty();
         command = pplay::Platform::takeMediaCommand()) {
        Mpv *mpv = player->getMpv();
        if (mpv->isStopped()) {
            continue;
        }
        if (command == "play") {
            player->resume();
        } else if (command == "pause") {
            player->pause();
        } else if (command == "stop") {
            player->stop();
        } else if (command.rfind("seek ", 0) == 0) {
            std::string secs = std::to_string(std::atoll(command.c_str() + 5) / 1000.0);
            const char *args[] = {"seek", secs.c_str(), "absolute", nullptr};
            mpv_command_async(mpv->getHandle(), 0, args);
        }
    }
#endif
    // awake while playing or saving, otherwise until the standby time (0: system timers, -1: never)
    bool playing = player != nullptr && !player->getMpv()->isStopped() && !player->getMpv()->isPaused();
    if (playing) {
        playbackClock.restart();
        hadPlayback = true;
    }
    // An end-of-file sleep is intentional; other short stopped gaps after playback are
    // replacements (mpv may stop before the next file starts).
    bool endSleep = player != nullptr && player->takeEndSleep();
    bool transitioning = player != nullptr && !playing && !endSleep
                         && (player->isLoading()
                             || (hadPlayback && playbackClock.getElapsedTime().asSeconds() < 3.0f));
    if (transitioning) {
        idleClock.restart();
        sleepAsked = false;
        if (sleepCountdown) {
            sleepCountdown = false;
            statusBox->hide();
        }
    }
    bool activePlayback = playing || transitioning;
    // the user elsewhere, or back from the background / a suspend (no frames meanwhile): the
    // idle time starts over
    static C2DClock frameClock;
    if (frameClock.getElapsedTime().asSeconds() > 5 || pplay::Platform::isAway()) {
        idleClock.restart();
        sleepAsked = false;
        if (sleepCountdown) {
            sleepCountdown = false;
            statusBox->hide();
        }
    }
    frameClock.restart();
    float idle = idleClock.getElapsedTime().asSeconds();
    int standby = config->getOption(OPT_STANDBY_TIME)->getInteger();
    int sleepMinutes = config->getOption(OPT_SLEEP_TIMER)->getInteger();
    bool awake = blackout->isVisible() || sleepCountdown
                 || (!sleepAsked && (activePlayback || pplay::Saved::busy() || standby < 0 || (standby > 0 && idle < (float) standby * 60)));
    pplay::Platform::keepAwake(awake, playing);
    if (idle < 1) {
        sleepAsked = false;
        // a key: the countdown cancelled
        if (sleepCountdown) {
            sleepCountdown = false;
            statusBox->hide();
        }
    }
    if (!sleepAsked && (endSleep || (playing && sleepMinutes > 0 && idle >= (float) sleepMinutes * 60))) {
        sleepAsked = true;
        pplay::Utility::log(pplay::Utility::LogLevel::Info, "Main: sleep timer");
        startSleepCountdown();
    } else if (!sleepAsked && !activePlayback && !pplay::Saved::busy() && standby > 0 && idle >= (float) standby * 60) {
        sleepAsked = true;
        pplay::Utility::log(pplay::Utility::LogLevel::Info, "Main: standby time");
        startSleepCountdown();
    }
    // the countdown before it (a key cancels it)
    if (sleepCountdown) {
        int left = SleepCountdownSecs - (int) countdownClock.getElapsedTime().asSeconds();
        if (left <= 0) {
            sleepCountdown = false;
            statusBox->hide();
            if (player != nullptr && !player->getMpv()->isStopped() && !player->getMpv()->isPaused()) {
                player->pause();
            }
            goToSleep();
        } else if (left != countdownShown) {
            countdownShown = left;
            statusBox->show("Wait", pplay::tr("Standby in") + " " + std::to_string(left) + " " + pplay::tr("s"), true);
        }
    }
    std::string savedType, savedMessage;
    if (pplay::Saved::takeMessage(&savedType, &savedMessage)
        || pplay::Playlists::takeMessage(&savedType, &savedMessage)) {
        statusBox->show(savedType, savedMessage);
    }

    // media keys and other devices
    unsigned int other = pplay::InputMap::update();
    unsigned int pending = pplay::InputMap::takePending() | other | pplay::InputMap::takeMissed();
    // Unlike Renderer::onUpdate(), this path must also dispatch zero-button frames
    // while a menu waits for OK/Enter release. The renderer only forwards non-zero
    // button states, so relying on it leaves Menu::selectionPress active forever.
    const bool pendingMenuSelection = Menu::hasActiveSelectionPress();
    if (pplay::KeyActivation::shouldDispatch(
            pendingMenuSelection, pending, Input::Button::Delay)) {
        Input::Player *players = getInput()->getPlayers();
        unsigned int saved = players[0].buttons;
        players[0].buttons = pending;
        pplay::InputMap::setRepeat(other != 0 && pplay::InputMap::updateRepeated());
        onInput(players);
        players[0].buttons = saved;
    }

    pplay::InputMap::setRepeat(held);
    pplay::DesktopWindow::update(this);
    // Input callbacks have returned by this point; rebuilding menus/filer is safe.
    if (scalesPending) {
        applyScalesNow();
    }
    Renderer::onUpdate();

    // SDL touch events are not exposed as mouse coordinates by every platform driver.
    // Feed their coordinates through the same Input::Touch path used by the UI.
    Input::Player *pointerPlayers = getInput()->getPlayers();
    const bool pointerStarted = pplay::InputMap::takePointerDown();
    if (pointerStarted || pplay::InputMap::isPointerDown()) {
        unsigned int savedButtons = pointerPlayers[0].buttons;
        Vector2f savedTouch = pointerPlayers[0].touch;
        pointerPlayers[0].buttons = Input::Touch
                                    | (pointerStarted ? static_cast<unsigned int>(pplay::InputMap::PointerDown) : 0u);
        pointerPlayers[0].touch = pplay::InputMap::pointerPosition();
        onInput(pointerPlayers);
        pointerPlayers[0].buttons = savedButtons;
        pointerPlayers[0].touch = savedTouch;
    }

    Vector2f releasedAt;
    if (pplay::InputMap::takePointerUp(&releasedAt)) {
        unsigned int savedButtons = pointerPlayers[0].buttons;
        Vector2f savedTouch = pointerPlayers[0].touch;
        pointerPlayers[0].buttons = Input::Touch;
        // Let Main::onInput perform the single platform coordinate transform.
        pointerPlayers[0].touch = releasedAt;
        onInput(pointerPlayers);
        pointerPlayers[0].buttons = pplay::InputMap::PointerUp;
        pointerPlayers[0].touch = releasedAt;
        onInput(pointerPlayers);
        pointerPlayers[0].buttons = savedButtons;
        pointerPlayers[0].touch = savedTouch;
    }

    player->processDeferredMenus();
}

bool Main::isExiting() {
    return exit;
}

bool Main::isRunning() {
    return running;
}

void Main::setRunningStop() {
    running = false;
}

void Main::quit() {
    // once (an exit request after the menu one)
    if (exit) {
        return;
    }
    pplay::Utility::shutdownStage("Main::quit: save location/session", true);
    // USB stays mounted until playback and background IO have stopped.
    pplay::Utility::shutdownStage("Main::quit: syncLastLocation");
    syncLastLocation();
    // the playing file reopened at the next start (paused)
    pplay::Utility::shutdownStage("Main::quit: keepSession");
    keepSession();
    pplay::Utility::shutdownStage("Main::quit: config->save");
    config->save();
    exit = true;
    pplay::Utility::shutdownStage("Main::quit: request player stop");
    if (player->getMpv()->isStopped()) {
        running = false;
    } else {
        player->stop();
    }
}

void Main::setCurrentModuleIndex(int index) {
    currentModuleIndex = index;
    pplayIo->setCurrentNetwork(index > 0 ? index : 0);
}

int Main::getcurrentModuleIndex() {
    return currentModuleIndex;
}

Player *Main::getPlayer() {
    return player;
}

Filer *Main::getFiler() {
    return filer;
}

MenuMain *Main::getMenuMain() {
    return menu_main;
}

MenuVideo *Main::getMenuVideo() {
    return menu_video;
}

PPLAYConfig *Main::getConfig() {
    return config;
}

c2d::Font *Main::getFont() {
    return font;
}

void Main::pumpModal(Dialog *dialog, const std::function<bool()> &completed) {
    if (dialog == nullptr || !completed) return;
    getInput()->clear(0);
    pplay::InputMap::takePending();

    // All synchronous dialogs share Main input routing, pointer transforms and rendering.
    while (!completed()) {
        if (exit) break;
        Input::Player *players = getInput()->update();
        if (players == nullptr) break;
        unsigned int keys = players[0].buttons;
        if (keys == Input::Button::Delay) keys = 0;
        keys |= pplay::InputMap::update() | pplay::InputMap::takePending();
        pplay::InputMap::noteSeen(keys);
        keys |= pplay::InputMap::takeMissed();
        players[0].buttons = keys;
        onInput(players);
        if (exit) break;

        const bool pointerStarted = pplay::InputMap::takePointerDown();
        if (pointerStarted || pplay::InputMap::isPointerDown()) {
            const unsigned int savedButtons = players[0].buttons;
            const Vector2f savedTouch = players[0].touch;
            players[0].buttons = Input::Touch |
                (pointerStarted ? static_cast<unsigned int>(pplay::InputMap::PointerDown) : 0u);
            players[0].touch = pplay::InputMap::pointerPosition();
            onInput(players);
            players[0].buttons = savedButtons;
            players[0].touch = savedTouch;
        }

        Vector2f releasedAt;
        if (pplay::InputMap::takePointerUp(&releasedAt)) {
            const unsigned int savedButtons = players[0].buttons;
            const Vector2f savedTouch = players[0].touch;
            players[0].buttons = Input::Touch;
            players[0].touch = releasedAt;
            onInput(players);
            players[0].buttons = pplay::InputMap::PointerUp;
            players[0].touch = releasedAt;
            onInput(players);
            players[0].buttons = savedButtons;
            players[0].touch = savedTouch;
        }

        dialog->onUpdate();
        flip(true, false);
    }

    getInput()->clear(0);
}

int Main::showMessage(const std::string &title, const std::string &message, const std::string &buttonLeft,
                      const std::string &buttonRight, bool dismissible) {
    const int choices = buttonRight.empty() ? (buttonLeft.empty() ? 0 : 1) : 2;
    if (choices == 0) return MessageBox::LEFT;
    if (messageDialog == nullptr) return MessageBox::CANCEL;

    messageDialog->openMessage(title, message, buttonLeft, buttonRight, dismissible);
    pumpModal(messageDialog, [this]() { return messageDialog->isComplete(); });

    const int result = messageDialog->result();
    messageDialog->close();
    return result < 0 ? MessageBox::CANCEL : result;
}

bool Main::editText(const std::string &title, std::string &text) {
    if (textEntryDialog == nullptr) return false;
    textEntryDialog->openText(title, text);
    pumpModal(textEntryDialog, [this]() { return textEntryDialog->isComplete(); });
    const bool accepted = textEntryDialog->accepted();
    if (accepted) text = textEntryDialog->value();
    textEntryDialog->close();
    return accepted;
}

StatusBox *Main::getStatus() {
    return statusBox;
}

void Main::openFile(const std::vector<std::string> &extensions, const std::string &directory,
                    std::function<void(const std::string &)> onSelection,
                    std::function<bool(const std::string &)> includeFile) {
    if (openFileDialog != nullptr) {
        openFileDialog->open(directory, extensions, std::move(onSelection), std::move(includeFile));
    }
}

void Main::showWaitOverlay(const std::string &message) {
    if (waitOverlay == nullptr) return;
    waitOverlay->show(message);
    waitOverlay->onUpdate();
    // Present the blocking surface before the synchronous network operation starts.
    flip();
}

void Main::hideWaitOverlay() {
    if (waitOverlay != nullptr) waitOverlay->hide();
}

Vector2f Main::getScaling() {
    return scaling;
}

unsigned int Main::getFontSize(FontSize fontSize) {
    return (unsigned int) ((float) fontSize * scaling.y);
}

StatusBar *Main::getStatusBar() {
    return statusBar;
}

LogView *Main::getLogView() {
    return logView;
}

// platform, data directory, configuration and language before the ui (Android: SDL_main, the
// arguments needed then)
int main(int argc, char *argv[]) {
    (void) argc;
    (void) argv;
    if (!pplay::Platform::init()) {
        return 0;
    }

    auto *io = new pplay::Io();
    io->create(io->getDataPath());
    pplay::Utility::setDataPath(io->getDataPath());
#ifdef __LINUX__
    pplay::CrashLog::install();
#elif defined(__PS5__) || defined(__SWITCH__) || defined(__ANDROID__)
    pplay::CrashLog::install(io->getDataPath() + "crash.log");
#endif
#if defined(__PS4__) || defined(__SWITCH__) || defined(__LINUX__) || defined(__ANDROID__)
    // romfs (skin, mpv, lang...) -> data directory
    io->syncRomFs();
#endif

    auto *config = new PPLAYConfig(io);
    io->setConfig(config);
    pplay::Utility::setLogLevel((pplay::Utility::LogLevel) config->getOption(OPT_LOG_LEVEL)->getInteger());
    encoding::setPreferred(config->getOption(OPT_TEXT_ENCODING)->getInteger());
    pplay::Utility::setLogHeader("pPlay " APP_VERSION_FULL " on " + pplay::Platform::name());
#ifdef APP_SOURCE_COMMIT
    pplay::Utility::log(pplay::Utility::LogLevel::Info,
                        "Source commit: https://github.com/freetushkan/pPlay/commit/" APP_SOURCE_COMMIT);
#endif

    // bundled languages, then the user ones
    pplay::I18n::setSearchPaths({io->getRomFsPath() + "lang", io->getDataPath() + "lang"});
    pplay::I18n::load(config->getOption(OPT_LANGUAGE)->getString());

    c2d::Vector2f size = pplay::Platform::resolution(config);

    auto *main = new Main(size, io, config);
    pplay::Platform::started(main);
    pplay::NetTime::start();

    while (main->isRunning()) {
        if (!pplay::Platform::renderPaused()) {
            main->flip();
        }
        pplay::Platform::frameDone(main);
    }

    pplay::Utility::shutdownStage("Main loop stopped: NetTime::stop");
    pplay::NetTime::stop();
    pplay::Utility::shutdownStage("Saved::stop");
    pplay::Saved::stop();
    pplay::Utility::shutdownStage("Playlists::stop");
    pplay::Playlists::stop();
    pplay::Utility::shutdownStage("FolderMarks::stop");
    pplay::FolderMarks::stop();
    pplay::Utility::shutdownStage("Delete Main");
    delete (main);

    pplay::Utility::shutdownStage("Platform::exit");
    pplay::Platform::exit();
    pplay::Utility::shutdownStage("main returned");

    return 0;
}
