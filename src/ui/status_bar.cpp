//
// Created by cpasjuste on 09/01/19.
//

#include <sstream>
#include <iomanip>
#include <ctime>
#include <cmath>
#include <algorithm>

#include "skin.h"
#include "cross2d/c2d.h"
#include "main.h"
#include "status_bar.h"
#include "offline.h"
#include "utility.h"
#include "i18n.h"
#include "pplay_config.h"
#include "round_rect.h"

#ifdef __SWITCH__
#include <switch.h>
#endif

#include "platform.h"

using namespace c2d;

#if defined(__SWITCH__) || defined(__ANDROID__)
class Battery : public RectangleShape {

public:

    explicit Battery(const FloatRect &rect, const Vector2f &scaling) : RectangleShape({0, 0}) {

        float outline = std::ceil(scaling.x);
        Battery::setFillColor(Color::Transparent);
        Battery::setOutlineColor(COLOR_FONT);
        Battery::setOutlineThickness(outline);
        Battery::setOrigin(Origin::Right);
        Battery::setPosition((rect.width - (8 * scaling.x)) + outline, (rect.height / 2) + outline);
        Battery::setSize(32 * scaling.x, rect.height - (scaling.y * 16));

        maxWidth = Battery::getSize().x - (4 * scaling.x);
        Vector2f size = {maxWidth, Battery::getSize().y - (4 * scaling.y)};
        batteryRect = new RectangleShape(size);
        batteryRect->setFillColor(COLOR_FONT);
        batteryRect->setOrigin(Origin::Right);
        batteryRect->setPosition(Battery::getSize().x - (2 * scaling.x), (Battery::getSize().y + (outline / 2)) / 2);
        Battery::add(batteryRect);

        leftRect = new RectangleShape({scaling.x * 6, rect.height / 3});
        leftRect->setFillColor(COLOR_FONT);
        leftRect->setOrigin(Origin::Right);
        leftRect->setPosition(0, batteryRect->getPosition().y);
        Battery::add(leftRect);
    }

    void onUpdate() override {
        if (!enabled) {
            setVisibility(Visibility::Hidden, false);
            return;
        }

#if defined(__SWITCH__)
        if (!isVisible()) return;
#else
        // Keep polling while the first Android reading is unavailable so the
        // hidden battery glyph can reappear when the system reports a level.
        if (hasReading && !isVisible()) return;
#endif

#ifdef __SWITCH__
        psmGetBatteryChargePercentage(&percent);
#else
        if (!hasAttempt || readingClock.getElapsedTime().asSeconds() >= 30) {
            readingClock.restart();
            hasAttempt = true;
            const int level = pplay::Platform::batteryLevel();
            if (level >= 0) {
                percent = static_cast<unsigned int>(level);
                hasReading = true;
            }
        }
        if (!hasReading) {
            setVisibility(Visibility::Hidden);
            return;
        }
        setVisibility(Visibility::Visible);
#endif
        // ps4: not std::clamp
        if (percent < 1) {
            percent = 1;
        } else if (percent > 100) {
            percent = 100;
        }

        float width = ((float) percent / 100) * maxWidth;
        if (width != batteryRect->getSize().x) {
            batteryRect->setSize(std::max(width, 2.0f), batteryRect->getSize().y);
            if (percent < 15) {
                batteryRect->setFillColor(Color::Red);
            } else if (percent < 30) {
                batteryRect->setFillColor(Color::Orange);
            } else {
                batteryRect->setFillColor(COLOR_FONT);
            }
        }

        RectangleShape::onUpdate();
    }

    void setEnabled(bool value) {
        if (enabled == value) return;
        enabled = value;
        if (!enabled) {
            setVisibility(Visibility::Hidden, false);
            return;
        }
#ifdef __SWITCH__
        setVisibility(Visibility::Visible, false);
#elif defined(__ANDROID__)
        if (hasReading) setVisibility(Visibility::Visible, false);
#endif
    }

    // its fill stays transparent
    void applyScale(const FloatRect &rect, const Vector2f &scaling) {
        const float outline = std::ceil(scaling.x);
        setOutlineThickness(outline);
        setSize(32 * scaling.x, rect.height - scaling.y * 16);
        setPosition((rect.width - 8 * scaling.x) + outline, (rect.height / 2) + outline);
        maxWidth = getSize().x - 4 * scaling.x;
        Vector2f size = {maxWidth, getSize().y - 4 * scaling.y};
        batteryRect->setSize(size);
        batteryRect->setPosition(getSize().x - 2 * scaling.x, (getSize().y + outline / 2) / 2);
        leftRect->setSize(scaling.x * 6, rect.height / 3);
        leftRect->setPosition(0, batteryRect->getPosition().y);
    }

