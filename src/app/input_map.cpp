//
// Input mapping (see input_map.h).
//

#include <algorithm>
#include <cstdio>
#include <atomic>
#include <mutex>
#include <vector>
#ifdef __PS4__
#include <cstddef>
#include <cstdint>
#include <orbis/Pad.h>
#include <orbis/UserService.h>
#endif

#include "input_map.h"
#include "i18n.h"
#include "text_input_mapping.h"
#include "utility.h"

using c2d::Input;

namespace {

    struct KeyMap {
        int code;
        unsigned int button;
    };

#if defined(__LINUX__)
    const std::vector<Input::ButtonMapping> g_keyboard = {
            {Input::Button::Up, SDL_SCANCODE_UP},       {Input::Button::Down, SDL_SCANCODE_DOWN},
            {Input::Button::Left, SDL_SCANCODE_LEFT},   {Input::Button::Right, SDL_SCANCODE_RIGHT},
            {Input::Button::A, SDL_SCANCODE_RETURN},    {Input::Button::A, SDL_SCANCODE_KP_ENTER},
            {Input::Button::A, SDL_SCANCODE_SPACE},     {Input::Button::B, SDL_SCANCODE_ESCAPE},
            {Input::Button::B, SDL_SCANCODE_BACKSPACE}, {Input::Button::X, SDL_SCANCODE_TAB},
            {Input::Button::X, SDL_SCANCODE_MENU},      {Input::Button::X, SDL_SCANCODE_APPLICATION},
            {Input::Button::Y, SDL_SCANCODE_DELETE},    {Input::Button::LB, SDL_SCANCODE_PAGEUP},
            {Input::Button::RB, SDL_SCANCODE_PAGEDOWN}, {Input::Button::LT, SDL_SCANCODE_HOME},
            {Input::Button::RT, SDL_SCANCODE_END},      {Input::Button::Start, SDL_SCANCODE_F1},
            {Input::Button::Select, SDL_SCANCODE_F2},
    };
#elif !defined(NO_KEYBOARD) || defined(__ANDROID__)
    // Android: polled here (libcross2d reads no keyboard there), the remotes are keys
    const std::vector<Input::ButtonMapping> g_keyboard = {
            {Input::Button::Up, SDL_SCANCODE_UP},
            {Input::Button::Up, SDL_SCANCODE_KP_8},
            {Input::Button::Down, SDL_SCANCODE_DOWN},
            {Input::Button::Down, SDL_SCANCODE_KP_2},
            {Input::Button::Left, SDL_SCANCODE_LEFT},
            {Input::Button::Left, SDL_SCANCODE_KP_4},
            {Input::Button::Right, SDL_SCANCODE_RIGHT},
            {Input::Button::Right, SDL_SCANCODE_KP_6},
            {Input::Button::A, SDL_SCANCODE_RETURN},
            {Input::Button::A, SDL_SCANCODE_KP_ENTER},
            {Input::Button::A, SDL_SCANCODE_SELECT}, // remote "OK" (some keymaps)
            {Input::Button::B, SDL_SCANCODE_ESCAPE},
            {Input::Button::B, SDL_SCANCODE_BACKSPACE},
            {Input::Button::B, SDL_SCANCODE_AC_BACK}, // remote "Back"
            {Input::Button::X, SDL_SCANCODE_X},
            {Input::Button::X, SDL_SCANCODE_MENU}, // remote "Menu" / "Options"
            {Input::Button::X, SDL_SCANCODE_APPLICATION},
            {Input::Button::Y, SDL_SCANCODE_Y},
            {Input::Button::Y, SDL_SCANCODE_DELETE},
            {Input::Button::LB, SDL_SCANCODE_PAGEUP},
            {Input::Button::RB, SDL_SCANCODE_PAGEDOWN},
            {Input::Button::LT, SDL_SCANCODE_LEFTBRACKET},
            {Input::Button::RT, SDL_SCANCODE_RIGHTBRACKET},
            {Input::Button::Start, SDL_SCANCODE_F1},
            {Input::Button::Select, SDL_SCANCODE_F2},
    };
#endif

#if defined(__LINUX__) || !defined(NO_KEYBOARD) || defined(__ANDROID__)
    // Text editors temporarily disable only shortcuts that consume text characters.
    const std::vector<Input::ButtonMapping> g_textKeyboard = pplay::TextInputMapping::forTextEntry(
        g_keyboard, Input::Button::A, SDL_SCANCODE_SPACE,
        Input::Button::B, SDL_SCANCODE_BACKSPACE);
#endif

    // media and remote keys, handled here (SDL keycodes)
    const std::vector<KeyMap> g_keycodes = {
#ifndef __LINUX__
            {SDLK_SPACE, pplay::InputMap::PlayPause},
#endif
            {SDLK_AUDIOPLAY, pplay::InputMap::PlayPause},
            {SDLK_AUDIOSTOP, pplay::InputMap::Stop},
            {SDLK_AUDIONEXT, pplay::InputMap::Next},
            {SDLK_AUDIOPREV, pplay::InputMap::Previous},
            {SDLK_AUDIOFASTFORWARD, pplay::InputMap::FastForward},
            {SDLK_AUDIOREWIND, pplay::InputMap::Rewind},
            {SDLK_VOLUMEUP, pplay::InputMap::VolumeUp},
            {SDLK_VOLUMEDOWN, pplay::InputMap::VolumeDown},
            {SDLK_AC_HOME, Input::Button::LB}, // remote "Home": main menu
    };

    std::mutex g_mutex;
    unsigned int g_pending = 0;
    // the presses of the mapped keys and buttons (their events), and the ones the app got: a
    // tap during a long frame (the state read after it has none) not lost
    unsigned int g_pressed = 0, g_seen = 0;
    bool g_textInput = false;
    bool g_inlineTextInput = false;
    std::string g_textBuffer;
    unsigned int g_textBackspaces = 0;
    std::atomic<bool> g_fullscreenToggle{false};
    std::atomic<bool> g_quitRequested{false};
    c2d::Input *g_input = nullptr;

#ifdef __LINUX__
    bool g_linuxMouseTouchEmulation = false;
#endif
    bool g_pointerDown = false;
    bool g_pointerPressed = false;
    bool g_pointerGestureTouch = false;
    bool g_pointerConsumeUntilRelease = false;
    bool g_pointerReleased = false;
    bool g_pointerContextReleased = false;
    c2d::Vector2f g_pointerPosition;
    c2d::Vector2f g_pointerContextPosition;
    c2d::Vector2f g_pointerWheelPosition;
    int g_pointerWheelVertical = 0;
    int g_pointerWheelHorizontal = 0;
    SDL_FingerID g_pointerFinger = 0;
    SDL_TouchID g_pointerTouch = 0;
    SDL_JoystickID g_pointerController = -1;
    Sint32 g_pointerControllerTouchpad = -1;
    Sint32 g_pointerControllerFinger = -1;

