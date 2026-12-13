//
// System on-screen keyboard
// Switch: swkbd
// PS4/PS5: IME dialog
// Linux: a text box typed with the keyboard
//

#include <algorithm>
#include <cstdint>
#include <cmath>
#include <cstring>
#include <vector>

#include "keyboard.h"
#include "round_rect.h"
#include "pointer_transform.h"
#include "text_wrap.h"

#ifdef __SWITCH__
#include <switch.h>
#elif defined(__PS4__)
#include <orbis/UserService.h>
#include <orbis/ImeDialog.h>
#include <orbis/libkernel.h>
#elif defined(__PS5__)
extern "C" {
typedef struct {
    int userId;
    int type;
    uint64_t supportedLanguages;
    int enterLabel;
    int inputMethod;
    void *filter;
    uint32_t option;
    uint32_t maxTextLength;
    wchar_t *inputTextBuffer;
    float posx;
    float posy;
    int halign;
    int valign;
    const wchar_t *placeholder;
    const wchar_t *title;
    int8_t reserved[16];
} SceImeDialogParam;

typedef struct {
    int outcome;
    int8_t reserved[12];
} SceImeDialogResult;

int sceImeDialogInit(const SceImeDialogParam *, void *);
int sceImeDialogGetResult(SceImeDialogResult *);
int sceImeDialogTerm(void);
int sceImeDialogGetStatus(void);
int sceUserServiceGetForegroundUser(int *);
int sceKernelUsleep(unsigned int usec);
}
#define SCE_IME_DIALOG_STATUS_NONE 0
#define SCE_IME_DIALOG_STATUS_RUNNING 1
#define SCE_IME_DIALOG_STATUS_FINISHED 2
#define SCE_IME_DIALOG_END_STATUS_OK 0
#elif defined(__LINUX__)
#include <algorithm>
#include "main.h"
#include "i18n.h"
#include "input_map.h"
#include "desktop_window.h"
#include "text_editing.h"
#elif defined(__ANDROID__)
#include <jni.h>
#include "utility.h"
#endif

#define SCE_IME_OPTION_MULTILINE 0x00000001
#if defined(__LINUX__) || defined(__ANDROID__)
#define IME_MAX_SINGLE 4096
#define IME_MAX_MULTI 65536
#else
#define IME_MAX_SINGLE 1024
#define IME_MAX_MULTI 2048
#endif

namespace {

    // utf-8 <-> utf-16 (with surrogate pairs)
    std::vector<uint16_t> toUtf16(const std::string &s) {
        std::vector<uint16_t> out;
        out.reserve(s.size() + 1);
        for (size_t i = 0; i < s.size();) {
            auto c = (unsigned char) s[i];
            uint32_t cp;
            size_t len;
            if (c < 0x80) {
                cp = c;
                len = 1;
            } else if ((c & 0xE0) == 0xC0) {
                cp = c & 0x1F;
                len = 2;
            } else if ((c & 0xF0) == 0xE0) {
                cp = c & 0x0F;
                len = 3;
            } else if ((c & 0xF8) == 0xF0) {
                cp = c & 0x07;
                len = 4;
            } else {
                i++;
                continue;
            }
            if (i + len > s.size()) {
                break;
            }
            for (size_t k = 1; k < len; k++) {
                cp = (cp << 6) | ((unsigned char) s[i + k] & 0x3F);
            }
            i += len;
            if (cp >= 0x10000) {
                cp -= 0x10000;
                out.push_back((uint16_t) (0xD800 | (cp >> 10)));
                out.push_back((uint16_t) (0xDC00 | (cp & 0x3FF)));
            } else {
                out.push_back((uint16_t) cp);
            }
        }
        out.push_back(0);
        return out;
    }

    [[maybe_unused]] std::string toUtf8(const uint16_t *s) {
        std::string out;
        for (size_t i = 0; s[i]; i++) {
            uint32_t cp = s[i];
            if ((cp & 0xFC00) == 0xD800 && (s[i + 1] & 0xFC00) == 0xDC00) {
                cp = 0x10000 + (((cp & 0x3FF) << 10) | (s[i + 1] & 0x3FF));
                i++;
            }
            if (cp < 0x80) {
                out += (char) cp;
            } else if (cp < 0x800) {
                out += (char) (0xC0 | (cp >> 6));
                out += (char) (0x80 | (cp & 0x3F));
            } else if (cp < 0x10000) {
                out += (char) (0xE0 | (cp >> 12));
                out += (char) (0x80 | ((cp >> 6) & 0x3F));
                out += (char) (0x80 | (cp & 0x3F));
            } else {
                out += (char) (0xF0 | (cp >> 18));
                out += (char) (0x80 | ((cp >> 12) & 0x3F));
                out += (char) (0x80 | ((cp >> 6) & 0x3F));
                out += (char) (0x80 | (cp & 0x3F));
            }
        }
        return out;
    }
}

