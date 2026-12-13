//
// Input mapping: keyboard, media keys, remotes and other controllers, unknown
// buttons logging, auto repeat.
//

#ifndef PPLAY_INPUT_MAP_H
#define PPLAY_INPUT_MAP_H

#include <string>
#include <vector>
#include "cross2d/skeleton/input.h"

namespace pplay::InputMap {

    // PointerUp is emitted once when a mouse / touch contact is released.
    // It is deliberately separate from Touch, which remains active while dragging.
    enum Button : unsigned int {
        PointerContext = BIT(0),
        PointerUp = BIT(22),
        PointerDown = BIT(23),
        PointerWheel = BIT(21),
        PlayPause = BIT(24),
        Stop = BIT(25),
        Next = BIT(26),
        Previous = BIT(27),
        FastForward = BIT(28),
        Rewind = BIT(29),
        VolumeUp = BIT(30),
        VolumeDown = BIT(31),
        Media = PlayPause | Stop | Next | Previous | FastForward | Rewind | VolumeUp | VolumeDown
    };

    // Synthetic UI gestures must never alias real application navigation/quit keys.
    static_assert(static_cast<unsigned int>(PointerContext) !=
                  static_cast<unsigned int>(c2d::Input::Button::Quit),
                  "PointerContext must not alias Quit");
    static_assert(static_cast<unsigned int>(PointerContext) !=
                  static_cast<unsigned int>(c2d::Input::Button::B),
                  "PointerContext must not alias Back");

    // after the renderer creation
    void setup(c2d::Input *input);
#ifdef __LINUX__
    // Debug option: route mouse gestures through the same path as touch input.
    void setLinuxMouseTouchEmulation(bool enabled);
#endif

    // keys pressed since the last call (media keys...)
    unsigned int takePending();

    // the keys the app got (onInput); the pressed ones it did not get since the last call (a
    // tap during a long frame)
    void noteSeen(unsigned int buttons);
    unsigned int takeMissed();

    // every frame: buttons of the other devices to handle now
    unsigned int update();

    // mouse / finger pointer state; PointerUp is consumed once by the UI
    bool isPointerDown();
    bool takePointerDown();
    // Discard the active pointer gesture through physical release (long-press consumption).
    void consumePointerUntilRelease();
    bool isPointerFinger();
    bool isPointerTouch();
    c2d::Vector2f pointerPosition();
    bool takePointerUp(c2d::Vector2f *position);
    bool takePointerContext(c2d::Vector2f *position);
    bool takePointerWheel(c2d::Vector2f *position, int *vertical, int *horizontal);

    // auto repeat (ms): first repeat, then three speeds by hold time
#define REPEAT_DELAY 500
#define REPEAT_LEVEL1 200 // until REPEAT_LEVEL2_AFTER ms of hold
#define REPEAT_LEVEL2_AFTER 1500
#define REPEAT_LEVEL2 100 // until REPEAT_LEVEL3_AFTER ms of hold
#define REPEAT_LEVEL3_AFTER 3000
#define REPEAT_LEVEL3 50

    int repeatDelay(int heldMs);

    // The filer uses a faster repeat curve so physical controls follow the scroll-wheel cadence.
    void setFilerNavigation(bool active);

    // Text editing uses a short key-repeat delay while a TextInput owns focus.
    void setTextInputNavigation(bool active);

    // the keys being handled come from a held key (auto repeat), not a new press:
    // lists stop at their ends instead of wrapping
    void setRepeat(bool value);

    bool isRepeat();

    // the last update() buttons were a repeat
    bool updateRepeated();
    bool isButtonHeld(unsigned int buttons);
    // Exact current state of mapped keyboard/controller buttons (no release debounce).
    bool isButtonDown(unsigned int buttons);

    std::string toString(unsigned int buttons);

    // the button as printed on the platform pad (PlayStation symbols), for hints
    // Linux: F11 pressed since the last call
    bool takeFullscreenToggle();

    // Set by SDL window-close / Alt+F4 events; consumed before UI routing.
    bool takeQuitRequested();

    // skin glyph of a button (or of up + down, left + right), "" if none
    std::string buttonIcon(unsigned int buttons);

    std::string buttonName(unsigned int button);

    // A non-blocking text field used by shared dialogs and other inline editors.
    struct TextInputEvents {
        std::string text;
        unsigned int backspaces = 0;
    };
    void setInlineTextInput(bool active);
    TextInputEvents takeTextInputEvents();

    // A blocking text editor (the platform text box): no shortcut from the keyboard.
    void setTextInput(bool active);
}

#endif //PPLAY_INPUT_MAP_H
