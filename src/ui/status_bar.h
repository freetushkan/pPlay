//
// Created by cpasjuste on 09/01/19.
//

#ifndef PPLAY_STATUSBAR_H
#define PPLAY_STATUSBAR_H

class Main;

class Battery;

class RoundRect;

class StatusBar : public c2d::Rectangle {

public:

    explicit StatusBar(Main *main);

    ~StatusBar() override;

    void onUpdate() override;

    // Recompute cached fonts and geometry after the main UI scale changes.
    void applyScale();

    // faded in / out
    void setVisibility(c2d::Visibility visibility, bool tweenPlay = false) override;

    Battery *battery = nullptr;
    c2d::Text *timeText = nullptr;
    pplay::IconSprite *offline = nullptr;
    c2d::Text *offlineText = nullptr;

    // The global x-coordinate of the chip's left edge, including offline status text.
    float getChipLeft() const { return chipLeft; }

    // the room the offline label takes in its chip
    float getOfflineWidth() const { return offlineWidth; }

private:

    float offlineWidth = 0;
    float chipLeft = 0;
    float safeLeft = 0, safeRight = 0;
#if defined(__SWITCH__) || defined(__ANDROID__)
    bool batteryShown = false;
    bool batteryLayoutInitialized = false;
#endif

    void applyAlpha();
    void updateBatteryLayout();

    Main *main;
    RoundRect *chip = nullptr;
    float alpha = 1, target = 1;
    c2d::C2DClock fadeClock;
#ifdef __PS4__
    c2d::C2DClock tzClock;
#endif
};

#endif //PPLAY_STATUSBAR_H
#include "icon_sprite.h"
