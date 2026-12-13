#pragma once

namespace pplay::KeyActivation {
    // A short press activates on release. A held press is consumed after HoldDurationMs.
    enum class Action {
        None,
        ShortPress,
        LongPress,
        // Keep the filer-facing names as aliases while its caller shares this state machine.
        Open = ShortPress,
        ContextMenu = LongPress
    };

    struct Press {
        bool active = false;
        bool longPressTriggered = false;
    };

    constexpr int HoldDurationMs = 650;

    // Active press gestures must receive the zero-button release frame too.
    constexpr bool shouldDispatch(bool activePress, unsigned int keys, unsigned int delayKey) {
        return activePress || (keys != 0 && keys != delayKey);
    }

    constexpr bool begin(Press &press) {
        if (press.active) return false;
        press.active = true;
        press.longPressTriggered = false;
        return true;
    }

    constexpr void cancel(Press &press) {
        press.active = false;
        press.longPressTriggered = false;
    }

    // Long press fires once at the threshold. Release never converts it to a short press.
    constexpr Action update(Press &press, bool held, int elapsedMs) {
        if (!press.active) return Action::None;
        if (held) {
            if (!press.longPressTriggered && elapsedMs >= HoldDurationMs) {
                press.longPressTriggered = true;
                return Action::LongPress;
            }
            return Action::None;
        }
        const bool triggered = press.longPressTriggered;
        cancel(press);
        return triggered || elapsedMs >= HoldDurationMs ? Action::None : Action::ShortPress;
    }
}
namespace pplay {
    namespace FilerKeyActivation = KeyActivation;
}
