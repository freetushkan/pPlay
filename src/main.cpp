//
// Created by cpasjuste on 02/10/18.
//

#include <algorithm>
#include <array>
#include <cmath>

#include "main.h"
#include "wait_overlay.h"
#include "round_rect.h"
#include "log_view.h"
#include "encodings.h"
#include "poster_cache.h"
#include "saved.h"
#include "folder_marks.h"
#include "torrserve.h"
#include "p2play.h"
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

    // Keep the rendering reference scale separate from the optional touch-size multiplier.
    baseScaling = {Main::getSize().x / 1280.0f, Main::getSize().y / 720.0f};
#ifdef __ANDROID__
    if (config->needsDpiScale()) {
        const float dpiScale = Platform::interfaceScale();
        config->getOption(OPT_UI_SCALE)->setFloat(dpiScale);
        config->getOption(OPT_OSD_SCALE)->setFloat(dpiScale);
        // Keep the menu density in step with the interface while respecting its
        // existing 0.8..1.5 range.
        config->getOption(OPT_MENU_SCALE)->setFloat(std::max(0.8f, std::min(1.5f, dpiScale)));
        config->save();
    }
#endif
    uiScaleApplied = config->getOption(OPT_UI_SCALE)->getFloat();
    osdScale = config->getOption(OPT_OSD_SCALE)->getFloat();
    menuScale = config->getOption(OPT_MENU_SCALE)->getFloat();
    scaling = {baseScaling.x * uiScaleApplied, baseScaling.y * uiScaleApplied};
    pplay::Utility::log(pplay::Utility::LogLevel::Info, "Main: resolution " + std::to_string((int) Main::getSize().x)
                                                                + "x" + std::to_string((int) Main::getSize().y));

    Main::getInput()->setRepeatDelay(INPUT_DELAY);
    pplay::InputMap::setup(Main::getInput());
    timer = new C2DClock();

    createFont();

    statusBox = new StatusBox(this);
    statusBox->setOrigin(Origin::BottomLeft);
    statusBox->setLayer(10);
    Main::add(statusBox);

    blackout = new RectangleShape(getSize());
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
    dim = new RectangleShape(Main::getSize());
    dim->setFillColor(Color::Transparent);
    dim->setLayer(3);
    Main::add(dim);

    createMenus();

    // over the menus
    logView = new LogView(this);
    logView->setLayer(4);
    Main::add(logView);

    createMessageBox();

    waitOverlay = new WaitOverlay(this);
    Main::add(waitOverlay);

    pplay::Utility::log(pplay::Utility::LogLevel::Debug, "Main: ui created");

    showLast();
    restoreSession();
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