    void setPointer(float x, float y, bool down, bool press = false) {
        g_pointerPosition = {x, y};
        if (down) {
            if (press || !g_pointerDown) {
                // A new physical press after a consumed long-press starts a fresh gesture,
                // even if its down event arrives before the previous release was polled.
                if (g_pointerConsumeUntilRelease && !g_pointerDown) {
                    g_pointerConsumeUntilRelease = false;
                    g_pointerReleased = false;
                }
                g_pointerPressed = true;
            }
            g_pointerDown = true;
        } else if (g_pointerDown) {
            g_pointerDown = false;
            g_pointerReleased = true;
        }
    }

    c2d::Vector2f mousePosition(int x, int y) {
        return {(float) x, (float) y};
    }

    c2d::Vector2f fingerPosition(const SDL_TouchFingerEvent &event) {
        SDL_Window *window = SDL_GetWindowFromID(event.windowID);
        if (window == nullptr) {
            window = SDL_GetMouseFocus();
        }
        if (window == nullptr) {
            window = SDL_GetKeyboardFocus();
        }
        int width = 0, height = 0;
        if (window != nullptr) {
            SDL_GetWindowSize(window, &width, &height);
        }
        return {event.x * (float) width, event.y * (float) height};
    }

#if SDL_VERSION_ATLEAST(2, 0, 14)
    c2d::Vector2f controllerTouchpadPosition(float x, float y) {
        SDL_Window *window = SDL_GetMouseFocus();
        if (window == nullptr) window = SDL_GetKeyboardFocus();
        int width = 0, height = 0;
        if (window != nullptr) SDL_GetWindowSize(window, &width, &height);
        return {x * static_cast<float>(width), y * static_cast<float>(height)};
    }
#endif

    bool isKeyboardMapped(SDL_Scancode scancode) {
#if defined(NO_KEYBOARD) && !defined(__ANDROID__)
        (void) scancode;
#endif
#if !defined(NO_KEYBOARD) || defined(__ANDROID__)
        const auto &mapping = g_inlineTextInput ? g_textKeyboard : g_keyboard;
        for (const auto &map: mapping) {
            if (map.value == (int) scancode) {
                return true;
            }
        }
#endif
        return false;
    }

    bool isJoystickMapped(int button) {
        if (g_input == nullptr) {
            return false;
        }
        for (const auto &map: g_input->getPlayer(0)->mapping) {
            if (map.value == button) {
                return true;
            }
        }
        return false;
    }

    void logUnknown(const std::string &message) {
        pplay::Utility::log(pplay::Utility::LogLevel::Info, "Input: unknown " + message);
    }

    void addPending(unsigned int buttons) {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_pending |= buttons;
    }

    void addPointerWheel(const c2d::Vector2f &position, int vertical, int horizontal) {
        if (vertical == 0 && horizontal == 0) return;
        std::lock_guard<std::mutex> lock(g_mutex);
        g_pointerWheelPosition = position;
        g_pointerWheelVertical += vertical;
        g_pointerWheelHorizontal += horizontal;
        g_pending |= pplay::InputMap::PointerWheel;
    }

    // joystick button used by the game controller mapping?
    bool isBound(SDL_GameController *pad, int joyButton) {
        if (pad == nullptr) {
            return false;
        }
        for (int b = 0; b < SDL_CONTROLLER_BUTTON_MAX; b++) {
            SDL_GameControllerButtonBind bind = SDL_GameControllerGetBindForButton(pad, (SDL_GameControllerButton) b);
            if (bind.bindType == SDL_CONTROLLER_BINDTYPE_BUTTON && bind.value.button == joyButton) {
                return true;
            }
        }
        return false;
    }

    bool hasDpad(SDL_GameController *pad) {
        if (pad == nullptr) {
            return false;
        }
        SDL_GameControllerButtonBind bind = SDL_GameControllerGetBindForButton(pad, SDL_CONTROLLER_BUTTON_DPAD_UP);
        return bind.bindType != SDL_CONTROLLER_BINDTYPE_NONE;
    }

    unsigned int hatButtons(Uint8 hat) {
        unsigned int buttons = 0;
        if (hat & SDL_HAT_UP) {
            buttons |= Input::Button::Up;
        }
        if (hat & SDL_HAT_DOWN) {
            buttons |= Input::Button::Down;
        }
        if (hat & SDL_HAT_LEFT) {
            buttons |= Input::Button::Left;
        }
        if (hat & SDL_HAT_RIGHT) {
            buttons |= Input::Button::Right;
        }
        return buttons;
    }

    // Joysticks are polled (the PS5 SDL port sends no joystick events): unmapped
    // buttons are logged, hats of devices without d-pad mapping are directions.
    struct Device {
        SDL_Joystick *joy = nullptr;
        SDL_GameController *pad = nullptr;
        std::string name;
        std::vector<Uint8> buttons;
        std::vector<Uint8> hats;
    };
    std::vector<Device> g_devices;
    int g_deviceCount = -1;

    void scanDevices() {
        for (auto &d: g_devices) {
            if (d.pad) {
                SDL_GameControllerClose(d.pad);
            } else if (d.joy) {
                SDL_JoystickClose(d.joy);
            }
        }
        g_devices.clear();
        g_deviceCount = SDL_NumJoysticks();
        pplay::Utility::log(pplay::Utility::LogLevel::Info, "Input: " + std::to_string(g_deviceCount) + " device(s)");
        for (int i = 0; i < g_deviceCount; i++) {
            Device d;
            if (SDL_IsGameController(i)) {
                d.pad = SDL_GameControllerOpen(i);
                d.joy = d.pad ? SDL_GameControllerGetJoystick(d.pad) : nullptr;
            } else {
                d.joy = SDL_JoystickOpen(i);
            }
            if (!d.joy) {
                continue;
            }
            const char *name = SDL_JoystickName(d.joy);
            d.name = name ? name : "?";
            d.buttons.assign((size_t) std::max(0, SDL_JoystickNumButtons(d.joy)), 0);
            d.hats.assign((size_t) std::max(0, SDL_JoystickNumHats(d.joy)), SDL_HAT_CENTERED);
            pplay::Utility::log(pplay::Utility::LogLevel::Info,
                                "Input: device " + std::to_string(i) + " \"" + d.name + "\" ("
                                        + (d.pad ? "game controller" : "joystick") + ", "
                                        + std::to_string(d.buttons.size()) + " buttons, "
                                        + std::to_string(d.hats.size()) + " hats)" + (i == 0 ? ", main" : ""));
            g_devices.push_back(d);
        }
    }

