#pragma once

namespace pplay::FilerKeyActivation {
    enum class Action { None, Open, ContextMenu };

    struct Press {
        bool active = false;
    };

    constexpr int HoldDurationMs = 650;

    constexpr bool begin(Press &press) {
        if (press.active) return false;
        press.active = true;
        return true;
    }

    constexpr void cancel(Press &press) {
        press.active = false;
    }

    constexpr Action update(Press &press, bool held, int elapsedMs) {
        if (!press.active || held) return Action::None;
        press.active = false;
        return elapsedMs >= HoldDurationMs ? Action::ContextMenu : Action::Open;
    }
}
