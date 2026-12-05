#ifndef PPLAY_KEYBOARD_AVOIDANCE_H
#define PPLAY_KEYBOARD_AVOIDANCE_H

#include <algorithm>

namespace pplay::KeyboardAvoidance {

// The platform cannot report the IME edge (Switch software keyboard).
inline constexpr float UnknownKeyboardTop = -2.0f;
// The platform can report that no software keyboard is currently visible.
inline constexpr float HiddenKeyboardTop = -1.0f;

// Returns an upward-only parent translation. A measured keyboard edge wins;
// on platforms without geometry, put the active input near the screen top.
inline float offset(float inputTop, float inputHeight, float keyboardTop,
                    float fallbackTop, float gap) {
    if (keyboardTop >= 0.0f) {
        return std::min(0.0f, keyboardTop - gap - inputTop - inputHeight);
    }
    if (keyboardTop == UnknownKeyboardTop) {
        return std::min(0.0f, fallbackTop - inputTop);
    }
    return 0.0f;
}

} // namespace pplay::KeyboardAvoidance

#endif // PPLAY_KEYBOARD_AVOIDANCE_H