    unsigned int pollDevices() {
        if (SDL_NumJoysticks() != g_deviceCount) {
            scanDevices();
        }
        unsigned int held = 0;
        char buf[256];
        for (auto &d: g_devices) {
            for (size_t b = 0; b < d.buttons.size(); b++) {
                Uint8 state = SDL_JoystickGetButton(d.joy, (int) b);
                if (state && !d.buttons[b] && !isBound(d.pad, (int) b)) {
                    snprintf(buf, sizeof(buf), "joystick button %d on \"%s\"%s", (int) b, d.name.c_str(),
                             d.pad ? " (not in its game controller mapping)" : "");
                    logUnknown(buf);
                }
                d.buttons[b] = state;
            }
            for (size_t h = 0; h < d.hats.size(); h++) {
                Uint8 value = SDL_JoystickGetHat(d.joy, (int) h);
                bool unused = !hasDpad(d.pad);
                if (value != d.hats[h] && value != SDL_HAT_CENTERED && unused) {
                    snprintf(buf, sizeof(buf), "hat %d = 0x%x on \"%s\" (handled as directions)", (int) h,
                             (unsigned) value, d.name.c_str());
                    pplay::Utility::log(pplay::Utility::LogLevel::Debug, std::string("Input: ") + buf);
                }
                d.hats[h] = value;
                if (unused) {
                    held |= hatButtons(value);
                }
            }
        }
        return held;
    }

#ifdef __PS4__
    // HDMI-CEC remotes are exposed by Orbis through a separate native pad port.
    // They are not SDL joysticks, so the regular SDL polling path cannot see them.
    constexpr int Ps4RemotePortType = 16;
    constexpr uint32_t Ps4RemoteIntercepted = 0x80000000u;
    constexpr int Ps4RemoteKeyCodeOffset = 3;
    static_assert(offsetof(OrbisPadData, unknown) + Ps4RemoteKeyCodeOffset == 108,
                  "OpenOrbis PS4 remote key-code offset changed");

    int g_ps4RemoteHandle = -1;
    bool g_ps4RemoteHandleOwned = false;
    bool g_ps4RemoteApiInitialized = false;
    bool g_ps4RemoteRetryArmed = false;
    bool g_ps4RemoteConnected = false;
    bool g_ps4RemoteHaveSample = false;
    uint32_t g_ps4RemoteLastRawButtons = 0;
    uint8_t g_ps4RemoteLastKeyCode = 0;
    uint32_t g_ps4RemoteLastOpenError = 0;
    uint32_t g_ps4RemoteLastReadError = 0;
    c2d::C2DClock *g_ps4RemoteRetryClock = nullptr;

    void retryPs4Remote() {
        if (g_ps4RemoteRetryClock == nullptr) {
            g_ps4RemoteRetryClock = new c2d::C2DClock();
        }
        g_ps4RemoteRetryClock->restart();
        g_ps4RemoteRetryArmed = true;
        g_ps4RemoteConnected = false;
        g_ps4RemoteHaveSample = false;
    }

    bool openPs4Remote() {
        if (g_ps4RemoteHandle >= 0) {
            return true;
        }
        if (g_ps4RemoteRetryArmed && g_ps4RemoteRetryClock != nullptr
            && g_ps4RemoteRetryClock->getElapsedTime().asMilliseconds() < 1000) {
            return false;
        }
        g_ps4RemoteRetryArmed = false;

        if (!g_ps4RemoteApiInitialized) {
            OrbisUserServiceInitializeParams userParams {};
            userParams.priority = ORBIS_KERNEL_PRIO_FIFO_LOWEST;
            int userResult = sceUserServiceInitialize(&userParams);
            const bool userReady = userResult == 0
                                   || (uint32_t) userResult == ORBIS_USER_SERVICE_ERROR_ALREADY_INITIALIZED;
            if (!userReady) {
                char message[128];
                snprintf(message, sizeof(message),
                         "Input: PS4 TV remote user-service init failed: 0x%08x",
                         (unsigned) userResult);
                pplay::Utility::log(pplay::Utility::LogLevel::Info, message);
            }

            int padResult = scePadInit();
            const bool padReady = padResult == 0;
            if (!padReady) {
                char message[128];
                snprintf(message, sizeof(message), "Input: PS4 TV remote pad init failed: 0x%08x",
                         (unsigned) padResult);
                pplay::Utility::log(pplay::Utility::LogLevel::Info, message);
            }
            g_ps4RemoteApiInitialized = userReady && padReady;
            if (!g_ps4RemoteApiInitialized) {
                retryPs4Remote();
                return false;
            }
        }

        constexpr int systemUser = ORBIS_USER_SERVICE_USER_ID_SYSTEM;
        int handle = scePadOpen(systemUser, Ps4RemotePortType, 0, nullptr);
        if ((uint32_t) handle == ORBIS_PAD_ERROR_ALREADY_OPENED) {
            // Another native reader already owns this port. Borrow, do not close it.
            handle = scePadGetHandle(systemUser, Ps4RemotePortType, 0);
            g_ps4RemoteHandleOwned = false;
        } else {
            g_ps4RemoteHandleOwned = handle >= 0;
        }

        if (handle < 0) {
            if (g_ps4RemoteLastOpenError != (uint32_t) handle) {
                char message[160];
                snprintf(message, sizeof(message),
                         "Input: PS4 TV remote open failed (system user, port 16): 0x%08x",
                         (unsigned) handle);
                pplay::Utility::log(pplay::Utility::LogLevel::Info, message);
                g_ps4RemoteLastOpenError = (uint32_t) handle;
            }
            retryPs4Remote();
            return false;
        }

        g_ps4RemoteHandle = handle;
        g_ps4RemoteLastOpenError = 0;
        pplay::Utility::log(pplay::Utility::LogLevel::Info,
                            std::string("Input: PS4 TV remote opened (system user, port 16, ")
                                    + (g_ps4RemoteHandleOwned ? "owned)" : "shared)"));
        return true;
    }