#ifdef __LINUX__
namespace {
    // modal box, the keyboard typed text: no shortcut is handled meanwhile
    bool editText(const std::string &title, std::string &text, bool multiline, size_t max) {
        using c2d::Color; // COLOR_* macros
        auto *main = (Main *) c2d_renderer;
        const c2d::Vector2f size = main->getSize();
        const float scale = main->getScaling().y;
        const float margin = 24 * scale;

        auto *dim = new c2d::RectangleShape({0, 0, size.x, size.y});
        dim->setFillColor(c2d::Color(0, 0, 0, 170));
        const float boxHeight = size.y * (multiline ? 0.76f : 0.34f);
        auto *box = new RoundRect({size.x * 0.8f, boxHeight}, 14.0f * scale);
        box->setPosition(size.x * 0.1f, (size.y - boxHeight) / 2);
        box->setFillColor(COLOR_SURFACE);
        dim->add(box);

        auto *titleText = new c2d::Text(title, main->getFontSize(Main::FontSize::Big), main->getFont());
        titleText->setFillColor(COLOR_FONT);
        titleText->setPosition(margin, margin);
        titleText->setSizeMax(box->getSize().x - margin * 2, 0);
        box->add(titleText);

        const float buttonHeight = std::max(32.0f * scale, (float) main->getFontSize(Main::FontSize::Small) * 2.0f);
        const float buttonWidth = std::max(76.0f * scale, (float) main->getFontSize(Main::FontSize::Small) * 3.8f);
        const float buttonGap = 8.0f * scale;
        const float buttonY = box->getSize().y - margin - buttonHeight;
        const float cancelX = box->getSize().x - margin - buttonWidth * 2 - buttonGap;
        const float okX = box->getSize().x - margin - buttonWidth;

        auto makeButton = [&](const std::string &label, float x) {
            auto *button = new RoundRect({buttonWidth, buttonHeight}, 8.0f * scale);
            button->setPosition(x, buttonY);
            button->setFillColor(Color(48, 52, 58));
            auto *text = new c2d::Text(label, main->getFontSize(Main::FontSize::Small), main->getFont());
            text->setFillColor(COLOR_FONT);
            text->setOrigin(c2d::Origin::Center);
            text->setPosition(buttonWidth / 2, buttonHeight / 2);
            button->add(text);
            box->add(button);
            return button;
        };
        auto *cancelButton = makeButton(pplay::tr("Cancel"), cancelX);
        auto *okButton = makeButton(pplay::tr("OK"), okX);
        auto buttonContains = [&](const c2d::Vector2f &point, const RoundRect *button) {
            return pplay::PointerTransform::fromParent(point)
                    .child(*dim).child(*box).child(*button).contains(*button);
        };

        auto *hint = new c2d::Text(pplay::tr(multiline ? "Ctrl+Enter: OK" : "Enter: OK") +
                                   ", " + pplay::tr("Esc: cancel"),
                                   main->getFontSize(Main::FontSize::Small), main->getFont());
        hint->setFillColor(COLOR_GRAY_LIGHT);
        hint->setOrigin(c2d::Origin::BottomLeft);
        hint->setPosition(margin, box->getSize().y - margin);
        hint->setSizeMax({std::max(1.0f, cancelX - margin * 2), buttonHeight});
        box->add(hint);

        const unsigned int fontSize = main->getFontSize(Main::FontSize::Medium);
        const float bodyTop = margin * 2 + (float) main->getFontSize(Main::FontSize::Big);
        const float bodyHeight = buttonY - bodyTop - margin;
        auto *body = new c2d::Text("", fontSize, main->getFont());
        body->setFillColor(COLOR_FONT);
        body->setOverflow(c2d::Text::NewLine);
        body->setPosition(margin, bodyTop);
        body->setSizeMax(box->getSize().x - margin * 2, bodyHeight);
        box->add(body);
        const int maxLines = std::max(1, (int) (bodyHeight / ((float) fontSize * 1.25f)));
        const float bodyWidth = std::max(1.0f, box->getSize().x - margin * 2);
        // Keep enough space for the caret so manually wrapped rows aren't wrapped again.
        const float caretWidth = pplay::TextWrap::width(main->getFont(), fontSize, "\xE2\x94\x82");
        const float wrapWidth = std::max(1.0f, bodyWidth - caretWidth - 2.0f * scale);
        auto measureText = [&](const std::string &value) {
            return pplay::TextWrap::width(main->getFont(), fontSize, value);
        };

        main->add(dim);
        dim->setLayer(20000);

        pplay::InputMap::setTextInput(true);
        SDL_StartTextInput();
        std::string value = text;
        size_t cursor = value.size();
        int result = 0; // 1 ok, -1 cancel
        while (result == 0) {
            SDL_Event event;
            while (result == 0 && SDL_PollEvent(&event)) {
                if (event.type == SDL_QUIT ||
                    (event.type == SDL_MOUSEBUTTONDOWN && event.button.button == SDL_BUTTON_RIGHT)) {
                    // The right mouse button is Back/Cancel throughout the UI.
                    result = -1;
                } else if (event.type == SDL_TEXTINPUT) {
                    std::string in = event.text.text;
                    if (pplay::Keyboard::length(value + in) <= max) {
                        value.insert(cursor, in);
                        cursor += in.size();
                    }
                } else if (event.type == SDL_KEYDOWN) {
                    const SDL_Keycode key = event.key.keysym.sym;
                    const bool ctrl = (event.key.keysym.mod & KMOD_CTRL) != 0;
                    if (key == SDLK_ESCAPE || key == SDLK_AC_BACK) {
                        result = -1;
                    } else if (key == SDLK_RETURN || key == SDLK_KP_ENTER) {
                        if (multiline && !ctrl) {
                            value.insert(cursor, "\n");
                            cursor++;
                        } else {
                            result = 1;
                        }
                    } else if (key == SDLK_BACKSPACE) {
                        pplay::TextEditing::erasePreviousCharacter(value, cursor);
                    } else if (key == SDLK_DELETE && cursor < value.size()) {
                        value.erase(cursor, pplay::TextEditing::nextCharacter(value, cursor) - cursor);
                    } else if (key == SDLK_LEFT) {
                        cursor = pplay::TextEditing::previousCharacter(value, cursor);
                    } else if (key == SDLK_RIGHT) {
                        cursor = pplay::TextEditing::nextCharacter(value, cursor);
                    } else if (key == SDLK_HOME) {
                        size_t bol = cursor > 0 ? value.rfind('\n', cursor - 1) : std::string::npos;
                        cursor = ctrl || bol == std::string::npos ? 0 : bol + 1;
                    } else if (key == SDLK_END) {
                        size_t eol = value.find('\n', cursor);
                        cursor = ctrl || eol == std::string::npos ? value.size() : eol;
                    } else if (key == SDLK_UP || key == SDLK_DOWN) {
                        // same column, previous / next line
                        size_t bol = cursor > 0 ? value.rfind('\n', cursor - 1) : std::string::npos;
                        bol = bol == std::string::npos ? 0 : bol + 1;
                        size_t column = cursor - bol;
                        if (key == SDLK_UP && bol > 0) {
                            size_t prev = bol > 1 ? value.rfind('\n', bol - 2) : std::string::npos;
                            prev = prev == std::string::npos ? 0 : prev + 1;
                            cursor = std::min(prev + column, bol - 1);
                        } else if (key == SDLK_DOWN) {
                            size_t eol = value.find('\n', cursor);
                            if (eol != std::string::npos) {
                                size_t next = value.find('\n', eol + 1);
                                cursor = std::min(eol + 1 + column, next == std::string::npos ? value.size() : next);
                            }
                        }
                        // utf-8: back to a code point start
                        while (cursor > 0 && cursor < value.size() && ((unsigned char) value[cursor] & 0xC0) == 0x80) {
                            cursor--;
                        }
                    } else if (ctrl && key == SDLK_v && SDL_HasClipboardText()) {
                        char *clip = SDL_GetClipboardText();
                        std::string in = clip ? clip : "";
                        SDL_free(clip);
                        if (!multiline) {
                            std::replace(in.begin(), in.end(), '\n', ' ');
                        }
                        if (pplay::Keyboard::length(value + in) <= max) {
                            value.insert(cursor, in);
                            cursor += in.size();
                        }
                    }
                }
            }

            // This editor owns SDL polling; honour app-close requests here too,
            // rather than turning Alt+F4 into a local Cancel action.
            if (pplay::InputMap::takeQuitRequested()) {
                main->quit();
                result = -1;
                break;
            }

            // Pointer events are still captured by InputMap while text entry
            // suppresses global shortcuts. Buttons and the text field share the same
            // Main -> modal -> field transform for both mouse and touch.
            c2d::Vector2f pointerUp;
            if (pplay::InputMap::takePointerDown() || pplay::InputMap::isPointerDown()) {
                const c2d::Vector2f pointer = pplay::DesktopWindow::mapPointer(pplay::InputMap::pointerPosition());
                cancelButton->setFillColor(buttonContains(pointer, cancelButton) ? COLOR_ACCENT : Color(48, 52, 58));
                okButton->setFillColor(buttonContains(pointer, okButton) ? COLOR_ACCENT : Color(48, 52, 58));
            }
            if (pplay::InputMap::takePointerUp(&pointerUp)) {
                const c2d::Vector2f pointer = pplay::DesktopWindow::mapPointer(pointerUp);
                if (buttonContains(pointer, cancelButton)) {
                    result = -1;
                } else if (buttonContains(pointer, okButton)) {
                    result = 1;
                } else {
                    const auto textPointer = pplay::PointerTransform::fromParent(pointer)
                        .child(*dim).child(*box).child(*body);
                    const auto local = textPointer.localPosition();
                    const bool insideTextArea = local.x >= 0.0f &&
                        local.x <= box->getSize().x - margin * 2 &&
                        local.y >= 0.0f && local.y <= bodyHeight;
                    if (insideTextArea) {
                        const int line = static_cast<int>(std::floor(local.y / (fontSize * 1.25f)));
                        cursor = pplay::TextEditing::cursorAtVisualLineX(
                            value, cursor, line, maxLines, wrapWidth, local.x, measureText);
                    }
                }
            }

            // This modal editor owns its event loop. Poll the primary controller
            // and additional pads/remotes here instead of relying on Main::onUpdate().
            c2d::Input::Player *controllers = main->getInput()->update();
            unsigned int controllerButtons = controllers[0].buttons | pplay::InputMap::update()
                                             | pplay::InputMap::takePending();
            if (controllerButtons & c2d::Input::B) {
                result = -1;
            } else if (controllerButtons & c2d::Input::A) {
                result = 1;
            } else if (controllerButtons & c2d::Input::Left) {
                cursor = pplay::TextEditing::previousCharacter(value, cursor);
            } else if (controllerButtons & c2d::Input::Right) {
                cursor = pplay::TextEditing::nextCharacter(value, cursor);
            } else if (controllerButtons & c2d::Input::X && cursor > 0) {
                size_t from = pplay::TextEditing::previousCharacter(value, cursor);
                value.erase(from, cursor - from);
                cursor = from;
            } else if (controllerButtons & c2d::Input::Y && cursor < value.size()) {
                value.erase(cursor, pplay::TextEditing::nextCharacter(value, cursor) - cursor);
            }

            body->setString(pplay::TextEditing::visibleTextWrapped(
                value, cursor, maxLines, wrapWidth, measureText));
            c2d_renderer->flip(true, false);
        }
        SDL_StopTextInput();
        pplay::InputMap::setTextInput(false);
        delete dim;
        main->getInput()->clear();

        if (result > 0) {
            text = value;
            return true;
        }
        return false;
    }
}
#endif

