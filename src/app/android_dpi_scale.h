//
// Automatic Android UI scale curves, kept platform-independent for regression tests.
//

#ifndef PPLAY_ANDROID_DPI_SCALE_H
#define PPLAY_ANDROID_DPI_SCALE_H

namespace pplay::AndroidDpiScale {

struct Scales {
    float main = 1.0f;
    float osd = 1.0f;
    float menu = 1.0f;
};

inline constexpr float interpolate(float dpi, float targetAt426, float maximum) noexcept {
    constexpr float baseDpi = 240.0f;
    constexpr float targetDpi = 426.0f;
    if (!(dpi > baseDpi)) {
        return 1.0f;
    }

    const float progress = (dpi - baseDpi) / (targetDpi - baseDpi);
    const float value = 1.0f + progress * (targetAt426 - 1.0f);
    return value < maximum ? value : maximum;
}

// 240 DPI remains the neutral 1x baseline. At 426 DPI the three areas are
// intentionally tuned independently: the main layout needs the most room,
// while OSD and menus retain their own denser but smaller scale factors.
inline constexpr Scales forDpi(float dpi) noexcept {
    return {
        interpolate(dpi, 1.7f, 2.0f),
        interpolate(dpi, 1.5f, 2.0f),
        interpolate(dpi, 1.4f, 1.5f)
    };
}

} // namespace pplay::AndroidDpiScale

#endif // PPLAY_ANDROID_DPI_SCALE_H