    unsigned int pollPs4Remote() {
        using B = Input::Button;
        if (!openPs4Remote()) {
            return 0;
        }

        OrbisPadData sample {};
        int result = scePadReadState(g_ps4RemoteHandle, &sample);
        if (result != 0) {
            if (g_ps4RemoteLastReadError != (uint32_t) result) {
                char message[128];
                snprintf(message, sizeof(message), "Input: PS4 TV remote read failed: 0x%08x",
                         (unsigned) result);
                pplay::Utility::log(pplay::Utility::LogLevel::Info, message);
                g_ps4RemoteLastReadError = (uint32_t) result;
            }
            if (g_ps4RemoteHandleOwned) {
                scePadClose(g_ps4RemoteHandle);
            }
            g_ps4RemoteHandle = -1;
            g_ps4RemoteHandleOwned = false;
            retryPs4Remote();
            return 0;
        }
        g_ps4RemoteLastReadError = 0;

        if (!sample.connected) {
            if (g_ps4RemoteConnected) {
                pplay::Utility::log(pplay::Utility::LogLevel::Info, "Input: PS4 TV remote disconnected");
            }
            g_ps4RemoteConnected = false;
            g_ps4RemoteHaveSample = false;
            return 0;
        }

        const uint32_t raw = sample.buttons;
        const uint8_t keyCode = sample.unknown[Ps4RemoteKeyCodeOffset];
        if (!g_ps4RemoteHaveSample || raw != g_ps4RemoteLastRawButtons || keyCode != g_ps4RemoteLastKeyCode) {
            if (raw != 0 || keyCode != 0) {
                char message[160];
                snprintf(message, sizeof(message),
                         "Input: PS4 TV remote sample buttons=0x%08x keyCode=%u",
                         (unsigned) raw, (unsigned) keyCode);
                pplay::Utility::log(pplay::Utility::LogLevel::Debug, message);
            }
            g_ps4RemoteLastRawButtons = raw;
            g_ps4RemoteLastKeyCode = keyCode;
            g_ps4RemoteHaveSample = true;
        }
        if (!g_ps4RemoteConnected) {
            pplay::Utility::log(pplay::Utility::LogLevel::Info, "Input: PS4 TV remote connected");
        }
        g_ps4RemoteConnected = true;

        unsigned int held = 0;
        if (raw & ORBIS_PAD_BUTTON_UP) held |= B::Up;
        if (raw & ORBIS_PAD_BUTTON_DOWN) held |= B::Down;
        if (raw & ORBIS_PAD_BUTTON_LEFT) held |= B::Left;
        if (raw & ORBIS_PAD_BUTTON_RIGHT) held |= B::Right;
        if (raw & ORBIS_PAD_BUTTON_CROSS) held |= B::A;
        if (raw & ORBIS_PAD_BUTTON_CIRCLE) held |= B::B;
        if (raw & ORBIS_PAD_BUTTON_OPTIONS) held |= B::X;

        // The system-intercepted flag guards the additional remote key-code
        // translation only. Keep ordinary D-pad/button bits intact.
        if ((raw & Ps4RemoteIntercepted) == 0) {
            // Some remote keys arrive in byte 108 rather than OrbisPadData::buttons.
            // 13/15/18 follow Sony's PS5 remote table (Enter/Back/Menu); PS4 firmware
            // may expose different values, so the raw sample above remains diagnostic.
            switch (keyCode) {
                case 13: held |= B::A; break; // Enter / OK
                case 15: held |= B::B; break; // Back
                case 18: held |= B::X; break; // Menu / Options
                default:
                    if (keyCode != 0) {
                        char message[160];
                        snprintf(message, sizeof(message),
                                 "Input: unknown PS4 TV remote keyCode=%u buttons=0x%08x",
                                 (unsigned) keyCode, (unsigned) raw);
                        pplay::Utility::log(pplay::Utility::LogLevel::Debug, message);
                    }
                    break;
            }
        }
        return held;
    }
#endif

    // other devices auto repeat, with a debounce (CEC remotes may report a held key
    // as quick release/press)
#define DEBOUNCE_MS 120
#define LONG_PRESS_DEBOUNCE_MS 450
#define STICK_DEADZONE 16000
#define MIRROR_MS 400
    c2d::C2DClock *g_mirrorClock = nullptr;
    int g_mainLastMs[32] = {-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
                            -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1};
    unsigned int g_extraHeld = 0;
    c2d::C2DClock *g_extraClock = nullptr;
    c2d::C2DClock *g_holdClock = nullptr;
    c2d::C2DClock *g_releaseClock = nullptr;
    bool g_extraRepeat = false;
    bool g_repeat = false;
    bool g_filerNavigation = false;
    bool g_textInputNavigation = false;
    unsigned int g_longPressHeld = 0;
    unsigned int g_currentHeld = 0;
    c2d::C2DClock *g_longPressReleaseClock = nullptr;

    void updateLongPressHeld(unsigned int held) {
        if (g_longPressReleaseClock == nullptr) g_longPressReleaseClock = new c2d::C2DClock();
        if (held & Input::Button::A) {
            g_longPressHeld |= Input::Button::A;
            g_longPressReleaseClock->restart();
        } else if ((g_longPressHeld & Input::Button::A) &&
                   g_longPressReleaseClock->getElapsedTime().asMilliseconds() >= LONG_PRESS_DEBOUNCE_MS) {
            g_longPressHeld &= ~Input::Button::A;
        }
    }

    unsigned int extraFire(unsigned int held) {
        if (g_extraClock == nullptr) {
            g_extraClock = new c2d::C2DClock();
            g_holdClock = new c2d::C2DClock();
            g_releaseClock = new c2d::C2DClock();
        }
        unsigned int fire = 0;
        unsigned int pressed = held & ~g_extraHeld;
        const int debounceMs = ((held | g_extraHeld) & Input::Button::A) != 0
            ? LONG_PRESS_DEBOUNCE_MS : DEBOUNCE_MS;
        bool bounce = pressed && g_extraHeld == 0 &&
            g_releaseClock->getElapsedTime().asMilliseconds() < debounceMs;
        g_extraRepeat = false;
        if (pressed && !bounce) {
            fire = held;
            g_extraClock->restart();
            g_holdClock->restart();
        } else if (held) {
            int heldMs = g_holdClock->getElapsedTime().asMilliseconds();
            int sinceMs = g_extraClock->getElapsedTime().asMilliseconds();
            if (sinceMs >= pplay::InputMap::repeatDelay(heldMs)) {
                fire = held;
                g_extraRepeat = true;
                g_extraClock->restart();
            }
        }
        if (held == 0 && g_extraHeld != 0) {
            g_releaseClock->restart();
        }
        g_extraHeld = held;
        return fire;
    }

