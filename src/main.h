//
// Created by cpasjuste on 02/10/18.
//

#ifndef PPLAY_MAIN_H
#define PPLAY_MAIN_H

#include <functional>
#include "cross2d/c2d.h"
#include "filer.h"
#include "player.h"
#include "pplay_config.h"
#include "menu.h"
#include "menu_main.h"
#include "menu_video.h"
#include "status_box.h"
#include "status_bar.h"
#include "io.h"
#include "usbfs.h"
#include "utility.h"
#include "i18n.h"

#define INPUT_DELAY 500
// the module index of the saved copies (local -1, usb -2, networks 1...)
#define MODULE_SAVED -3
#define MODULE_PLAYLISTS -4
#define BUTTON_HEIGHT 64

#define COLOR_BG Color(20, 22, 24, 255)
#define COLOR_BG_ALPHA Color(20, 22, 24, 128)
#define COLOR_FONT Color(230, 230, 230, 255)
#define COLOR_HIGHLIGHT Color(255, 255, 255, 60)
// filer panels
#define COLOR_SURFACE Color(27, 30, 35, 255)
inline c2d::Color &COLOR_ACCENT = pplay::Utility::getAccentColor();

#define COLOR_BLACK Color(0x000000FF)
#define COLOR_WHITE Color(0xFFFFFFFF)
#define COLOR_CLOUD Color(0xDFE6E9FF)
#define COLOR_GRAY Color(0x95A5A6FF)
#define COLOR_GRAY_LIGHT Color(0xD2D7D9FF)
#define COLOR_GRAY_DARK Color(0x34495EFF)
#define COLOR_BLUE Color(0x54A0FFFF)
#define COLOR_BLUE_LIGHT Color(0x81ECECFF)
#define COLOR_PURPLE Color(0xA29BFEFF)
#define COLOR_PURPLE_LIGHT Color(0xD6D1FFFF)
#define COLOR_GREEN Color(0x26DE81FF)
#define COLOR_GREEN_LIGHT Color(0x7BED9FFF)
#define COLOR_ORANGE Color(0xFA8231FF)
#define COLOR_ORANGE_LIGHT Color(0xFFB142FF)
#define COLOR_RED Color(0xEB4D4BFF)
#define COLOR_VIEWED Color(0x9AA2A8FF)

#ifdef __PS4__
#include "ps4/ps4_compat.h"
#endif

class LogView;
class RoundRect;
class WaitOverlay;
class MessageDialog;
class TextEntryDialog;
class Dialog;
class OpenFileDialog;

class Main : public c2d::C2DRenderer {

public:

    enum class MenuType {
        Local,
        Network,
        Current,
        Saved,
        Playlists,
#ifdef __SWITCH__
        Usb
#endif
    };

    enum class FontSize {
        XS = 14,
        Small = 16,
        Medium = 18,
        Large = 20,
        Big = 22,
        Bigger = 24,
        XL = 36
    };

    Main(const c2d::Vector2f &size, pplay::Io *io, PPLAYConfig *config);

    ~Main() override;

    void show(MenuType type, bool showWaitOverlay = true);

    // the module of the last session
    void showLast(bool showWaitOverlay = true);

    void setCurrentModuleIndex(int index);

    // the main menu items: the modules, the networks, the settings
    std::vector<MenuItem> moduleItems();

    // the networks numbered again (old index -> new one, 0: removed): the current one, the last one
    void renumberNetworks(const std::function<int(int)> &to);

    int getcurrentModuleIndex();

    bool isExiting();

    bool isRunning();

    void setRunningStop();
    void syncLastLocation();

    MenuMain *getMenuMain();

    MenuVideo *getMenuVideo();

    Player *getPlayer();

    Filer *getFiler();

    PPLAYConfig *getConfig();

    c2d::Font *getFont() override;

    int showMessage(const std::string &title, const std::string &message, const std::string &buttonLeft,
                    const std::string &buttonRight = "", bool dismissible = true);

    // Shared single-line text dialog. False means the user cancelled the edit.
    bool editText(const std::string &title, std::string &text);

    void openFile(const std::vector<std::string> &extensions, const std::string &directory,
                  std::function<void(const std::string &)> onSelection,
                  std::function<bool(const std::string &)> includeFile = {});

    StatusBox *getStatus();

    void showWaitOverlay(const std::string &message);
    void hideWaitOverlay();

    StatusBar *getStatusBar();

    LogView *getLogView();

    c2d::Vector2f getScaling();

    // Full drawable reference size is preserved when the Android UI uses a narrower
    // horizontal layout rectangle. Insets are logical UI units, not drawable pixels.
    c2d::Vector2f getBaseSize() const { return baseSize; }
    c2d::Vector2f getHorizontalInsets() const { return horizontalInsets; }