    void fade(uint8_t alpha) {
        setOutlineColor({COLOR_FONT.r, COLOR_FONT.g, COLOR_FONT.b, alpha});
        batteryRect->setAlpha(alpha);
        leftRect->setAlpha(alpha);
    }

    RectangleShape *batteryRect = nullptr;
    RectangleShape *leftRect = nullptr;
    unsigned int percent = 100;
    float maxWidth;
    bool enabled = true;
#if defined(__ANDROID__)
    C2DClock readingClock;
    bool hasReading = false;
    bool hasAttempt = false;
#endif
};
#endif

StatusBar::StatusBar(Main *m) : Rectangle({0, 0, 64, 64}) {
#ifdef __SWITCH__
    psmInitialize();
#endif
    main = m;
    const float sc = m->getScaling().y;
#ifdef __ANDROID__
    const auto safe = m->androidGlobalMarginsActive()
            ? Vector2f{0.0f, 0.0f}
            : pplay::Platform::safeSideInsets(m->getBaseSize().x, m->getBaseSize().y);
    safeLeft = safe.x;
    safeRight = safe.y;
#endif
    StatusBar::setSize(std::max(1.0f, m->getSize().x - safeLeft - safeRight), 32 * sc);
    // Keep the entire top row inside the device's usable rounded-screen area.
    StatusBar::setPosition(safeLeft, 18 * sc);

    // a chip on the right: battery (Switch) and clock
    chip = new RoundRect({10, static_cast<float>(std::round(26 * sc))});
    chip->setOrigin(Origin::Right);
    StatusBar::add(chip);

#if defined(__SWITCH__) || defined(__ANDROID__)
    battery = new Battery(StatusBar::getGlobalBounds(), m->getScaling());
    // as far from the chip edge as the clock from the other one
    battery->setPosition(battery->getPosition().x - 30 * m->getScaling().x, battery->getPosition().y);
    StatusBar::add(battery);
#endif

    timeText = new Text("12:00", m->getFontSize(Main::FontSize::Big), m->getFont());
    timeText->setOrigin(Origin::Right);
#ifdef __SWITCH__
    timeText->setPosition(battery->getPosition().x - battery->getSize().x - (m->getScaling().x * 16),
                          StatusBar::getSize().y / 2);
#else
    timeText->setPosition(StatusBar::getGlobalBounds().width - (m->getScaling().x * 38), StatusBar::getSize().y / 2);
#endif
    StatusBar::add(timeText);

    // offline: the kept listings shown
    offline = new pplay::IconSprite();
    offline->setIcon("offline.png", std::round(22 * sc));
    offline->setOrigin(Origin::Right);
    offline->setVisibility(Visibility::Hidden);
    StatusBar::add(offline);
    offlineText = new Text(pplay::tr("Offline"), m->getFontSize(Main::FontSize::Small), m->getFont());
    offlineText->setOrigin(Origin::Right);
    offlineText->setVisibility(Visibility::Hidden);
    StatusBar::add(offlineText);
    applyAlpha();
    updateBatteryLayout();
}

void StatusBar::updateBatteryLayout() {
#if defined(__SWITCH__) || defined(__ANDROID__)
    bool showBattery = false;
#ifdef __SWITCH__
    showBattery = true;
#elif defined(__ANDROID__)
    const int preference = main->getConfig()->getOption(OPT_ANDROID_SHOW_BATTERY)->getInteger();
    showBattery = preference == 1 ||
        (preference == -1 && pplay::Platform::isAndroidTouchDevice());
#endif
    if (battery != nullptr && (!batteryLayoutInitialized || batteryShown != showBattery)) {
        battery->setEnabled(showBattery);
        batteryShown = showBattery;
        batteryLayoutInitialized = true;
    }
    if (showBattery && battery != nullptr) {
        timeText->setPosition(
            battery->getPosition().x - battery->getSize().x - 16 * main->getScaling().x,
            getSize().y / 2);
    } else {
        timeText->setPosition(getSize().x - 38 * main->getScaling().x, getSize().y / 2);
    }
#else
    timeText->setPosition(getSize().x - 38 * main->getScaling().x, getSize().y / 2);
#endif
}

void StatusBar::applyScale() {
    const Vector2f sc = main->getScaling();
#ifdef __ANDROID__
    const auto safe = main->androidGlobalMarginsActive()
            ? Vector2f{0.0f, 0.0f}
            : pplay::Platform::safeSideInsets(main->getBaseSize().x, main->getBaseSize().y);
    safeLeft = safe.x;
    safeRight = safe.y;
#endif
    setSize(std::max(1.0f, main->getSize().x - safeLeft - safeRight), 32 * sc.y);
    setPosition(safeLeft, 18 * sc.y);
    chip->setSize(10, std::round(26 * sc.y));
    timeText->setCharacterSize(main->getFontSize(Main::FontSize::Big));
#if defined(__SWITCH__) || defined(__ANDROID__)
    if (battery != nullptr) battery->applyScale(getGlobalBounds(), sc);
#endif
    updateBatteryLayout();
    offline->setIcon("offline.png", std::round(22 * sc.y));
    offlineText->setCharacterSize(main->getFontSize(Main::FontSize::Small));
}