    int onEvent(void *, SDL_Event *event) {
        char buf[256];

        // Window close and Alt+F4 always request application shutdown. Record them
        // before any modal text editor or input mapping can consume the event.
        if (event->type == SDL_QUIT ||
            (event->type == SDL_WINDOWEVENT && event->window.event == SDL_WINDOWEVENT_CLOSE) ||
            (event->type == SDL_KEYDOWN && event->key.keysym.sym == SDLK_F4 &&
             (event->key.keysym.mod & KMOD_ALT) != 0)) {
            g_quitRequested.store(true, std::memory_order_release);
            return 1;
        }

        // SDL synthesizes mouse events for touch on Android. Do not feed those
        // alongside SDL_FINGER events: the two coordinate streams can interleave and
        // make a single drag jump or reverse direction.
#if SDL_VERSION_ATLEAST(2, 0, 10)
        if ((event->type == SDL_MOUSEBUTTONDOWN || event->type == SDL_MOUSEBUTTONUP)
            && event->button.which == SDL_TOUCH_MOUSEID) {
            return 1;
        }
        if (event->type == SDL_MOUSEMOTION && event->motion.which == SDL_TOUCH_MOUSEID) {
            return 1;
        }
#endif

        // Pointer coordinates are stored in the same window space as libcross2d's touch.
        if (event->type == SDL_MOUSEBUTTONDOWN) {
            if (event->button.button == SDL_BUTTON_LEFT) {
#ifdef __LINUX__
                g_pointerGestureTouch = g_linuxMouseTouchEmulation;
#else
                g_pointerGestureTouch = false;
#endif
                { c2d::Vector2f p = mousePosition(event->button.x, event->button.y); setPointer(p.x, p.y, true, true); }
            }
        } else if (event->type == SDL_MOUSEBUTTONUP && event->button.button == SDL_BUTTON_LEFT) {
            { c2d::Vector2f p = mousePosition(event->button.x, event->button.y); setPointer(p.x, p.y, false); }
        } else if (event->type == SDL_MOUSEBUTTONUP && event->button.button == SDL_BUTTON_RIGHT) {
            g_pointerGestureTouch = false;
#ifdef __LINUX__
            if (g_linuxMouseTouchEmulation) {
                addPending(Input::Button::B);
            } else
#endif
            if (!g_textInput || g_inlineTextInput) {
                g_pointerContextPosition = mousePosition(event->button.x, event->button.y);
                g_pointerContextReleased = true;
                addPending(pplay::InputMap::PointerContext);
            }
        } else if (event->type == SDL_MOUSEMOTION && g_pointerDown) {
            { c2d::Vector2f p = mousePosition(event->motion.x, event->motion.y); setPointer(p.x, p.y, true); }
        } else if (event->type == SDL_MOUSEWHEEL && (!g_textInput || g_inlineTextInput)) {
            int vertical = event->wheel.y;
            int horizontal = event->wheel.x;
#if SDL_VERSION_ATLEAST(2, 0, 4)
            if (event->wheel.direction == SDL_MOUSEWHEEL_FLIPPED) {
                vertical = -vertical;
                horizontal = -horizontal;
            }
#endif
            int mouseX = 0, mouseY = 0;
            SDL_GetMouseState(&mouseX, &mouseY);
            addPointerWheel(mousePosition(mouseX, mouseY), vertical, horizontal);
        } else if (event->type == SDL_FINGERDOWN) {
            c2d::Vector2f pos = fingerPosition(event->tfinger);
            g_pointerFinger = event->tfinger.fingerId;
            g_pointerTouch = event->tfinger.touchId;
            g_pointerGestureTouch = true;
            setPointer(pos.x, pos.y, true, true);
        } else if (event->type == SDL_FINGERMOTION
                   && event->tfinger.fingerId == g_pointerFinger && event->tfinger.touchId == g_pointerTouch) {
            c2d::Vector2f pos = fingerPosition(event->tfinger);
            setPointer(pos.x, pos.y, true);
        } else if (event->type == SDL_FINGERUP
                   && event->tfinger.fingerId == g_pointerFinger && event->tfinger.touchId == g_pointerTouch) {
            c2d::Vector2f pos = fingerPosition(event->tfinger);
            setPointer(pos.x, pos.y, false);
            g_pointerFinger = 0;
            g_pointerTouch = 0;
        }
#if SDL_VERSION_ATLEAST(2, 0, 14)
        else if (event->type == SDL_CONTROLLERTOUCHPADDOWN && !g_pointerDown) {
            const auto &touch = event->ctouchpad;
            const c2d::Vector2f pos = controllerTouchpadPosition(touch.x, touch.y);
            g_pointerController = touch.which;
            g_pointerControllerTouchpad = touch.touchpad;
            g_pointerControllerFinger = touch.finger;
            g_pointerGestureTouch = true;
            setPointer(pos.x, pos.y, true, true);
        } else if (event->type == SDL_CONTROLLERTOUCHPADMOTION &&
                   event->ctouchpad.which == g_pointerController &&
                   event->ctouchpad.touchpad == g_pointerControllerTouchpad &&
                   event->ctouchpad.finger == g_pointerControllerFinger) {
            const c2d::Vector2f pos = controllerTouchpadPosition(event->ctouchpad.x, event->ctouchpad.y);
            setPointer(pos.x, pos.y, true);
        } else if (event->type == SDL_CONTROLLERTOUCHPADUP &&
                   event->ctouchpad.which == g_pointerController &&
                   event->ctouchpad.touchpad == g_pointerControllerTouchpad &&
                   event->ctouchpad.finger == g_pointerControllerFinger) {
            const c2d::Vector2f pos = controllerTouchpadPosition(event->ctouchpad.x, event->ctouchpad.y);
            setPointer(pos.x, pos.y, false);
            g_pointerController = -1;
            g_pointerControllerTouchpad = -1;
            g_pointerControllerFinger = -1;
        }
#endif

        // Inline fields receive SDL text separately while ordinary navigation
        // keys still pass through the temporary text-entry mapping.
        if (g_inlineTextInput && event->type == SDL_TEXTINPUT) {
            std::lock_guard<std::mutex> lock(g_mutex);
            g_textBuffer += event->text.text;
            return 1;
        }
        if (g_inlineTextInput && event->type == SDL_KEYDOWN) {
            const SDL_Keycode key = event->key.keysym.sym;
            const bool ctrl = (event->key.keysym.mod & KMOD_CTRL) != 0;
            if (key == SDLK_BACKSPACE) {
                std::lock_guard<std::mutex> lock(g_mutex);
                ++g_textBackspaces;
                return 1;
            }
            if (ctrl && (key == SDLK_v) && SDL_HasClipboardText()) {
                char *clipboard = SDL_GetClipboardText();
                std::string pasted = clipboard != nullptr ? clipboard : "";
                SDL_free(clipboard);
                std::replace(pasted.begin(), pasted.end(), '\r', ' ');
                std::replace(pasted.begin(), pasted.end(), '\n', ' ');
                std::lock_guard<std::mutex> lock(g_mutex);
                g_textBuffer += pasted;
                return 1;
            }
        }

        // The blocking platform editor owns all keyboard/controller navigation.
        if (g_textInput && !g_inlineTextInput) {
            return 1;
        }

        if (event->type == SDL_KEYDOWN) {
            const SDL_Keycode sym = event->key.keysym.sym;
            const SDL_Scancode scancode = event->key.keysym.scancode;
#ifdef __LINUX__
            if (sym == SDLK_F11) {
                if (!event->key.repeat) {
                    g_fullscreenToggle = true;
                }
                return 1;
            }
#endif
            for (const auto &map: g_keycodes) {
                if (map.code == sym && !(g_inlineTextInput && sym == SDLK_SPACE)) {
                    if (!event->key.repeat || (map.button & pplay::InputMap::Media) == 0) {
                        addPending(map.button);
                    }
                    return 1;
                }
            }
#if !defined(NO_KEYBOARD) || defined(__ANDROID__)
            if (!event->key.repeat) {
                const auto &mapping = g_inlineTextInput ? g_textKeyboard : g_keyboard;
                for (const auto &map: mapping) {
                    if (map.value == (int) scancode) {
                        std::lock_guard<std::mutex> lock(g_mutex);
                        g_pressed |= map.button;
                    }
                }
            }
#endif
            if (!event->key.repeat && !g_inlineTextInput && !isKeyboardMapped(scancode)) {
                snprintf(buf, sizeof(buf),
                         "key \"%s\": scancode {Input::Button::?, (SDL_Scancode) %d}, "
                         "keycode {(SDL_Keycode) 0x%x, Button::?}",
                         SDL_GetKeyName(sym), (int) scancode, (unsigned int) sym);
                logUnknown(buf);
            }
        } else if (event->type == SDL_CONTROLLERBUTTONDOWN && event->cbutton.which >= 0 && g_input != nullptr) {
            for (const auto &map: g_input->getPlayer(0)->mapping) {
                if (map.value == event->cbutton.button) {
                    std::lock_guard<std::mutex> lock(g_mutex);
                    g_pressed |= map.button;
                }
            }
            if (!isJoystickMapped(event->cbutton.button)) {
                SDL_GameController *pad = SDL_GameControllerFromInstanceID(event->cbutton.which);
                snprintf(buf, sizeof(buf),
                         "controller button \"%s\" on \"%s\": {Input::Button::?, (SDL_GameControllerButton) %d}",
                         SDL_GameControllerGetStringForButton((SDL_GameControllerButton) event->cbutton.button),
                         pad ? SDL_GameControllerName(pad) : "?", (int) event->cbutton.button);
                logUnknown(buf);
            }
        }
        return 1;
    }
}

