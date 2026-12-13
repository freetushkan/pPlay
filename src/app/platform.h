//
// Platform specific startup and shutdown.
//

#ifndef PPLAY_PLATFORM_H
#define PPLAY_PLATFORM_H

#include <cstddef>
#include <string>
#include "cross2d/c2d.h"

class Main;

class PPLAYConfig;

namespace pplay::Platform {

    // stack size for SDL workers and explicit pthread workers (FFmpeg, covers)
    size_t threadStackSize();

    // first call; false: exit now (already running...)
    bool init();

    // the interface size asked to the renderer
    c2d::Vector2f resolution(PPLAYConfig *config);

    struct InterfaceScales {
        float main = 1.0f;
        float osd = 1.0f;
        float menu = 1.0f;
    };

    // Independent Android scale factors derived from the display density.
    InterfaceScales interfaceScales();

    // Default visibility for Android key hints: visible on TV/non-touch devices.
    bool showAndroidKeyHintsByDefault();
    bool isAndroidTouchDevice();

    // Android battery percentage; -1 when unavailable.
    int batteryLevel();

    // Android display insets converted to Main logical coordinates.
    struct DisplayInsets {
        float left = 0.0f;
        float top = 0.0f;
        float right = 0.0f;
        float bottom = 0.0f;
    };
    DisplayInsets safeDisplayInsets(float uiWidth, float uiHeight);
    // Software keyboard top in Main logical coordinates; -1 hidden, -2 unavailable.
    float softwareKeyboardTop(float uiWidth, float uiHeight);
    c2d::Vector2f safeSideInsets(float uiWidth, float uiHeight, bool includeSystemInsets = true);

    // Open the Android system share sheet with a text payload.
    bool shareText(const std::string &title, const std::string &text);

    // "Switch", "PS4"... with the system version when known
    std::string name();

    // ui created
    void started(Main *main);

    // after each frame
    void frameDone(Main *main);

    // nothing to draw now (PS5: ready for a suspend)
    bool renderPaused();

    // each frame: no automatic sleep (playing, saving files)
    void keepAwake(bool on, bool playing);

    // the console put to sleep now (PS5: rest mode); false if it can't
    bool sleepNow();

    // standby on request (PS5, Switch); else a black screen
    bool hasStandby();

    // the user elsewhere: another app, the system menu over this one (PS4, PS5)
    bool isAway();


    // Android VIEW intent: url ("" if none)
    std::string takeViewed(std::string *name);

    // Android media session
    void mediaState(const std::string &title, int state, long positionMs, long durationMs);

    std::string takeMediaCommand();

    // the screen backlight 0..1 (Switch handheld), -1 if none
    float backlight();

    void setBacklight(float value);

    // after the main loop (does not return on PS4)
    void exit();
}

#endif //PPLAY_PLATFORM_H