namespace pplay::Keyboard {

    size_t maxLength(bool multiline) {
        return multiline ? IME_MAX_MULTI : IME_MAX_SINGLE;
    }

    size_t length(const std::string &utf8) {
        return toUtf16(utf8).size() - 1;
    }

    bool edit(const std::string &title, std::string &text, bool multiline) {
        const size_t max = maxLength(multiline);
        if (length(text) > max) {
            return false;
        }

#ifdef __SWITCH__
        std::vector<char> out(max * 4 + 1, 0);
        SwkbdConfig kbd;
        if (R_FAILED(swkbdCreate(&kbd, 0))) {
            return false;
        }
        swkbdConfigMakePresetDefault(&kbd);
        // Keep all system layouts available, including non-Latin layouts such as Russian.
        swkbdConfigSetType(&kbd, SwkbdType_All);
        swkbdConfigSetHeaderText(&kbd, title.c_str());
        swkbdConfigSetGuideText(&kbd, title.c_str());
        swkbdConfigSetInitialText(&kbd, text.c_str());
        swkbdConfigSetStringLenMax(&kbd, (u32) max);
        if (multiline) {
            swkbdConfigSetTextDrawType(&kbd, SwkbdTextDrawType_Box);
            swkbdConfigSetReturnButtonFlag(&kbd, 1);
        }
        const Result rc = swkbdShow(&kbd, out.data(), out.size());
        swkbdClose(&kbd);
        if (R_FAILED(rc)) {
            return false;
        }
        text = out.data();
        return true;
#elif defined(__PS4__) || defined(__PS5__)
        std::vector<uint16_t> buffer = toUtf16(text);
        buffer.resize(max + 1, 0);
        std::vector<uint16_t> titleBuffer = toUtf16(title.size() > 99 ? title.substr(0, 99) : title);

        int uid = 0;
#ifdef __PS4__
        sceUserServiceGetInitialUser(&uid);
        OrbisImeDialogSetting param;
        memset(&param, 0, sizeof(param));
        param.enterLabel = ORBIS_BUTTON_LABEL_DEFAULT;
        param.type = ORBIS_TYPE_DEFAULT;
#else
        sceUserServiceGetForegroundUser(&uid);
        SceImeDialogParam param;
        memset(&param, 0, sizeof(param));
        param.type = 0;
#endif
        param.userId = uid;
        param.supportedLanguages = 0;
        param.maxTextLength = (uint32_t) max;
        param.option = multiline ? SCE_IME_OPTION_MULTILINE : 0;
        param.inputTextBuffer = reinterpret_cast<wchar_t *>(buffer.data());
        param.title = reinterpret_cast<wchar_t *>(titleBuffer.data());

        if (sceImeDialogInit(&param, nullptr) < 0) {
            return false;
        }

        bool ok = false;
        while (true) {
#ifdef __PS4__
            int status = sceImeDialogGetStatus();
            if (status == ORBIS_DIALOG_STATUS_STOPPED) {
                OrbisDialogResult result;
                memset(&result, 0, sizeof(result));
                sceImeDialogGetResult(&result);
                ok = result.endstatus == ORBIS_DIALOG_OK;
                break;
            }
            if (status == ORBIS_DIALOG_STATUS_NONE) {
                break;
            }
#else
            int status = sceImeDialogGetStatus();
            if (status == SCE_IME_DIALOG_STATUS_FINISHED) {
                SceImeDialogResult result;
                memset(&result, 0, sizeof(result));
                sceImeDialogGetResult(&result);
                ok = result.outcome == SCE_IME_DIALOG_END_STATUS_OK;
                break;
            }
            if (status == SCE_IME_DIALOG_STATUS_NONE) {
                break;
            }
#endif
            sceKernelUsleep(16000);
        }
        sceImeDialogTerm();

        if (ok) {
            buffer.back() = 0;
            text = toUtf8(buffer.data());
        }
        return ok;
#elif defined(__LINUX__)
        return editText(title, text, multiline, max);
#elif defined(__ANDROID__)
        // the system dialog and keyboard (PPlayActivity.editText), this thread waits
        auto *env = (JNIEnv *) SDL_AndroidGetJNIEnv();
        auto activity = (jobject) SDL_AndroidGetActivity();
        if (env == nullptr || activity == nullptr) {
            return false;
        }
        jclass cls = env->GetObjectClass(activity);
        jmethodID mid = env->GetStaticMethodID(cls, "editText",
                                               "(Ljava/lang/String;Ljava/lang/String;ZI)Ljava/lang/String;");
        bool ok = false;
        if (mid != nullptr) {
            jstring jTitle = env->NewStringUTF(title.c_str());
            jstring jText = env->NewStringUTF(text.c_str());
            auto result = (jstring) env->CallStaticObjectMethod(cls, mid, jTitle, jText, (jboolean) multiline,
                                                                (jint) max);
            if (env->ExceptionCheck()) {
                env->ExceptionDescribe();
                env->ExceptionClear();
            } else if (result != nullptr) {
                const char *utf = env->GetStringUTFChars(result, nullptr);
                if (utf != nullptr) {
                    text = utf;
                    ok = true;
                    env->ReleaseStringUTFChars(result, utf);
                }
                env->DeleteLocalRef(result);
            }
            env->DeleteLocalRef(jTitle);
            env->DeleteLocalRef(jText);
        } else {
            env->ExceptionClear();
            pplay::Utility::log(pplay::Utility::LogLevel::Error, "Keyboard: no PPlayActivity.editText");
        }
        env->DeleteLocalRef(cls);
        env->DeleteLocalRef(activity);
        return ok;
#else
        (void) title;
        (void) multiline;
        return false;
#endif
    }
}