    // Menu density is independent from the main screen and player OSD.
    c2d::Vector2f getMenuScaling() const { return {baseScaling.x * menuScale, baseScaling.y * menuScale}; }
    c2d::Vector2f getOsdScaling() const { return {baseScaling.x * osdScale, baseScaling.y * osdScale}; }
    c2d::Vector2f getMenuScaled(float x, float y) const {
        const auto scale = getMenuScaling();
        return {x * scale.x, y * scale.y};
    }

    c2d::Vector2f getScaled(const c2d::Vector2f &v) { return {v.x * scaling.x, v.y * scaling.y}; }

    c2d::Vector2f getScaled(float x, float y) { return {x * scaling.x, y * scaling.y}; }

    c2d::FloatRect getScaled(const c2d::FloatRect &rect) {
        return {rect.left * scaling.x, rect.top * scaling.y, rect.width * scaling.x, rect.height * scaling.y};
    }

    unsigned int getFontSize(FontSize fontSize);

    unsigned int getMenuFontSize(FontSize fontSize) const {
        return (unsigned int) ((float) fontSize * baseScaling.y * menuScale);
    }
    unsigned int getOsdFontSize(FontSize fontSize) const {
        return (unsigned int) ((float) fontSize * baseScaling.y * osdScale);
    }

    // Configuration values can change during pointer drags. Geometry changes are
    // applied at the next frame boundary, after the active input handler has returned.
    void applyConfig();
#ifdef __ANDROID__
    bool androidTouchModeEnabled() const;
    bool androidGlobalMarginsActive() const;
#endif
    void applyScales();

    // TS Silo: a token got with the user and password kept in the settings
    void keepSiloTokens();

    void setLanguage(const std::string &code);

    void quit();

    // quit for rest mode (PS5), as any exit: the playing file reopened at the next start
    void closeForRest();

    // closed for the rest mode (the session marked)
    bool resting = false;

private:

#ifdef PPLAY_ENABLE_P2PLAY
    // A built-in P2Play module selected at startup is restored after its worker is ready.
    bool startupP2PlayRestorePending = false;
#endif

    // the sleep timer (PS5) ran out, until a key
    bool sleepAsked = false;

    // since the last key (stay awake)
    c2d::C2DClock idleClock;
    // Ignore brief stopped/paused states while mpv switches between files.
    c2d::C2DClock playbackClock;
    bool hadPlayback = false;


    // the playing file (fullscreen or not) for the next start
    void keepSession();

    // the session kept at the exit, once
    void restoreSession(bool showWaitOverlay = true);

    // standby (Android: screen off)
    void goToSleep();

    void startSleepCountdown();

    // a link from another app: a known TorrServer one opened in its network, else played as is
    void openLink(const std::string &url, const std::string &name);

    // the network of a path, -1 local
    int moduleOf(const std::string &path);

    bool onInput(c2d::Input::Player *players) override;

    void onUpdate() override;

    void createFont();

    void createMenus();

    void createMessageDialog();
    void createTextEntryDialog();
    void pumpModal(Dialog *dialog, const std::function<bool()> &completed);

    void applyScalesNow();

    void retranslate();

    pplay::Io *pplayIo;
    c2d::Font *font;
    c2d::Clock *timer;
    MessageDialog *messageDialog = nullptr;
    TextEntryDialog *textEntryDialog = nullptr;
    c2d::RectangleShape *dim = nullptr;
    float dimAlpha = 0;
    c2d::C2DClock dimClock;
    // the TorrServer marks sync shown in the status
    bool syncing = false;
    c2d::C2DClock syncClock;
    StatusBox *statusBox;
    WaitOverlay *waitOverlay = nullptr;
    OpenFileDialog *openFileDialog = nullptr;
    PPLAYConfig *config = nullptr;
    Filer *filer = nullptr;
    StatusBar *statusBar = nullptr;
    Player *player = nullptr;
    MenuMain *menu_main = nullptr;
    MenuVideo *menu_video = nullptr;
    LogView *logView = nullptr;
    unsigned int oldKeys = 0;
    c2d::Vector2f baseSize = {1920, 1080};
    c2d::Vector2f horizontalInsets = {0, 0}; // left, right in Main logical units
    c2d::Vector2f scaling = {1, 1};
    c2d::Vector2f baseScaling = {1, 1};
    float uiScaleApplied = 1.0f;
    bool scalesPending = false;
    float osdScale = 1.0f;
    float menuScale = 1.0f;
#ifdef __ANDROID__
    bool androidTouchDetected = false;
    bool androidGlobalMarginsApplied = false;
#endif

    bool exit = false;
    bool running = true;
    int currentModuleIndex = 1;
    c2d::RectangleShape *blackout = nullptr;
    static constexpr int SleepCountdownSecs = 60;
    bool sleepCountdown = false;
    int countdownShown = -1;
    c2d::C2DClock countdownClock;
};

#endif //PPLAY_MAIN_H