namespace pplay::InputMap {

    void setup(c2d::Input *input) {
        g_input = input;
#ifndef NO_KEYBOARD
        input->setKeyboardMapping(g_keyboard);
#endif
        for (int i = 0; i < PLAYER_MAX; i++) {
            input->getPlayer(i)->dz = STICK_DEADZONE;
#if defined(__PS4__) || defined(__PS5__)
            // Options and the touchpad: Start on both consoles (the ports map them differently)
            auto &mapping = input->getPlayer(i)->mapping;
            mapping.push_back({Input::Button::Start, SDL_CONTROLLER_BUTTON_BACK});
#if SDL_VERSION_ATLEAST(2, 0, 14)
            mapping.push_back({Input::Button::Start, SDL_CONTROLLER_BUTTON_TOUCHPAD});
#endif
#endif
        }
#if defined(__ANDROID__) && SDL_VERSION_ATLEAST(2, 0, 10)
        // Android finger events are routed explicitly through the pointer path below.
        // Disable SDL's parallel synthetic mouse stream to avoid duplicate/mixed drags.
        SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
#endif
        SDL_AddEventWatch(onEvent, nullptr);
        scanDevices();
#ifdef __PS4__
        pplay::Utility::log(pplay::Utility::LogLevel::Info,
                            "Input: probing native PS4 HDMI-CEC remote on system pad port 16");
#endif
    }

#ifdef __LINUX__
    void setLinuxMouseTouchEmulation(bool enabled) {
        g_linuxMouseTouchEmulation = enabled;
    }
#endif

    bool isPointerDown() {
        return g_pointerDown && !g_pointerConsumeUntilRelease;
    }

    bool takePointerDown() {
        if (g_pointerConsumeUntilRelease || !g_pointerPressed) {
            g_pointerPressed = false;
            return false;
        }
        g_pointerPressed = false;
        return true;
    }

    void consumePointerUntilRelease() {
        if (!g_pointerDown && !g_pointerReleased) return;
        g_pointerConsumeUntilRelease = true;
        g_pointerPressed = false;
    }

    bool isPointerFinger() {
        // Pointer coordinates are injected through the common UI path for both mouse
        // and finger input; callers should not transform them a second time.
        return g_pointerDown && !g_pointerConsumeUntilRelease;
    }

    bool isPointerTouch() {
        return g_pointerGestureTouch;
    }

    c2d::Vector2f pointerPosition() {
        return g_pointerPosition;
    }