void Main::createMessageBox() {
    const Vector2f screen = Main::getSize();
    const float w = std::min(screen.x * 0.72f, 760.0f * scaling.x);
    const float h = screen.y * 0.5f;
    const Vector2f center(screen.x / 2.0f, screen.y / 2.0f);

    // All modal messages share one rounded surface and rounded action controls.
    // Keep the visual layers below MessageBox so the existing text, focus and
    // input handling remain the single source of truth.
    messageFrame = new RoundRect({w + 4.0f * scaling.y, h + 4.0f * scaling.y},
                                 18.0f * scaling.y);
    messageFrame->setOrigin(Origin::Center);
    messageFrame->setPosition(center);
    messageFrame->setFillColor(Color::Transparent);
    messageFrame->setLayer(9997);
    messageFrame->setVisibility(Visibility::Hidden, false);
    Main::add(messageFrame);

    messageSurface = new RoundRect({w, h}, 16.0f * scaling.y);
    messageSurface->setOrigin(Origin::Center);
    messageSurface->setPosition(center);
    messageSurface->setFillColor(COLOR_SURFACE);
    messageSurface->setLayer(9998);
    messageSurface->setVisibility(Visibility::Hidden, false);
    Main::add(messageSurface);

    for (int i = 0; i < 2; ++i) {
        messageButtonBackground[i] = new RoundRect({1, 1}, 8.0f * scaling.y);
        messageButtonBackground[i]->setFillColor(COLOR_BG);
        messageButtonBackground[i]->setLayer(9999);
        messageButtonBackground[i]->setVisibility(Visibility::Hidden, false);
        Main::add(messageButtonBackground[i]);
    }

    messageBox = new MessageBox({center.x, center.y, w, h}, Main::getInput(), Main::getFont(),
                                (int) getFontSize(Main::FontSize::Medium));
    messageBox->setOrigin(Origin::Center);
    messageBox->setFillColor(Color::Transparent);
    messageBox->setOutlineThickness(0);
    messageBox->setLayer(10000);
    messageBox->getTitleText()->setFillColor(COLOR_FONT);
    messageBox->getTitleText()->setOutlineThickness(0);
    messageBox->getMessageText()->setFillColor(COLOR_FONT);
    messageBox->getMessageText()->setOutlineThickness(0);
    for (int i = 0; i < 2; ++i) {
        messageBox->getButton(i)->setFillColor(Color::Transparent);
        messageBox->getButton(i)->setOutlineThickness(0);
        messageBox->getButton(i)->getText()->setOutlineThickness(0);
    }
    Main::add(messageBox);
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

        // A scale change normally comes from Settings, with the modal dialog hidden.
        if (messageBox != nullptr && !messageBox->isVisible()) {
            delete messageBox;
            messageBox = nullptr;
            for (auto *&background: messageButtonBackground) {
                delete background;
                background = nullptr;
            }
            delete messageSurface;
            messageSurface = nullptr;
            delete messageFrame;
            messageFrame = nullptr;
            createMessageBox();
            messageBox->setVisibility(Visibility::Hidden, false);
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

void Main::applyConfig() {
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
        pplay::P2Play::forgetFailures();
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
    // These margins are independent of the global UI scale and should apply live.
    if (statusBox != nullptr) statusBox->applyScale();
    if (statusBar != nullptr) statusBar->applyScale();
    if (filer != nullptr) filer->applySafeInsets();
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
    // SDL mouse/controller back actions are queued by InputMap's event watcher;
    // inject them into the same player stream used by every visible menu/dialog.
    players[0].buttons |= pplay::InputMap::takePending();
    // Mouse and finger positions enter through the same window-coordinate path.
    // Convert exactly once here; injected pointer updates below stay unmodified.
    if (players[0].buttons & (Input::Touch | pplay::InputMap::PointerUp)) {
        players[0].touch = pplay::DesktopWindow::mapPointer(players[0].touch);
        if (pplay::InputMap::takePointerDown()) {
            players[0].buttons |= pplay::InputMap::PointerDown;
        }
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

    if (messageBox->isVisible()) {
        // don't handle input if message box is visible
        return false;
    }

    unsigned int keys = players[0].buttons;
    if (keys == 0 || keys == Input::Button::Delay) {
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
    unsigned int keys = getInput()->getButtons();
    if (keys != Input::Delay && keys != oldKeys) {
        oldKeys = keys;
        timer->restart();
    }
    int heldMs = oldKeys ? (int) timer->getElapsedTime().asMilliseconds() : 0;
    const bool filerNavigation = filer != nullptr && filer->isVisible()
                                 && !player->isFullscreen() && !menu_main->isMenuVisible()
                                 && !filer->isDetailsFocused();
    pplay::InputMap::setFilerNavigation(filerNavigation);
    // Keep pointer motion live; the usual key repeat would otherwise suppress swipes.
    getInput()->setRepeatDelay(pplay::InputMap::isPointerDown() ? 0 : pplay::InputMap::repeatDelay(heldMs));
    // the keys of this frame: a new press fires at once, a held one after the delay
    bool held = oldKeys != 0 && heldMs >= REPEAT_DELAY / 2;

    messageFrame->setFillColor(COLOR_ACCENT);
    player->updateFrame();
    if (pplayIo->updateEmbedded() && currentModuleIndex > 0 &&
        pplay::Io::parseNetworkType(config->getOption(PPLAYConfig::networkTypeOption(currentModuleIndex))->getString()) ==
                pplay::Io::NetworkType::P2PlayEmbedded) {
        filer->refresh();
    }

    // the TorrServer marks asked for a while: shown (not over a full screen video), kept while
    // it lasts
    if (pplay::TorrServe::isSyncing() && !(player->isFullscreen() && !player->getMpv()->isStopped())) {
        if (!syncing) {
            syncing = true;
            syncClock.restart();
        } else if (syncClock.getElapsedTime().asSeconds() >= 0.5f) {
            syncClock.restart();
            statusBox->show("Wait", "Syncing with TorrServer");
        }
    } else {
        syncing = false;
    }

    bool menu = false;
    for (auto *m: Menu::all()) {
        menu |= m->isVisible();
    }
    // the player menus: no shade (brightness set there)
    if (player->isFullscreen()) {
        menu = false;
    }
    float dt = std::min(0.1f, dimClock.restart().asSeconds());
    dimAlpha += ((menu ? 110.0f : 0.0f) - dimAlpha) * std::min(1.0f, dt * 12);
    dim->setFillColor(Color(0, 0, 0, (uint8_t) std::lround(dimAlpha)));
    dim->setVisibility(dimAlpha >= 1 ? Visibility::Visible : Visibility::Hidden);

    std::string clockWarning;
    if (!messageBox->isVisible() && pplay::NetTime::takeWarning(&clockWarning)) {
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
            if (url.rfind("torrs://", 0) == 0 || url.rfind("magnet:", 0) == 0)
                filer->openP2PlayLink(url, name);
            else if (url.rfind("pplay://network", 0) == 0)
                menu_main->importNetworkLink(url);
            else
                openLink(url, name);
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
    if (pending != 0) {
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
                                    | (pointerStarted ? pplay::InputMap::PointerDown : 0);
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
    syncLastLocation();
    // the playing file reopened at the next start (paused)
    keepSession();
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

int Main::showMessage(const std::string &title, const std::string &message, const std::string &buttonLeft,
                      const std::string &buttonRight) {
    const Vector2f screen = Main::getSize();
    const float width = std::min(screen.x * 0.72f, 760.0f * scaling.x);
    const float margin = std::max(18.0f * scaling.y, 12.0f);
    Text *titleText = messageBox->getTitleText();
    Text *text = messageBox->getMessageText();
    const float fontSize = (float) text->getCharacterSize();
    const bool buttons = !buttonLeft.empty() || !buttonRight.empty();
    const int choices = buttonRight.empty() ? (buttonLeft.empty() ? 0 : 1) : 2;
    const float buttonHeight = buttons ? std::max(48.0f * scaling.y, fontSize * 2.4f) : 0.0f;

    // Measure unconstrained text first, then fit the complete dialog to the display.
    titleText->setString(title);
    titleText->setPosition(margin, margin);
    text->setPosition(margin, margin + titleText->getLocalBounds().height + 16.0f * scaling.y);
    text->setSizeMax(width - margin * 2.0f, 0);
    text->setString(message);
    const float textHeight = message.empty() ? 0.0f
            : text->getLocalBounds().top + text->getLocalBounds().height;
    const float textTop = text->getPosition().y;
    float height = std::max(screen.y / 4.0f,
                            textTop + textHeight + margin + (buttons ? buttonHeight + margin : 0.0f));
    height = std::min(height, screen.y * 0.9f);
    text->setSizeMax(width - margin * 2.0f,
                     std::max(0.0f, height - textTop - margin - (buttons ? buttonHeight + margin : 0.0f)));

    const Vector2f center(screen.x / 2.0f, screen.y / 2.0f);
    messageBox->setSize(width, height);
    messageBox->setOrigin(Origin::Center);
    messageBox->setPosition(center);
    messageFrame->setSize({width + 4.0f * scaling.y, height + 4.0f * scaling.y});
    messageFrame->setOrigin(Origin::Center);
    messageFrame->setPosition(center);
    messageSurface->setSize({width, height});
    messageSurface->setOrigin(Origin::Center);
    messageSurface->setPosition(center);

    messageFrame->setVisibility(Visibility::Visible, false);
    messageSurface->setVisibility(Visibility::Visible, false);
    for (auto *background: messageButtonBackground) {
        background->setVisibility(Visibility::Hidden, false);
    }

    // show() initializes the existing MessageBox text and focus state. We keep its
    // input semantics, but draw the panel and actions with the shared rounded style.
    messageBox->show(title, message, "", "");
    if (choices == 0) {
        return MessageBox::LEFT;
    }

    Button *left = messageBox->getButton(0), *right = messageBox->getButton(1);
    const float buttonWidth = std::min(width * (choices == 1 ? 0.52f : 0.32f),
                                       (choices == 1 ? 300.0f : 260.0f) * scaling.x);
    const float y = height - buttonHeight - margin;
    left->setSize(buttonWidth, buttonHeight);
    left->setText(buttonLeft);
    left->getText()->setPosition(buttonWidth / 2.0f, buttonHeight / 2.0f);
    left->setPosition(choices == 1 ? width / 2.0f : width / 3.0f, y);
    left->setVisibility(Visibility::Visible);
    if (choices == 2) {
        right->setSize(buttonWidth, buttonHeight);
        right->setText(buttonRight);
        right->getText()->setPosition(buttonWidth / 2.0f, buttonHeight / 2.0f);
        right->setPosition(width * 2.0f / 3.0f, y);
        right->setVisibility(Visibility::Visible);
    }

    auto placeBackground = [&](int index) {
        const Button *button = messageBox->getButton(index);
        const Transform localToMain = messageBox->getTransform() * button->getTransform();
        const FloatRect buttonBounds = button->getLocalBounds();
        const std::array<Vector2f, 4> corners = {{
            localToMain.transformPoint({buttonBounds.left, buttonBounds.top}),
            localToMain.transformPoint({buttonBounds.left + buttonBounds.width, buttonBounds.top}),
            localToMain.transformPoint({buttonBounds.left, buttonBounds.top + buttonBounds.height}),
            localToMain.transformPoint({buttonBounds.left + buttonBounds.width, buttonBounds.top + buttonBounds.height})
        }};
        const auto backgroundBounds = pplay::ModalBounds::fromCorners(corners);
        // messageButtonBackground is a sibling of MessageBox under Main. Position it
        // in Main coordinates, not with a nested child's getGlobalBounds() cache.
        messageButtonBackground[index]->setSize({backgroundBounds.width, backgroundBounds.height});
        messageButtonBackground[index]->setPosition(backgroundBounds.left, backgroundBounds.top);
        messageButtonBackground[index]->setVisibility(Visibility::Visible, false);
    };
    placeBackground(0);
    if (choices == 2) {
        placeBackground(1);
    }

    auto paint = [&](int index) {
        for (int i = 0; i < choices; i++) {
            Button *button = messageBox->getButton(i);
            button->setFillColor(Color::Transparent);
            button->setOutlineThickness(0);
            button->getText()->setOutlineThickness(0);
            button->getText()->setFillColor(i == index ? COLOR_FONT : Color(170, 175, 180));
            messageButtonBackground[i]->setFillColor(i == index ? COLOR_ACCENT : Color(48, 52, 58));
        }
    };
    int index = 0, result = -1;
    paint(index);
    getInput()->clear(0);
    pplay::InputMap::takePending();
    // Ignore the touch that opened the dialog until that finger is released.
    bool touchReleased = false;
    while (result < 0) {
        Input::Player *players = getInput()->update();
        unsigned int keys = players[0].buttons;
        if (keys == Input::Button::Delay) {
            keys = 0;
        }
        keys |= pplay::InputMap::update() | pplay::InputMap::takePending();
        pplay::InputMap::noteSeen(keys);
        keys |= pplay::InputMap::takeMissed();
        if (!(keys & Input::Touch)) {
            touchReleased = true;
        }

        // The modal loop is synchronous, so it handles pointer state here rather than
        // relying on the regular renderer input dispatch.
        Vector2f pointerUp;
        const bool pointerClicked = pplay::InputMap::takePointerUp(&pointerUp);
        if (pplay::InputMap::isPointerDown()) {
            const Vector2f pointer = pplay::DesktopWindow::mapPointer(pplay::InputMap::pointerPosition());
            for (int i = 0; i < choices; i++) {
                if (pplay::PointerTransform::fromParent(pointer).child(*messageBox)
                        .child(*messageBox->getButton(i)).contains(*messageBox->getButton(i))) {
                    index = i;
                }
            }
        }
        if (pointerClicked) {
            const Vector2f pointer = pplay::DesktopWindow::mapPointer(pointerUp);
            for (int i = 0; i < choices; i++) {
                if (pplay::PointerTransform::fromParent(pointer).child(*messageBox)
                        .child(*messageBox->getButton(i)).contains(*messageBox->getButton(i))) {
                    index = i;
                    result = i == 1 ? MessageBox::RIGHT : MessageBox::LEFT;
                }
            }
        } else if ((keys & Input::Touch) && touchReleased) {
            touchReleased = false;
            for (int i = 0; i < choices; i++) {
                const Vector2f touch = pplay::DesktopWindow::mapPointer(players[0].touch);
                if (pplay::PointerTransform::fromParent(touch).child(*messageBox)
                        .child(*messageBox->getButton(i)).contains(*messageBox->getButton(i))) {
                    index = i;
                    result = i == 1 ? MessageBox::RIGHT : MessageBox::LEFT;
                }
            }
        } else if (keys & Input::Left) {
            index = std::max(0, index - 1);
        } else if (keys & Input::Right) {
            index = std::min(choices - 1, index + 1);
        } else if (keys & Input::A) {
            result = index == 1 ? MessageBox::RIGHT : MessageBox::LEFT;
        } else if (keys & (Input::B | Input::Quit)) {
            result = MessageBox::CANCEL;
        }
        paint(index);
        c2d_renderer->flip(true, false);
    }
    messageBox->setVisibility(Visibility::Hidden);
    messageFrame->setVisibility(Visibility::Hidden, false);
    messageSurface->setVisibility(Visibility::Hidden, false);
    for (auto *background: messageButtonBackground) {
        background->setVisibility(Visibility::Hidden, false);
    }
    getInput()->clear(0);
    return result;
}

StatusBox *Main::getStatus() {
    return statusBox;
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