void StatusBar::setVisibility(Visibility visibility, bool tweenPlay) {
    target = visibility == Visibility::Visible ? 1.0f : 0.0f;
    if (!tweenPlay) {
        alpha = target;
    }
    if (visibility == Visibility::Visible || alpha <= 0) {
        Rectangle::setVisibility(visibility, false);
    }
    applyAlpha();
}

void StatusBar::applyAlpha() {
    uint8_t a = (uint8_t) std::lround(255 * alpha);
    timeText->setFillColor({COLOR_FONT.r, COLOR_FONT.g, COLOR_FONT.b, a});
    offline->setFillColor({COLOR_FONT.r, COLOR_FONT.g, COLOR_FONT.b, a});
    offlineText->setFillColor({COLOR_FONT.r, COLOR_FONT.g, COLOR_FONT.b, (uint8_t) std::lround(200 * alpha)});
    chip->setFillColor({10, 12, 16, (uint8_t) std::lround(170 * alpha)});
#if defined(__SWITCH__) || defined(__ANDROID__)
    if (battery != nullptr) battery->fade(a);
#endif
}

void StatusBar::onUpdate() {
    updateBatteryLayout();
    if (!isVisible()) {
        return;
    }
    float dt = std::min(0.1f, fadeClock.restart().asSeconds());
    if (alpha != target) {
        alpha += (target > alpha ? 1 : -1) * dt * 4;
        alpha = std::min(1.0f, std::max(0.0f, alpha));
        if (std::fabs(alpha - target) < 0.02f) {
            alpha = target;
        }
        applyAlpha();
        if (alpha <= 0) {
            Rectangle::setVisibility(Visibility::Hidden, false);
            return;
        }
    }

#ifdef __PS4__
    // time zone changes
    if (tzClock.getElapsedTime().asSeconds() >= 30) {
        ps4_update_timezone();
        tzClock.restart();
    }
#endif

    time_t time_raw;
    time(&time_raw);
    struct tm time_struct {};
    localtime_r(&time_raw, &time_struct);

    int hour = time_struct.tm_hour;
    int min = time_struct.tm_min;

    std::ostringstream oss;
    oss << std::setfill('0') << std::setw(2) << hour << ":";
    oss << std::setfill('0') << std::setw(2) << min;

    timeText->setString(oss.str());

    // the player: off the edge as its panel; the filer: on its path line
    bool player = main->getPlayer() != nullptr && main->getPlayer()->isFullscreen();
    setPosition(safeLeft, std::round((player ? 18 : 6) * main->getScaling().y));

    // the chip around the drawn digits (not the font line), even paddings
    const Vector2f sc = main->getScaling();
    FloatRect text = timeText->getLocalBounds();
    float originY = std::max(text.height, (float) timeText->getCharacterSize()) / 2;
    float centerY = timeText->getPosition().y - originY + text.top + text.height / 2;
    float right = getSize().x - 22 * sc.x;
    float left = timeText->getPosition().x - text.width - 16 * sc.x;
    bool off = main->getFiler() != nullptr && pplay::Offline::isOffline(main->getFiler()->getPath());
    offline->setVisibility(off ? Visibility::Visible : Visibility::Hidden);
    offlineText->setVisibility(off ? Visibility::Visible : Visibility::Hidden);
    if (off) {
        float x = std::round(timeText->getPosition().x - text.width - 10 * sc.x);
        offline->setPosition(std::round(x), std::round(centerY));
        x -= offline->getGlobalBounds().width + 6 * sc.x;
        offlineText->setPosition(x, std::round(centerY));
        left = x - offlineText->getLocalBounds().width - 12 * sc.x;
    }
    offlineWidth = std::max(0.0f, timeText->getPosition().x - text.width - 16 * sc.x - left);
    Vector2f chipSize = {static_cast<float>(std::round(right - left)),
                         static_cast<float>(std::round(text.height + 20 * sc.y))};
    if (chip->getSize().x != chipSize.x || chip->getSize().y != chipSize.y) {
        chip->setSize(chipSize);
    }
    chip->setPosition(right, std::round(centerY));
    chipLeft = safeLeft + right - chipSize.x;
    Rectangle::onUpdate();
}

StatusBar::~StatusBar() {
#ifdef __SWITCH__
    psmExit();
#endif
}