    bool takePointerUp(c2d::Vector2f *position) {
        if (!g_pointerReleased) {
            return false;
        }
        if (g_pointerConsumeUntilRelease) {
            g_pointerReleased = false;
            g_pointerConsumeUntilRelease = false;
            g_pointerGestureTouch = false;
            return false;
        }
        if (position != nullptr) {
            *position = g_pointerPosition;
        }
        g_pointerReleased = false;
        return true;
    }

    bool takePointerContext(c2d::Vector2f *position) {
        if (!g_pointerContextReleased) {
            return false;
        }
        if (position != nullptr) {
            *position = g_pointerContextPosition;
        }
        g_pointerContextReleased = false;
        return true;
    }

    bool takePointerWheel(c2d::Vector2f *position, int *vertical, int *horizontal) {
        std::lock_guard<std::mutex> lock(g_mutex);
        if (g_pointerWheelVertical == 0 && g_pointerWheelHorizontal == 0) return false;
        if (position != nullptr) *position = g_pointerWheelPosition;
        if (vertical != nullptr) *vertical = g_pointerWheelVertical;
        if (horizontal != nullptr) *horizontal = g_pointerWheelHorizontal;
        g_pointerWheelVertical = 0;
        g_pointerWheelHorizontal = 0;
        return true;
    }

    unsigned int update() {
        unsigned int held = pollDevices();
        unsigned int keyboardHeld = 0;
#if defined(__LINUX__) || defined(__ANDROID__)
        if (!g_textInput || g_inlineTextInput) {
            const Uint8 *keys = SDL_GetKeyboardState(nullptr);
            const auto &mapping = g_inlineTextInput ? g_textKeyboard : g_keyboard;
            for (const auto &map: mapping) {
                if (keys[map.value]) {
                    keyboardHeld |= map.button;
                }
            }
        }
#endif
#ifdef __ANDROID__
        // Android has no libcross2d keyboard poll; retain the repeat path as well.
        held |= keyboardHeld;
#endif
#ifdef __PS4__
        const unsigned int remoteHeld = pollPs4Remote();
#endif
        // buttons of the other game controllers, as mapped for player 1 (no sticks and
        // triggers: remotes may report them off-center)
        auto mapped = [](SDL_GameController *pad) {
            unsigned int buttons = 0;
            if (pad == nullptr || g_input == nullptr) {
                return buttons;
            }
            for (const auto &map: g_input->getPlayer(0)->mapping) {
                if (map.value >= 0 && map.value < SDL_CONTROLLER_BUTTON_MAX
                    && SDL_GameControllerGetButton(pad, (SDL_GameControllerButton) map.value)) {
                    buttons |= map.button;
                }
            }
            return buttons;
        };
        auto *mainPad = g_input != nullptr ? (SDL_GameController *) g_input->getPlayer(0)->data : nullptr;
        SDL_Joystick *mainJoy = mainPad ? SDL_GameControllerGetJoystick(mainPad) : nullptr;
        unsigned int mainHeld = 0;
        for (auto &d: g_devices) {
            if (d.joy != mainJoy) {
                held |= mapped(d.pad);
            }
        }
        // some devices mirror the main controller, late (PS5 "User1" hat): ignore what
        // it pressed in the last MIRROR_MS
        if (mainPad != nullptr) {
            if (g_mirrorClock == nullptr) {
                g_mirrorClock = new c2d::C2DClock();
            }
            const int now = (int) g_mirrorClock->getElapsedTime().asMilliseconds();
            mainHeld = mapped(mainPad);
            for (int bit = 0; bit < 32; bit++) {
                if (mainHeld & (1u << bit)) {
                    g_mainLastMs[bit] = now;
                }
                if ((held & (1u << bit)) && g_mainLastMs[bit] >= 0 && now - g_mainLastMs[bit] < MIRROR_MS) {
                    held &= ~(1u << bit);
                }
            }
        }
#ifdef __PS4__
        // Keep the remote independent from the DS4 mirror suppression above.
        held |= remoteHeld;
#endif
        // The raw snapshot includes the main SDL gamepad and keyboard. Keep it separate
        // from extraFire(), which must not synthesize duplicate key repeats.
        const unsigned int currentHeld = held | mainHeld | keyboardHeld;
        g_currentHeld = currentHeld;
        updateLongPressHeld(currentHeld);
        unsigned int fire = extraFire(held);
        if (fire) {
            pplay::Utility::log(pplay::Utility::LogLevel::Debug,
                                "Input: other devices " + pplay::Utility::getKeysString(fire));
        }
        return fire;
    }

    void setFilerNavigation(bool active) {
        g_filerNavigation = active;
    }

    void setTextInputNavigation(bool active) {
        g_textInputNavigation = active;
    }

    int repeatDelay(int heldMs) {
        // Cursor movement should respond like text editing, not like slow list scrolling.
        if (g_textInputNavigation) {
            return heldMs < 150 ? 150 : 50;
        }
        if (g_filerNavigation) {
            if (heldMs < 250) return 250;
            if (heldMs < 1500) return 120;
            if (heldMs < 3000) return 80;
            return 55;
        }
        if (heldMs < REPEAT_DELAY) {
            return REPEAT_DELAY;
        }
        if (heldMs < REPEAT_LEVEL2_AFTER) {
            return REPEAT_LEVEL1;
        }
        if (heldMs < REPEAT_LEVEL3_AFTER) {
            return REPEAT_LEVEL2;
        }
        return REPEAT_LEVEL3;
    }

    void setRepeat(bool value) {
        g_repeat = value;
    }

    bool isRepeat() {
        return g_repeat;
    }

    bool updateRepeated() {
        return g_extraRepeat;
    }

    bool isButtonHeld(unsigned int buttons) {
        return (g_longPressHeld & buttons) == buttons;
    }

    bool isButtonDown(unsigned int buttons) {
        return (g_currentHeld & buttons) == buttons;
    }

    void noteSeen(unsigned int buttons) {
        if (buttons != Input::Button::Delay) {
            std::lock_guard<std::mutex> lock(g_mutex);
            g_seen |= buttons;
        }
    }

    unsigned int takeMissed() {
        std::lock_guard<std::mutex> lock(g_mutex);
        unsigned int missed = g_pressed & ~g_seen;
        g_pressed = 0;
        g_seen = 0;
        return missed;
    }

    unsigned int takePending() {
        std::lock_guard<std::mutex> lock(g_mutex);
        unsigned int pending = g_pending;
        g_pending = 0;
        return pending;
    }

