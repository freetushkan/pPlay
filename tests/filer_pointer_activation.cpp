#include "pointer_activation.h"
#include "key_activation.h"
#include "input_map.h"
#include <cassert>
#include <iostream>
using pplay::FilerPointerActivation::Action;
using pplay::FilerPointerActivation::Source;
using pplay::FilerPointerActivation::contextMenu;
using pplay::FilerPointerActivation::resolve;
static_assert(static_cast<unsigned int>(pplay::InputMap::PointerContext) !=
              static_cast<unsigned int>(c2d::Input::Button::Quit),
              "PointerContext must not alias application Quit");
static_assert(static_cast<unsigned int>(pplay::InputMap::PointerContext) !=
              static_cast<unsigned int>(c2d::Input::Button::B),
              "PointerContext must not alias Back");

int main() {
    assert(resolve(Source::Mouse, false, false, false, false, false) == Action::Focus);
    assert(resolve(Source::Mouse, true, false, false, false, false) == Action::Focus);
    assert(resolve(Source::Mouse, true, false, false, false, true) == Action::Open);
    assert(resolve(Source::Mouse, false, false, true, false, false) == Action::Open);
    assert(resolve(Source::Touch, false, false, true, true, false) == Action::Open);
    assert(resolve(Source::Touch, false, false, false, false, false) == Action::Focus);
    assert(resolve(Source::Touch, true, true, false, false, false) == Action::Focus);
    assert(resolve(Source::Touch, true, false, false, false, false) == Action::Open);
    assert(resolve(Source::Touch, true, false, false, true, false) == Action::ContextMenu);
    assert(resolve(Source::Touch, false, false, false, true, false) == Action::ContextMenu);
    assert(contextMenu(false) == Action::ContextMenu);
    assert(contextMenu(true) == Action::Open);

    using KeyAction = pplay::FilerKeyActivation::Action;
    using Press = pplay::FilerKeyActivation::Press;
    using pplay::FilerKeyActivation::begin;
    using pplay::FilerKeyActivation::cancel;
    using pplay::FilerKeyActivation::update;
    Press press;
    assert(begin(press));
    assert(!begin(press)); // OS/controller repeats do not restart the timer.
    assert(update(press, true, 649) == KeyAction::None);
    assert(press.active);
    assert(update(press, true, 650) == KeyAction::ContextMenu);
    assert(press.active); // context menu fires before release
    assert(update(press, true, 900) == KeyAction::None);
    assert(update(press, false, 900) == KeyAction::None); // release cannot activate twice
    assert(!press.active);

    assert(begin(press));
    assert(update(press, false, 649) == KeyAction::Open);
    assert(!press.active);

    assert(begin(press));
    assert(update(press, false, 650) == KeyAction::None); // release never substitutes for the hold event
    assert(!press.active);

    assert(begin(press));
    cancel(press);
    assert(update(press, false, 900) == KeyAction::None);
    std::cout << "PASS Filer mouse, touch, service-row, short/long A and context-menu activation contract\n";
}
