#include "app/key_activation.h"

#include <cassert>
#include <iostream>

int main() {
    using namespace pplay::KeyActivation;

    Press shortPress;
    assert(!shortPress.active);
    assert(update(shortPress, false, 10) == Action::None);
    assert(begin(shortPress));
    assert(!begin(shortPress));
    assert(update(shortPress, true, HoldDurationMs - 1) == Action::None);
    assert(shortPress.active && !shortPress.longPressTriggered);
    assert(update(shortPress, false, HoldDurationMs - 1) == Action::ShortPress);
    assert(!shortPress.active);

    Press longPress;
    assert(begin(longPress));
    assert(update(longPress, true, HoldDurationMs) == Action::LongPress);
    assert(longPress.active && longPress.longPressTriggered);
    assert(update(longPress, true, HoldDurationMs + 500) == Action::None);
    assert(update(longPress, false, HoldDurationMs + 550) == Action::None);
    assert(!longPress.active && !longPress.longPressTriggered);

    constexpr unsigned int Delay = 1u << 31;
    assert(!shouldDispatch(false, 0, Delay));
    assert(!shouldDispatch(false, Delay, Delay));
    assert(shouldDispatch(true, 0, Delay));
    assert(shouldDispatch(true, Delay, Delay));
    assert(shouldDispatch(false, 1u << 2, Delay));

    Press cancelled;
    assert(begin(cancelled));
    cancel(cancelled);
    assert(update(cancelled, false, 1) == Action::None);

    std::cout << "PASS short press activates on release and long press is consumed\n";
}