    bool takeFullscreenToggle() {
        return g_fullscreenToggle.exchange(false);
    }

    bool takeQuitRequested() {
        return g_quitRequested.exchange(false, std::memory_order_acq_rel);
    }

    std::string buttonIcon(unsigned int buttons) {
        using B = Input::Button;
        static const std::pair<unsigned int, const char *> icons[] = {
#if defined(__LINUX__)
                {B::Up | B::Down, "kb_updown"},
                {B::Up, "kb_up"},
                {B::Down, "kb_down"},
                {B::Left, "kb_left"},
                {B::Right, "kb_right"},
                {B::A, "kb_enter"},
                {B::B, "kb_esc"},
                {B::X, "kb_tab"},
                {B::Y, "kb_del"},
                {B::LB, "kb_pgup"},
                {B::RB, "kb_pgdn"},
                {B::LT, "kb_home"},
                {B::RT, "kb_end"},
                {B::Start, "kb_f1"},
                {B::Select, "kb_f2"},
#else
                {B::Up | B::Down, "dpad_updown"},
                {B::Left | B::Right, "dpad_leftright"},
                {B::Up, "dpad_up"},
                {B::Down, "dpad_down"},
                {B::Left, "dpad_left"},
                {B::Right, "dpad_right"},
#if defined(__ANDROID__)
                // a TV remote: OK, Back, Menu (the other buttons: their names)
                {B::A, "tv_ok"},
                {B::B, "tv_back"},
                {B::X, "tv_menu"},
#elif defined(__PS4__) || defined(__PS5__)
                {B::A, "ps_cross"},
                {B::B, "ps_circle"},
                {B::X, "ps_square"},
                {B::Y, "ps_triangle"},
                {B::LB, "ps_l1"},
                {B::RB, "ps_r1"},
                {B::LT, "ps_l2"},
                {B::RT, "ps_r2"},
                {B::Start, "ps_options"},
#else
                {B::A, "sw_a"},
                {B::B, "sw_b"},
                {B::X, "sw_x"},
                {B::Y, "sw_y"},
                {B::LB, "sw_l"},
                {B::RB, "sw_r"},
                {B::LT, "sw_zl"},
                {B::RT, "sw_zr"},
                {B::Start, "sw_plus"},
                {B::Select, "sw_minus"},
#endif
#endif
        };
        for (const auto &icon: icons) {
            if (icon.first == buttons) {
                return std::string("key_") + icon.second + ".png";
            }
        }
        return "";
    }

    std::string buttonName(unsigned int button) {
        using B = Input::Button;
#ifdef __ANDROID__
        if (button == B::A) {
            return "OK";
        } else if (button == B::B) {
            return pplay::tr("Back");
        } else if (button == B::X) {
            return pplay::tr("Menu");
        }
#endif
        // first match: the platform names, then the generic ones
        static const std::pair<unsigned int, const char *> names[] = {
                {B::Up, "\u2191"},     {B::Down, "\u2193"},   {B::Left, "\u2190"}, {B::Right, "\u2192"},
#if defined(__PS4__) || defined(__PS5__)
                {B::A, "\u2715"},      {B::B, "\u25CB"},      {B::X, "\u25A1"},    {B::Y, "\u25B3"},
                {B::LB, "L1"},         {B::RB, "R1"},         {B::LT, "L2"},       {B::RT, "R2"},
                {B::Start, "Options"},
#elif defined(__SWITCH__)
                {B::LT, "ZL"},       {B::RT, "ZR"},         {B::Start, "+"},     {B::Select, "-"},
#elif defined(__LINUX__)
                // the keyboard (see g_keyboard)
                {B::A, "Enter"}, {B::B, "Esc"}, {B::X, "Tab"}, {B::Y, "Del"}, {B::LB, "PgUp"}, {B::RB, "PgDn"},
                {B::LT, "Home"}, {B::RT, "End"}, {B::Start, "F1"}, {B::Select, "F2"},
#endif
                {B::A, "A"},           {B::B, "B"},           {B::X, "X"},         {B::Y, "Y"},
                {B::LB, "L"},          {B::RB, "R"},          {B::LT, "LT"},       {B::RT, "RT"},
                {B::Start, "Start"},   {B::Select, "Select"},
        };
        for (const auto &name: names) {
            if (name.first == button) {
                return name.second;
            }
        }
        return "?";
    }

    void setTextInput(bool active) {
        if (g_inlineTextInput) {
            setInlineTextInput(false);
        }
        if (g_textInput == active) return;
        g_textInput = active;
#ifndef NO_KEYBOARD
        if (g_input != nullptr) {
            g_input->setKeyboardMapping(active ? g_textKeyboard : g_keyboard);
        }
#endif
    }

    void setInlineTextInput(bool active) {
        if (!active && !g_inlineTextInput) return;
        if (active && g_inlineTextInput && g_textInput) {
            // The user may have dismissed the software keyboard while keeping focus.
            SDL_StartTextInput();
            return;
        }
        if (active && g_textInput && !g_inlineTextInput) return;
        const bool wasInline = g_inlineTextInput;
        g_inlineTextInput = active;
        g_textInput = active;
        {
            std::lock_guard<std::mutex> lock(g_mutex);
            g_textBuffer.clear();
            g_textBackspaces = 0;
        }
        if (active && !wasInline) SDL_StartTextInput();
        else if (!active && wasInline) SDL_StopTextInput();
#ifndef NO_KEYBOARD
        if (g_input != nullptr) {
            g_input->setKeyboardMapping(active ? g_textKeyboard : g_keyboard);
        }
#endif
    }

    TextInputEvents takeTextInputEvents() {
        std::lock_guard<std::mutex> lock(g_mutex);
        TextInputEvents events;
        events.text.swap(g_textBuffer);
        events.backspaces = g_textBackspaces;
        g_textBackspaces = 0;
        return events;
    }

    std::string toString(unsigned int buttons) {
        static const std::pair<unsigned int, const char *> names[] = {
                {PlayPause, "PlayPause"},     {Stop, "Stop"},     {Next, "Next"},         {Previous, "Previous"},
                {FastForward, "FastForward"}, {Rewind, "Rewind"}, {VolumeUp, "VolumeUp"}, {VolumeDown, "VolumeDown"}};
        std::string out;
        for (const auto &name: names) {
            if (buttons & name.first) {
                out += std::string(name.second) + " ";
            }
        }
        return out;
    }
}
