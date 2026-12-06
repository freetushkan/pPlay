#pragma once

namespace pplay::FilerKeyActivation {
    enum class Action { None, Open, ContextMenu };

    struct Press {
        bool active = false;
        bool longPressTriggered = false;
    };

    constexpr int HoldDurationMs = 650;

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

    // Long press fires once when its duration expires, while the key is still held.
    // The capture remains active until release, preventing a second short-press action.
    constexpr Action update(Press &press, bool held, int elapsedMs) {
        if (!press.active) return Action::None;
        if (held) {
            if (!press.longPressTriggered && elapsedMs >= HoldDurationMs) {
                press.longPressTriggered = true;
                return Action::ContextMenu;
            }
            return Action::None;
        }
        const bool triggered = press.longPressTriggered;
        press.active = false;
        press.longPressTriggered = false;
        return triggered ? Action::None :
            elapsedMs >= HoldDurationMs ? Action::None : Action::Open;
    }
}
