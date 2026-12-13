//
// Created by cpasjuste on 07/12/18.
//

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cerrno>
#include <cstring>
#include <iomanip>
#include <sstream>
#include <json.hpp>

#include "main.h"
#include "log_view.h"
#include "utility.h"
#include "menu_main_options_submenu.h"
#include "menu_file_editor.h"

#include "i18n.h"
#include "input_map.h"
#include "io.h"
#include "discovery.h"
#ifdef PPLAY_ENABLE_P2PLAY
#include "p2play.h"
#endif
#include "net_http.h"
#include "platform.h"

using namespace c2d;

MenuMainOptionsSubmenu::MenuMainOptionsSubmenu(Main *main, const c2d::FloatRect &rect, const std::string &_title,
                                               const std::vector<MenuItem> &items, const std::string &optionName,
                                               ValueType valueType, MenuType menuType, float minValue, float maxValue,
                                               float stepValue, const std::string &unit)
    : Menu(main, rect, _title, items, true) {

    option_name = optionName;
    value_type = valueType;
    menu_type = menuType;
    min_value = minValue;
    max_value = maxValue;
    step_value = stepValue;
    value_unit = unit;
    refresh();
}

namespace {
#ifdef PPLAY_ENABLE_P2PLAY
    std::string embeddedUrl(PPLAYConfig *config, int network) {
        const int port = config->getOption(PPLAYConfig::networkPortOption(network))->getInteger();
        return "http://127.0.0.1:" + std::to_string(port);
    }
#endif

#ifdef PPLAY_ENABLE_P2PLAY
    void syncEmbeddedPort(PPLAYConfig *config, const std::string &optionName) {
        const int network = PPLAYConfig::networkOf(optionName, "_HTTP_PORT");
        if (network > 0) config->setNetworkUrl(network, embeddedUrl(config, network));
    }
#endif

#ifdef PPLAY_ENABLE_P2PLAY
    void restartEmbeddedService(const std::string &optionName) {
        int network = PPLAYConfig::networkOf(optionName, "_HTTP_PORT");
        if (network <= 0) network = PPLAYConfig::networkOf(optionName, "_LOOPBACK_ONLY");
        if (network <= 0) network = PPLAYConfig::networkOf(optionName, "_INSTANCE");
        if (network <= 0) network = PPLAYConfig::networkOf(optionName, "_TYPE");
        if (network > 0 && pplay::Io::get() != nullptr) pplay::Io::get()->forgetNetworks();
    }
#endif

    std::string formatTimeMMSS(float seconds) {
        int min = static_cast<int>(seconds) / 60;
        int sec = static_cast<int>(std::round(seconds)) % 60;
        std::ostringstream oss;
        oss << min << ":" << std::setfill('0') << std::setw(2) << sec;
        return oss.str();
    }
}

std::string MenuMainOptionsSubmenu::formatValue(float value) const {
    std::ostringstream oss;

    if (PPLAYConfig::networkOf(option_name, "_TIMEOUT") > 0) {
        return formatTimeMMSS(value);
    }

    if (value_type == ValueType::Float) {
        int precision =
                (step_value - std::floor(step_value) > 0.0f) && (std::fmod(step_value * 10.0f, 1.0f) > 0.0f) ? 2 : 1;
        oss << std::fixed << std::setprecision(precision) << value;
    } else {
        oss << (int) value;
    }

    if (!value_unit.empty()) {
        oss << " " << pplay::tr(value_unit);
    }

    return oss.str();
}

float MenuMainOptionsSubmenu::getCurrentValue() const {
    auto *option = main->getConfig()->getOption(option_name);
    if (option->getType() == c2d::config::Option::Type::String) {
        const std::string stringValue = option->getString();
        char *end = nullptr;
        const float value = std::strtof(stringValue.c_str(), &end);
        if (end != stringValue.c_str()) {
            return value;
        }
    }

    if (value_type == ValueType::Float) {
        return option->getFloat();
    }

    return (float) option->getInteger();
}

void MenuMainOptionsSubmenu::setCurrentValue(float value) {
    value = std::max(min_value, std::min(value, max_value));

    auto *option = main->getConfig()->getOption(option_name);
    if (value_type == ValueType::Float) {
        option->setType(c2d::config::Option::Type::Float);
        option->setFloat(value);
    } else {
        option->setType(c2d::config::Option::Type::Integer);
        option->setInteger((int) value);
    }
}

void MenuMainOptionsSubmenu::updateSelectionHighlight() {
    if (menu_type == MenuType::Adjust) {
        return;
    }

    if (menu_type == MenuType::TextInput && !buttons.empty()) {
        buttons[0]->item.name = main->getConfig()->getOption(option_name)->getString();
        if (PPLAYConfig::networkOf(option_name, "") > 0) {
            buttons[0]->item.name = PPLAYConfig::withoutCredentials(buttons[0]->item.name);
        }
        if (buttons[0]->item.name.empty()) {
            buttons[0]->item.name = "<empty>";
        }
        buttons[0]->refreshText();
        showCurrent(buttons[0]);
        return;
    }

    if (option_name.empty()) {
        return;
    }

    if (value_type == ValueType::Integer) {
        const int value = (int) getCurrentValue();
        for (auto btn: buttons) {
            if (btn->item.id == value) {
                showCurrent(btn);
                break;
            }
        }
    } else if (value_type == ValueType::String) {
        // an empty value: none of them (the items without a value)
        std::string value = main->getConfig()->getOption(option_name)->getString();
        if (!value.empty()) {
            setSelection(value);
        }
    }
}

std::string MenuMainOptionsSubmenu::currentText() {
    auto *option = main->getConfig()->getOption(option_name);
    if (menu_type == MenuType::TextInput) {
        std::string value = option->getString();
        if (PPLAYConfig::networkOf(option_name, "") > 0) {
            value = PPLAYConfig::withoutCredentials(value);
        }
        return value.empty() ? pplay::tr("<empty>") : Utility::endsWith(option_name, "_PASSWORD") ? "******" : value;
    }
    if (menu_type == MenuType::Adjust) {
        float value = getCurrentValue();
        return value == 0 && !zeroLabel.empty() ? pplay::tr(zeroLabel) : formatValue(value);
    }
    for (auto *button: buttons) {
        if (value_type == ValueType::Integer ? button->item.id == (int) getCurrentValue()
                                             : (Utility::toLower(button->item.name) == Utility::toLower(option->getString())
                                                || Utility::toLower(button->item.data_str)
                                                           == Utility::toLower(option->getString()))) {
            return button->item.text();
        }
    }
    return option->getString();
}

float MenuMainOptionsSubmenu::sliderPart() const {
    if (menu_type != MenuType::Adjust || max_value <= min_value) {
        return -1;
    }
    return std::min(1.0f, std::max(0.0f, (getCurrentValue() - min_value) / (max_value - min_value)));
}

bool MenuMainOptionsSubmenu::setSliderPart(float part) {
    if (menu_type != MenuType::Adjust || max_value <= min_value) {
        return false;
    }
    const float value = min_value + std::max(0.0f, std::min(1.0f, part)) * (max_value - min_value);
    const float steps = std::round((value - min_value) / step_value);
    const float snapped = min_value + steps * step_value;
    const float oldValue = getCurrentValue();
    if (std::fabs(oldValue - snapped) < 0.001f) {
        return true;
    }
    setCurrentValue(snapped);
    refresh();
    return true;
}

void MenuMainOptionsSubmenu::finishSliderChange() {
    if (menu_type == MenuType::Adjust) {
        if (option_name == OPT_SUB_POSITION) {
            // PlayerOSD applies the live pixel offset; avoid reapplying unrelated config.
            flushConfigSave(true);
            return;
        }
        syncEmbeddedPort(main->getConfig(), option_name);
        main->getConfig()->save();
        main->applyConfig();
        restartEmbeddedService(option_name);
        return;
    }
    // A category row delegates its slider to the currently selected child Adjust menu.
    if (option_name.empty() && index >= 0 && index < (int) buttons.size()) {
        auto *child = main->getMenuMain()->getMenuMainOptionsSubmenu(buttons[index]->item.name);
        if (child != nullptr && child->menu_type == MenuType::Adjust) {
            child->finishSliderChange();
        }
    }
}

void MenuMainOptionsSubmenu::onOptionSliderEnd(MenuItem *item) {
    if (menu_type == MenuType::Adjust) {
        finishSliderChange();
    } else if (option_name.empty()) {
        auto *submenu = main->getMenuMain()->getMenuMainOptionsSubmenu(item->name);
        if (submenu != nullptr) {
            submenu->finishSliderChange();
        }
    }
}

bool MenuMainOptionsSubmenu::onOptionSlider(MenuItem *item, float part) {
    if (menu_type == MenuType::Adjust) {
        return setSliderPart(part);
    }
    if (option_name.empty()) {
        auto *submenu = main->getMenuMain()->getMenuMainOptionsSubmenu(item->name);
        if (submenu == nullptr || !submenu->setSliderPart(part)) {
            return false;
        }
        // This row owns the visible slider/value, while the child owns the setting.
        // Copy the live value back before Menu::onInput refreshes this button.
        item->value = submenu->currentText();
        item->slider = submenu->sliderPart();
        return true;
    }
    return false;
}

std::string MenuMainOptionsSubmenu::previewSliderValue(float part) {
    if (menu_type != MenuType::Adjust || max_value <= min_value || step_value <= 0.0f) {
        return currentText();
    }
    const float clamped = std::max(0.0f, std::min(1.0f, part));
    const float raw = min_value + clamped * (max_value - min_value);
    const float steps = std::round((raw - min_value) / step_value);
    const float value = min_value + steps * step_value;
    return value == 0 && !zeroLabel.empty() ? pplay::tr(zeroLabel) : formatValue(value);
}

std::string MenuMainOptionsSubmenu::onOptionSliderPreview(MenuItem *item, float part) {
    MenuMainOptionsSubmenu *target = this;
    if (menu_type != MenuType::Adjust && option_name.empty()) {
        target = main->getMenuMain()->getMenuMainOptionsSubmenu(item->name);
    }
    return target != nullptr ? target->previewSliderValue(part) : (item != nullptr ? item->value : std::string());
}

bool MenuMainOptionsSubmenu::resetSliderToDefault() {
    if (menu_type != MenuType::Adjust || option_name.empty() || max_value <= min_value) {
        return false;
    }
    const float value = main->getConfig()->getDefaultNumber(option_name, getCurrentValue());
    setCurrentValue(value);
    if (option_name == OPT_SUB_POSITION) {
        scheduleConfigSave();
        refresh();
        return true;
    }
    syncEmbeddedPort(main->getConfig(), option_name);
    main->getConfig()->save();
    main->applyConfig();
    restartEmbeddedService(option_name);
    refresh();
    return true;
}

void MenuMainOptionsSubmenu::onOptionSliderReset(MenuItem *item) {
    if (menu_type == MenuType::Adjust) {
        resetSliderToDefault();
        return;
    }
    if (option_name.empty()) {
        auto *submenu = main->getMenuMain()->getMenuMainOptionsSubmenu(item->name);
        if (submenu != nullptr && submenu->resetSliderToDefault()) {
            refreshValues();
        }
    }
}

bool MenuMainOptionsSubmenu::step(int direction) {
    if (menu_type == MenuType::TextInput || buttons.empty()) {
        return false;
    }
    if (menu_type == MenuType::Adjust) {
        // the "-" / "+" items
        MenuItem change("", "", MenuItem::Position::Top, direction);
        onOptionSelection(&change);
        return true;
    }
    std::string current = currentText();
    int count = (int) buttons.size(), index = 0;
    for (int i = 0; i < count; i++) {
        if (buttons[i]->item.text() == current) {
            index = i;
        }
    }
    for (int i = 1; i < count; i++) {
        // a held key stops at the last value
        if (pplay::InputMap::isRepeat() && (index + direction * i < 0 || index + direction * i >= count)) {
            return false;
        }
        MenuButton *next = buttons[(index + direction * i + count * i) % count];
        if (next->item.selectable && next->item.position == MenuItem::Position::Top) {
            onOptionSelection(&next->item);
            return true;
        }
    }
    return false;
}

void MenuMainOptionsSubmenu::refreshValues() {
    // (the main menu still being made)
    if (hasOption() || main->getMenuMain() == nullptr) {
        return;
    }
    // the Auto ones: shown with the Auto setting only
    PPLAYConfig *config = main->getConfig();
    bool qualityAuto = config->getOption(OPT_VIDEO_QUALITY)->getInteger() == 3;
    bool decoderAuto = false;
#ifdef PPLAY_HW_DECODING
    decoderAuto = config->getOption(OPT_HW_DECODING)->getInteger() == 2;
#endif
    bool changed = false;
    for (auto *button: buttons) {
        auto *sub = main->getMenuMain()->getMenuMainOptionsSubmenu(button->item.name);
        bool option = sub != nullptr && sub->hasOption();
        if (option) {
            button->item.value = sub->currentText();
            button->item.slider = sub->sliderPart();
            button->item.opens = button->item.name == "Edit files";
        } else if (sub != nullptr) {
            // Keep any explicit value supplied by server-backed settings rows.
            // These rows are not local config options and have no matching child submenu.
            button->item.slider = -1;
            button->item.opens = true;
        }
        button->refreshValue();
        const std::string &key = sub != nullptr ? sub->getOptionName() : "";
        bool shown = true;
        const std::string &name = button->item.name;
        bool up = Utility::endsWith(name, " up"), down = Utility::endsWith(name, " down");
        int network = name.rfind("Network ", 0) == 0 ? std::atoi(name.c_str() + strlen("Network ")) : 0;
        if (sub == nullptr && (up || down) && network > 0) {
            // not past an end
            shown = up ? network > 1 : network < config->getNetworkCount();
        #ifdef PPLAY_ENABLE_P2PLAY
} else if (network > 0 && (Utility::endsWith(name, " port") || Utility::endsWith(name, " loopback"))) {
            const auto type = pplay::Io::parseNetworkType(
                    config->getOption(PPLAYConfig::networkTypeOption(network))->getString());
            const bool builtIn = config->getOption(PPLAYConfig::networkInstanceOption(network))->getString() == "Built-in";
            shown = type == pplay::Io::NetworkType::P2Play && builtIn;
        }
#endif else if (network > 0 && Utility::endsWith(name, " share")) {
            const bool builtIn = config->getOption(PPLAYConfig::networkInstanceOption(network))->getString() == "Built-in";
            const std::string externalUrl =
                config->getOption(PPLAYConfig::networkExternalUrlOption(network))->getString();
            // A built-in server can only be shared through its externally reachable address.
            shown = !builtIn || !externalUrl.empty();
        } else if (network > 0 && Utility::endsWith(name, " tls")) {
            // https only
            shown = Utility::startWith(config->getOption(PPLAYConfig::networkOption(network))->getString(), "https://");
        } else if (network > 0 && (Utility::endsWith(name, " sync") || Utility::endsWith(name, " smb"))) {
            pplay::Io::NetworkType type =
                    pplay::Io::parseNetworkType(config->getOption(PPLAYConfig::networkTypeOption(network))->getString());
            const std::string url = config->getOption(PPLAYConfig::networkOption(network))->getString();
            const bool smb = type == pplay::Io::NetworkType::Smb ||
                pplay::Io::get()->getDeviceType(url) == pplay::Io::DeviceType::Smb;
            shown = Utility::endsWith(name, " sync") ? type == pplay::Io::NetworkType::TorrServe
                                                             || type == pplay::Io::NetworkType::TorrServeSilo
                                                     : smb;
        #ifdef PPLAY_ENABLE_P2PLAY
} else if (network > 0 && Utility::endsWith(name, " buffer")) {
            const auto type = pplay::Io::parseNetworkType(
                config->getOption(PPLAYConfig::networkTypeOption(network))->getString());
            const std::string url = config->getOption(PPLAYConfig::networkOption(network))->getString();
            const bool builtIn = pplay::Io::get()->isEmbeddedNetwork(url) ||
                type == pplay::Io::NetworkType::P2PlayEmbedded;
            shown = !builtIn && type != pplay::Io::NetworkType::Smb &&
                pplay::Io::get()->getDeviceType(url) != pplay::Io::DeviceType::Smb;
        }
#endif else if (network > 0 && (Utility::endsWith(name, " users") ||
                                   Utility::endsWith(name, " server cache") ||
                                   Utility::endsWith(name, " server storage") ||
                                   Utility::endsWith(name, " server bittorrent") ||
                                   Utility::endsWith(name, " server covers") ||
                                   Utility::endsWith(name, " server MediaMesh"))) {
            const auto type = pplay::Io::parseNetworkType(
                    config->getOption(PPLAYConfig::networkTypeOption(network))->getString());
            shown = type == pplay::Io::NetworkType::P2Play ||
                    type == pplay::Io::NetworkType::P2PlayEmbedded;
        #ifdef PPLAY_ENABLE_P2PLAY
} else if (network > 0 && Utility::endsWith(name, " instance")) {
            shown = pplay::Io::parseNetworkType(
                    config->getOption(PPLAYConfig::networkTypeOption(network))->getString()) == pplay::Io::NetworkType::P2Play;
        }
#endif else if (network > 0 && Utility::endsWith(name, " owner password")) {
            shown = pplay::Io::get()->isEmbeddedNetwork(
                    config->getOption(PPLAYConfig::networkOption(network))->getString());
        } else if (network > 0 && Utility::endsWith(name, " url")) {
            shown = !pplay::Io::get()->isEmbeddedNetwork(
                    config->getOption(PPLAYConfig::networkOption(network))->getString());
        } else if (network > 0 && Utility::endsWith(name, " search")) {
            button->item.value.clear();
            button->item.opens = true;
            button->refreshValue();
            const auto type = pplay::Io::parseNetworkType(
                    config->getOption(PPLAYConfig::networkTypeOption(network))->getString());
            shown = !pplay::Io::get()->isEmbeddedNetwork(
                        config->getOption(PPLAYConfig::networkOption(network))->getString()) &&
                    pplay::Discovery::supports(type);
        } else if (network > 0 && Utility::endsWith(name, " user")) {
            const auto type = pplay::Io::parseNetworkType(
                    config->getOption(PPLAYConfig::networkTypeOption(network))->getString());
            shown = !pplay::Io::get()->isEmbeddedNetwork(
                        config->getOption(PPLAYConfig::networkOption(network))->getString()) &&
                    type != pplay::Io::NetworkType::Dlna;
        } else if (network > 0 && Utility::endsWith(name, " token")) {
            // Optional cached token for a TorrServer that probes as Silo.
            shown = pplay::Io::parseNetworkType(config->getOption(PPLAYConfig::networkTypeOption(network))->getString()) ==
                    pplay::Io::NetworkType::TorrServe;
        } else if (network > 0 && Utility::endsWith(name, " password")) {
            // The built-in instance authenticates as owner with its separate password field.
            const auto type = pplay::Io::parseNetworkType(
                    config->getOption(PPLAYConfig::networkTypeOption(network))->getString());
            shown = type != pplay::Io::NetworkType::Dlna &&
                    !pplay::Io::get()->isEmbeddedNetwork(config->getOption(PPLAYConfig::networkOption(network))->getString());
        } else if (network > 0 && Utility::endsWith(name, " user")) {
            const auto type = pplay::Io::parseNetworkType(
                    config->getOption(PPLAYConfig::networkTypeOption(network))->getString());
            shown = type != pplay::Io::NetworkType::Dlna &&
                    !pplay::Io::get()->isEmbeddedNetwork(config->getOption(PPLAYConfig::networkOption(network))->getString());
        } else if (key == OPT_AUTO_DROPS || key == OPT_AUTO_DROPS_TIME || key == OPT_AUTO_QUALITY_DELAY) {
            shown = qualityAuto;
        } else if (key == OPT_AUTO_HW_RETRY || key == OPT_AUTO_HW_RETRIES) {
            shown = decoderAuto;
        } else if (key == OPT_AUTO_SWITCH_PAUSE) {
            shown = qualityAuto || decoderAuto;
        }
        if (button->item.enabled != shown) {
            button->item.enabled = shown;
            button->item.selectable = shown;
            changed = true;
        }
    }
    if (changed) {
        fit();
        if (!isButtonSelectable(index)) {
            reset();
        }
        updateScroll();
        updateSelectionHighlight();
    }
}

bool MenuMainOptionsSubmenu::onOptionChange(MenuItem *item, int direction) {
    if (hasOption()) {
        return false;
    }
    auto *sub = main->getMenuMain()->getMenuMainOptionsSubmenu(item->name);
    if (sub == nullptr || !sub->hasOption() || !sub->step(direction)) {
        return false;
    }
    refreshValues();
    return true;
}

void MenuMainOptionsSubmenu::refresh() {
    if (menu_type == MenuType::Adjust && buttons.size() >= 3) {
        hideCurrent();
        buttons[0]->item.name = pplay::tr("Value") + ": " + formatValue(getCurrentValue());
        buttons[0]->refreshText();
        std::string stepStr = formatValue(step_value);
        if (stepStr[0] == '+' || stepStr[0] == '-') {
            stepStr = stepStr.substr(1);
        }
        buttons[1]->item.name = "-" + stepStr;
        buttons[1]->refreshText();
        buttons[2]->item.name = "+" + stepStr;
        buttons[2]->refreshText();
        return;
    }

    // shown on the current value only (none in groups / categories)
    hideCurrent();
    refreshValues();

    updateSelectionHighlight();
}

void MenuMainOptionsSubmenu::setSelection(const std::string &name) {
    for (auto btn: buttons) {
        if (Utility::toLower(btn->item.name) == Utility::toLower(name)
            || Utility::toLower(btn->item.data_str) == Utility::toLower(name)) {
            showCurrent(btn);
        }
    }
}

bool MenuMainOptionsSubmenu::editTextValue() {
    PPLAYConfig *config = main->getConfig();
    auto *option = config->getOption(option_name);
    // a network url: shown without its user and password (their own options)
    int url = PPLAYConfig::networkOf(option_name, "");
    const int portNetwork = PPLAYConfig::networkOf(option_name, "_HTTP_PORT");
    const std::string oldValue = portNetwork > 0 ? std::to_string(option->getInteger())
                             : url > 0 ? PPLAYConfig::withoutCredentials(option->getString()) : option->getString();
    std::string newValue = oldValue;

    if (!main->editText(title->getString(), newValue) || newValue == oldValue) {
        return false;
    }

    if (portNetwork > 0) {
        char *end = nullptr;
        const long port = std::strtol(newValue.c_str(), &end, 10);
        if (end == newValue.c_str() || *end != '\0' || port < 1 || port > 65535) {
            main->getStatus()->show("Error", pplay::tr("Port must be between 1 and 65535."));
            return false;
        }
        option->setType(c2d::config::Option::Type::Integer);
        option->setInteger(static_cast<int>(port));
        syncEmbeddedPort(config, option_name);
        config->save();
        main->applyConfig();
        restartEmbeddedService(option_name);
        refresh();
        return true;
    }

    option->setType(c2d::config::Option::Type::String);
    if (url > 0) {
        config->setNetworkUrl(url, newValue);
    } else {
        option->setString(newValue);
        int network = std::max(PPLAYConfig::networkOf(option_name, "_USER"),
                               PPLAYConfig::networkOf(option_name, "_PASSWORD"));
        if (network > 0) {
            config->updateNetworkCredentials(network);
        }
    }
    config->save();
    pplay::Utility::log(pplay::Utility::LogLevel::Info,
                        "Options: " + option_name + " changed from " + oldValue + " to " + newValue);
    main->applyConfig();
    refresh();
    return true;
}

void MenuMainOptionsSubmenu::onOptionSelection(MenuItem *item) {
    if (menu_type == MenuType::TextInput) {
        editTextValue();
        return;
    }
#ifdef PPLAY_ENABLE_P2PLAY

    if (option_name.empty()) {
        // The P2Play server's engine settings are fetched when the group opens and
        // updated through its owner-only native API, not copied into local config.
        if (key.rfind("Network ", 0) == 0 &&
            (Utility::endsWith(item->name, " server cache") ||
             Utility::endsWith(item->name, " server storage") ||
             Utility::endsWith(item->name, " server bittorrent") ||
             Utility::endsWith(item->name, " server covers") ||
             Utility::endsWith(item->name, " server MediaMesh"))) {
            const int network = std::atoi(key.c_str() + strlen("Network "));
            const std::string section = Utility::endsWith(item->name, " server cache") ? "cache" :
                                        Utility::endsWith(item->name, " server storage") ? "storage" :
                                        Utility::endsWith(item->name, " server bittorrent") ? "bittorrent" :
                                        Utility::endsWith(item->name, " server covers") ? "covers" : "MediaMesh";
            main->getMenuMain()->showNetworkEngineSettings(network, section, this);
            return;
        }
        // Selecting a server setting opens a small editor, then refreshes the same group.#ifdef PPLAY_ENABLE_P2PLAY

        if (key.rfind("Network ", 0) == 0 && key.find(" server ") != std::string::npos &&
            !item->data_str.empty()) {
            const int network = std::atoi(key.c_str() + strlen("Network "));
            const std::string context = main->getConfig()->getOption(PPLAYConfig::networkOption(network))->getString();
            const int timeout = main->getConfig()->getOption(PPLAYConfig::networkTimeoutOption(network))->getInteger();
            if (pplay::Io::get()->isEmbeddedNetwork(context)) {
                pplay::Io::get()->setCurrentNetwork(network);#ifdef PPLAY_ENABLE_P2PLAY

                if (!pplay::Io::get()->waitUntilEmbeddedReady(timeout)) {
                    main->getStatus()->show("Error", pplay::tr("Embedded P2Play did not become ready; check the owner password."));
                    return;
                }
#endif
            }
            pplay::P2Play::EngineSettings settings;
            std::string error;
            if (!pplay::P2Play::getEngineSettings(context, timeout, &settings, &error)) {
                main->getStatus()->show("Error", error);
                return;
            }
            const std::string setting = item->data_str;
            std::string valueJson;
            bool restartRequired = false;
            // Boolean server options are one-tap switches. The row text is rebuilt
            // from the server response below, so it immediately reflects On / Off
            // without opening a second modal dialog.
            auto boolValue = [&](bool current) {
                valueJson = current ? "false" : "true";
                return true;
            };
            auto integerValue = [&](int64_t current, const char *prompt, int64_t multiplier = 1,
                                     int64_t minimum = 0, int64_t maximum = 1000000000) {
                std::string input = std::to_string(current / multiplier);
                if (!main->editText(pplay::tr(prompt), input)) return false;
                char *end = nullptr;
                errno = 0;
                const long long parsed = std::strtoll(input.c_str(), &end, 10);
                if (input.empty() || end == input.c_str() || *end != '\0' || errno == ERANGE ||
                    parsed < minimum || parsed > maximum) {
                    main->getStatus()->show("Error", pplay::tr("Enter a whole number in the supported range"));
                    return false;
                }
                const int64_t value = static_cast<int64_t>(parsed) * multiplier;
                valueJson = std::to_string(value);
                return true;
            };
            auto rateValue = [&](int64_t current, const char *prompt) {
                std::ostringstream initial;
                initial << std::fixed << std::setprecision(2)
                        << (static_cast<double>(current) * 8192.0 / 1000000.0);
                std::string input = initial.str();
                if (!main->editText(pplay::tr(prompt), input)) return false;
                char *end = nullptr;
                errno = 0;
                const double megabits = std::strtod(input.c_str(), &end);
                if (input.empty() || end == input.c_str() || *end != '\0' || errno == ERANGE ||
                    !std::isfinite(megabits) || megabits < 0.0 || megabits > 8192000.0) {
                    main->getStatus()->show("Error", pplay::tr("Enter a non-negative Mbit/s value in the supported range"));
                    return false;
                }
                const int64_t kibibytesPerSecond = static_cast<int64_t>(
                    std::llround(megabits * 1000000.0 / 8192.0));
                if (kibibytesPerSecond > 1000000000LL) {
                    main->getStatus()->show("Error", pplay::tr("Rate limit is outside the supported range"));
                    return false;
                }
                valueJson = std::to_string(kibibytesPerSecond);
                return true;
            };
            bool edited = false;
            std::string updateSetting = setting;
            auto proxySettingsJson = [&](bool enabled, const std::string &host, int port) {
                return nlohmann::json{{"Enabled", enabled}, {"Host", host}, {"Port", port}}.dump();
            };
            auto parseProxyEndpoint = [&](const std::string &endpoint, std::string &host, int &port) {
                const size_t colon = endpoint.rfind(':');
                if (colon == std::string::npos || colon == 0 || colon + 1 == endpoint.size() ||
                    endpoint.find(':') != colon) return false;
                char *end = nullptr;
                const long parsedPort = std::strtol(endpoint.c_str() + colon + 1, &end, 10);
                host = endpoint.substr(0, colon);
                int octets = 0;
                bool numeric = true;
                size_t start = 0;
                while (start < host.size()) {
                    const size_t dot = host.find('.', start);
                    const std::string octet = host.substr(start, dot == std::string::npos ? dot : dot - start);
                    if (octet.empty() || octet.size() > 3 ||
                        !std::all_of(octet.begin(), octet.end(), [](unsigned char ch) { return ch >= '0' && ch <= '9'; }) ||
                        std::atoi(octet.c_str()) > 255) numeric = false;
                    ++octets;
                    if (dot == std::string::npos) break;
                    start = dot + 1;
                }
                if (!numeric || octets != 4 || end == endpoint.c_str() + colon + 1 ||
                    *end != '\0' || parsedPort < 1 || parsedPort > 65535) return false;
                port = static_cast<int>(parsedPort);
                return true;
            };
            if (setting == "PublisherProxyEnabled") {
                std::string host = settings.proxyHost;
                int port = settings.proxyPort;
                if (!settings.proxyEnabled && host.empty()) {
                    std::string endpoint;
                    if (!main->editText(pplay::tr("SOCKS5 proxy IPv4:port"), endpoint)) return;
                    if (!parseProxyEndpoint(endpoint, host, port)) {
                        main->getStatus()->show("Error", pplay::tr("Enter a numeric IPv4 address and port"));
                        return;
                    }
                }
                updateSetting = "PublisherProxy";
                valueJson = proxySettingsJson(!settings.proxyEnabled, host, port);
                edited = !host.empty();
            } else if (setting == "PublisherProxyEndpoint") {
                std::string endpoint = settings.proxyHost.empty() ? "" :
                    settings.proxyHost + ":" + std::to_string(settings.proxyPort);
                std::string host;
                int port = 0;
                if (!main->editText(pplay::tr("SOCKS5 proxy IPv4:port"), endpoint)) return;
                if (!parseProxyEndpoint(endpoint, host, port)) {
                    main->getStatus()->show("Error", pplay::tr("Enter a numeric IPv4 address and port"));
                    return;
                }
                updateSetting = "PublisherProxy";
                valueJson = proxySettingsJson(settings.proxyEnabled, host, port);
                edited = true;
            } else if (setting == "PublisherProxyCredentials") {
                std::string username, password;
                if (!main->editText(pplay::tr("SOCKS5 username"), username) || username.empty()) return;
                if (!main->editText(pplay::tr("SOCKS5 password"), password) || password.empty()) return;
                nlohmann::json proxy = {{"Enabled", settings.proxyEnabled}, {"Host", settings.proxyHost},
                                        {"Port", settings.proxyPort}, {"Username", username},
                                        {"Password", password}};
                updateSetting = "PublisherProxy";
                valueJson = proxy.dump();
                edited = true;
            } else if (setting == "PublisherProxyClearCredentials") {
                nlohmann::json proxy = {{"Enabled", settings.proxyEnabled}, {"Host", settings.proxyHost},
                                        {"Port", settings.proxyPort}, {"Username", ""}, {"Password", ""}};
                updateSetting = "PublisherProxy";
                valueJson = proxy.dump();
                edited = true;
            } else if (setting == "UseDisk") edited = boolValue(settings.useDisk);
            else if (setting == "DiskCacheEnabled") edited = boolValue(settings.diskCacheEnabled);
            else if (setting == "DisableUpload") edited = boolValue(settings.disableUpload);
            else if (setting == "DisableTCP") edited = boolValue(settings.disableTcp);
            else if (setting == "DisableUTP") edited = boolValue(settings.disableUtp);
            else if (setting == "DisableDHT") edited = boolValue(settings.disableDht);
            else if (setting == "DisablePEX") edited = boolValue(settings.disablePex);
            else if (setting == "EnableIPv6") edited = boolValue(settings.enableIpv6);
            else if (setting == "EnableLPD") edited = boolValue(settings.enableLsd);
            else if (setting == "LPDIPv6") edited = boolValue(settings.enableLsdIpv6);
            else if (setting == "ForceEncrypt") edited = boolValue(settings.forceEncrypt);
            else if (setting == "AllowPrivateDhtNodes") edited = boolValue(settings.allowPrivateDhtNodes);
            else if (setting == "DisableUPNP") edited = boolValue(settings.disableUpnp);
            else if (setting == "CoverFiles") edited = boolValue(settings.coverFiles);
            else if (setting == "CoverEmbedded") edited = boolValue(settings.coverEmbedded);
            else if (setting == "CoverProbe") edited = boolValue(settings.coverProbe);
            else if (setting == "CoverMode") {
                const std::string next = settings.coverMode == "all" ? "library" :
                                         settings.coverMode == "library" ? "off" : "all";
                valueJson = nlohmann::json(next).dump();
                edited = true;
            }
            else if (setting == "DisableMeshDirectory") edited = boolValue(settings.disableMeshDirectory);
            else if (setting == "TorrentsSavePath" || setting == "P2PDhtBootstrap") {
                std::string path = setting == "TorrentsSavePath" ? settings.savePath : settings.dhtBootstrap;
                const char *prompt = setting == "TorrentsSavePath"
                                     ? "Torrent storage path (empty = default)"
                                     : "Public DHT bootstrap nodes (host:port,...; empty = built-in list)";
                edited = main->editText(pplay::tr(prompt), path);
                if (edited) valueJson = nlohmann::json(path).dump();
            } else if (setting == "CacheSize") {
                edited = integerValue(settings.cacheSize, "RAM cache size in MiB", 1024ll * 1024, 16, 8192);
            } else if (setting == "CacheTtlDays") {
                edited = integerValue(settings.cacheTtlDays, "Metadata/query cache TTL in days", 1, 1, 3650);
            } else if (setting == "DiskCacheSize") {
                edited = integerValue(settings.diskCacheSize, "Disk cache size in MiB", 1024ll * 1024, 256, 2097152);
            } else if (setting == "ReaderReadAHead") {
                edited = integerValue(settings.readAhead, "Read-ahead cache (5–100%)", 1, 5, 100);
            } else if (setting == "PreloadCache") {
                edited = integerValue(settings.preloadCache, "Preload cache (0–100%)", 1, 0, 100);
            } else if (setting == "PeersListenPort") {
                edited = integerValue(settings.listenPort, "BitTorrent port (0 = random)", 1, 0, 65535);
            } else if (setting == "TorrentDisconnectTimeout") {
                edited = integerValue(settings.disconnectTimeout, "Idle torrent timeout in seconds", 1, 5, 86400);
            } else if (setting == "ConnectionsLimit") {
                edited = integerValue(settings.connectionsLimit, "Connection limit", 1, 5, 1000);
            } else if (setting == "DownloadRateLimit") {
                edited = rateValue(settings.downloadRateLimit, "Download limit in Mbit/s (0 = unlimited)");
            } else if (setting == "UploadRateLimit") {
                edited = rateValue(settings.uploadRateLimit, "Upload limit in Mbit/s (0 = unlimited)");
            }
            if (!edited) return;

            auto send = [&](const std::string &keyName, const std::string &jsonValue, bool *restart) {
                return pplay::P2Play::setEngineSetting(context, keyName, jsonValue, timeout, restart, &error);
            };
            // These two storage backends are mutually exclusive on the server.
            bool preparatoryRestart = false;
            if (setting == "UseDisk" && valueJson == "true" && settings.diskCacheEnabled) {
                if (!send("DiskCacheEnabled", "false", &preparatoryRestart)) {
                    main->getStatus()->show("Error", error);
                    return;
                }
            } else if (setting == "DiskCacheEnabled" && valueJson == "true" && settings.useDisk) {
                if (!send("UseDisk", "false", &preparatoryRestart)) {
                    main->getStatus()->show("Error", error);
                    return;
                }
            }
            if (!send(updateSetting, valueJson, &restartRequired)) {
                main->getStatus()->show("Error", error);
                return;
            }
            restartRequired = restartRequired || preparatoryRestart;
            main->getStatus()->show("Info", restartRequired
                    ? pplay::tr("Setting saved; restart the P2Play server to apply it")
                    : pplay::tr("P2Play setting updated"));
            const std::string section = key.substr(key.find(" server ") + strlen(" server "));
            main->getMenuMain()->showNetworkEngineSettings(network, section, returnMenu);
            return;
        }
#endif

        // Share a portable profile. Credentials are only included after the user
        // explicitly chooses this action in the network's settings.
        if (key.rfind("Network ", 0) == 0 && Utility::endsWith(item->name, " share")) {
            const int network = std::atoi(key.c_str() + strlen("Network "));
            auto *config = main->getConfig();
            const std::string type = config->getOption(PPLAYConfig::networkTypeOption(network))->getString();
            const bool builtIn = config->getOption(PPLAYConfig::networkInstanceOption(network))->getString() == "Built-in";
            std::string address = PPLAYConfig::withoutCredentials(
                    config->getOption(PPLAYConfig::networkOption(network))->getString());
            if (builtIn) {
                address = PPLAYConfig::withoutCredentials(
                        config->getOption(PPLAYConfig::networkExternalUrlOption(network))->getString());
                if (address.empty()) {
                    main->showMessage(pplay::tr("Share network"),
                        pplay::tr("Set an external server address before sharing this built-in network."),
                        pplay::tr("OK"));
                    return;
                }
            }
            const std::string name = config->getOption(PPLAYConfig::networkNameOption(network))->getString();
            auto add = [](std::string &target, const std::string &keyName, const std::string &value) {
                target += "&" + keyName + "=" + pplay::Http::escape(value);
            };
            std::string link = "pplay://network?version=1";
            add(link, "type", type);
            add(link, "name", name);
            add(link, "url", address);
            add(link, "user", config->getOption(PPLAYConfig::networkUserOption(network))->getString());
            add(link, "password", config->getOption(PPLAYConfig::networkPasswordOption(network))->getString());
            add(link, "owner", config->getOption(PPLAYConfig::networkOwnerPasswordOption(network))->getString());
            add(link, "token", config->getOption(PPLAYConfig::networkTokenOption(network))->getString());
            add(link, "timeout", config->getOption(PPLAYConfig::networkTimeoutOption(network))->getString());
            add(link, "tls", config->getOption(PPLAYConfig::networkTlsOption(network))->getString());
            add(link, "sync", config->getOption(PPLAYConfig::networkSyncOption(network))->getString());
            add(link, "buffer", config->getOption(PPLAYConfig::networkBufferOption(network))->getString());
#ifdef __SMB2__
            add(link, "smb", config->getOption(PPLAYConfig::networkSmbBufferOption(network))->getString());
#endif
            const std::string shareTitle = pplay::tr("Share network") + ": " + name;
            if (!pplay::Platform::shareText(shareTitle, link)) {
                main->showMessage(shareTitle, link, pplay::tr("OK"));
            }
            return;
        }

        // Network settings -> Users.
        if (item->name.rfind("Network ", 0) == 0 && Utility::endsWith(item->name, " users") &&
            key != item->name) {
            const int network = std::atoi(key.c_str() + strlen("Network "));
            setVisibility(Visibility::Hidden, true);
            main->getMenuMain()->showNetworkUsers(network);
            return;
        }

        // Dynamic list of accounts, with a separated final Add user row.
        if (Utility::endsWith(key, " users")) {
            const int network = std::atoi(key.c_str() + strlen("Network "));#ifdef PPLAY_ENABLE_P2PLAY

            if (item->name == "Add user") {
                std::string username, password;
                if (!main->editText(pplay::tr("New username"), username) || username.empty()) return;
                if (!main->editText(pplay::tr("New password"), password) || password.empty()) return;
                const std::string context = main->getConfig()->getOption(PPLAYConfig::networkOption(network))->getString();
                const int timeout = main->getConfig()->getOption(PPLAYConfig::networkTimeoutOption(network))->getInteger();
                std::string error;
                if (!pplay::P2Play::createUser(context, username, password, 10, timeout, &error)) {
                    main->getStatus()->show("Error", error);
                    return;
                }
                main->getStatus()->show("Info", pplay::tr("User created"));
                setVisibility(Visibility::Hidden, true);
                main->getMenuMain()->showNetworkUsers(network);
                return;
            }
#endif
            if (!item->data_str.empty()) {
                const std::string userId = item->data_str;
                setVisibility(Visibility::Hidden, true);
                main->getMenuMain()->showNetworkUserDetails(network, userId);
            }
            return;
        }

        // Per-user submenu and its Role child submenu.
        const size_t userMarker = key.find(" user ");
        if (userMarker != std::string::npos) {
            const int network = std::atoi(key.c_str() + strlen("Network "));
            std::string suffix = key.substr(userMarker + strlen(" user "));
            const bool roleMenu = Utility::endsWith(suffix, " role");
            const std::string userId = roleMenu ? suffix.substr(0, suffix.size() - strlen(" role")) : suffix;
            const std::string context = main->getConfig()->getOption(PPLAYConfig::networkOption(network))->getString();
            const int timeout = main->getConfig()->getOption(PPLAYConfig::networkTimeoutOption(network))->getInteger();
            std::string error;
#ifdef PPLAY_ENABLE_P2PLAY

            if (roleMenu) {
                if (!pplay::P2Play::setUserRank(context, userId, item->id, timeout, &error)) {
                    main->getStatus()->show("Error", error);
                    return;
                }
                main->getStatus()->show("Info", pplay::tr("Role updated"));
                setVisibility(Visibility::Hidden, true);
                main->getMenuMain()->showNetworkUserDetails(network, userId);
                return;
            }
#endif

            if (item->name == "Change password") {
                std::string password;
                if (!main->editText(pplay::tr("New password"), password) || password.empty()) return;
                if (!pplay::P2Play::updateUserPassword(context, userId, password, timeout, &error)) {
                    main->getStatus()->show("Error", error);
                    return;
                }
                main->getStatus()->show("Info", pplay::tr("Password updated"));
                setVisibility(Visibility::Hidden, true);
                main->getMenuMain()->showNetworkUserDetails(network, userId);
                return;
            }
            if (item->name == "Role") {
                auto *role = main->getMenuMain()->getMenuMainOptionsSubmenu(key + " role");
                if (role != nullptr) {
                    setVisibility(Visibility::Hidden, true);
                    role->setVisibility(Visibility::Visible, true);
                }
                return;
            }
            if (item->name == "Delete user") {
                if (main->showMessage(pplay::tr("Delete user"), title->getString(),
                                      pplay::tr("Delete"), pplay::tr("Cancel")) != c2d::MessageBox::LEFT) return;
                if (!pplay::P2Play::deleteUser(context, userId, timeout, &error)) {
                    main->getStatus()->show("Error", error);
                    return;
                }
                main->getStatus()->show("Info", pplay::tr("User deleted"));
                setVisibility(Visibility::Hidden, true);
                main->getMenuMain()->showNetworkUsers(network);
                return;
            }
            return;
        }

        if (item->name == "Add network") {
            int network = main->getConfig()->addNetwork();
            main->getConfig()->save();
            main->getMenuMain()->updateNetworks();
            setVisibility(Visibility::Hidden, true);
            main->getMenuMain()->showNetwork(network);
            return;
        }
        if (key.rfind("Network ", 0) == 0 && (Utility::endsWith(item->name, " up")
                                               || Utility::endsWith(item->name, " down"))) {
            int network = std::atoi(key.c_str() + strlen("Network "));
            int direction = Utility::endsWith(item->name, " up") ? -1 : 1;
            int other = network + direction;
            if (!main->getConfig()->moveNetwork(network, direction)) {
                return;
            }
            main->renumberNetworks([network, other](int i) { return i == network ? other : i == other ? network : i; });
            main->getConfig()->save();
            main->getMenuMain()->updateNetworks(true);
            // the same network, at its new place
            setVisibility(Visibility::Hidden, true);
            // (at an end: the other way)
            bool end = other == 1 || other == main->getConfig()->getNetworkCount();
            std::string moved = "Network " + std::to_string(other) + ((direction < 0) != end ? " up" : " down");
            main->getMenuMain()->showNetwork(other, moved);
            return;
        }
        if (key.rfind("Network ", 0) == 0 && Utility::endsWith(item->name, " delete")) {
            int network = std::atoi(key.c_str() + strlen("Network "));
            if (main->showMessage(pplay::tr("Delete network"), main->getConfig()->networkName(network),
                                  pplay::tr("Delete"), pplay::tr("Cancel")) != c2d::MessageBox::LEFT) {
                return;
            }
            main->getConfig()->removeNetwork(network);
            main->renumberNetworks([network](int i) { return i == network ? 0 : i > network ? i - 1 : i; });
            main->getConfig()->save();
            main->getMenuMain()->updateNetworks(true);
            setVisibility(Visibility::Hidden, true);
            main->getMenuMain()->showParent(key);
            main->getMenuMain()->getMenuMainOptionsSubmenu("Networks")->select("Add network");
            return;
        }
        if (item->name == "Clear cache") {
            int count = pplay::Utility::clearCache();
            main->getFiler()->clearMediaInfo();
            main->getStatus()->show("Info", pplay::tr("Cache cleared") + ": " + std::to_string(count));
            return;
        }
        if (item->name == "Clear log") {
            pplay::Utility::clearLog();
            main->getStatus()->show("Info", pplay::tr("Log cleared"));
            return;
        }
        if (item->name == "View log") {
            main->getLogView()->show();
            return;
        }
        if (item->name == "Edit files") {
            setVisibility(Visibility::Hidden, true);
            main->getMenuMain()->getFileEditor()->setVisibility(Visibility::Visible);
            return;
        }
        auto *submenu = main->getMenuMain()->getMenuMainOptionsSubmenu(item->name);
        // a slider: changed with left / right only
        if (submenu != nullptr && submenu->menu_type != MenuType::Adjust) {
            submenu->setReturnMenu(this);
            setVisibility(Visibility::Hidden, true);
            submenu->setVisibility(Visibility::Visible, true);
        }
        return;
    }
#endif

    if (menu_type == MenuType::Adjust) {
        if (item->id != 0) {
            const std::string oldValue = formatValue(getCurrentValue());
            setCurrentValue(getCurrentValue() + ((float) item->id * step_value));
            syncEmbeddedPort(main->getConfig(), option_name);
            main->getConfig()->save();
            pplay::Utility::log(pplay::Utility::LogLevel::Info, "Options: " + option_name + " changed from " + oldValue
                                                                        + " to " + formatValue(getCurrentValue()));
            if (option_name == OPT_SUB_POSITION) {
                // The OSD reads the live config value. Persist after input settles,
                // rather than writing and reinitializing the whole app on each repeat.
                scheduleConfigSave();
                refresh();
                return;
            }
            main->getConfig()->save();
            main->applyConfig();
            restartEmbeddedService(option_name);
            refresh();
        }
        return;
    }

    if (value_type == ValueType::Integer) {
        auto *option = main->getConfig()->getOption(option_name);
        const std::string oldValue = option->getString();
        option->setType(c2d::config::Option::Type::Integer);
        option->setInteger(item->id);
        syncEmbeddedPort(main->getConfig(), option_name);
        main->getConfig()->save();
        if (option_name == OPT_LOG_LEVEL) {
            if (item->id != (int) pplay::Utility::LogLevel::Off) {
                pplay::Utility::setLogLevel((pplay::Utility::LogLevel) item->id);
            }
            pplay::Utility::log(pplay::Utility::LogLevel::Info,
                                "Options: " + option_name + " changed from " + oldValue + " to " + option->getString());
            if (item->id == (int) pplay::Utility::LogLevel::Off) {
                pplay::Utility::setLogLevel(pplay::Utility::LogLevel::Off);
            }
        } else {
            pplay::Utility::log(pplay::Utility::LogLevel::Info,
                                "Options: " + option_name + " changed from " + oldValue + " to " + option->getString());
        }
        main->applyConfig();
        restartEmbeddedService(option_name);
        refresh();
        return;
    }

#ifdef __SWITCH__
    if (option_name == OPT_CPU_BOOST) {
        if (item->name == "Enabled") {
            pplay::Utility::setCpuClock(pplay::Utility::CpuClock::Max);
        } else {
            pplay::Utility::setCpuClock(pplay::Utility::CpuClock::Min);
        }
    }
#endif
    if (isSearch()) {
        if (item->name == "Search again") {
            showSearch(true);
            return;
        }
        if (item->data_str.empty()) {
            return;
        }
        // its url, its name (an unnamed network)
        int network = std::atoi(key.c_str() + strlen("Network "));
        auto *url = main->getConfig()->getOption(option_name);
        auto *name = main->getConfig()->getOption(PPLAYConfig::networkNameOption(network));
        url->setType(c2d::config::Option::Type::String);
        main->getConfig()->setNetworkUrl(network, item->data_str);
        if (name->getString().empty() || name->getString() == "Network " + std::to_string(network)) {
            name->setType(c2d::config::Option::Type::String);
            name->setString(item->name);
        }
        main->getConfig()->save();
        pplay::Utility::log(pplay::Utility::LogLevel::Info, "Options: " + option_name + " set to " + item->data_str);
        main->applyConfig();
        setVisibility(Visibility::Hidden, true);
        main->getMenuMain()->showParent(key);
        return;
    }

    auto *option = main->getConfig()->getOption(option_name);
    const std::string oldValue = option->getString();
    // the item value, if any (accent color, track languages), or its name
    std::string newValue = item->data_str.empty() ? item->name : item->data_str;
#ifdef __ANDROID__
    if (option_name == OPT_ANDROID_SHOW_KEY_HINTS ||
        option_name == OPT_ANDROID_TOUCH_MODE) {
        option->setType(c2d::config::Option::Type::Integer);
        option->setInteger(std::atoi(newValue.c_str()));
        if (option_name == OPT_ANDROID_SHOW_KEY_HINTS) {
            main->getConfig()->getOption(OPT_ANDROID_SHOW_KEY_HINTS_SET)->setInteger(1);
        }
    } else
#endif
    {
        option->setType(c2d::config::Option::Type::String);
        if (option_name == OPT_ACCENT_COLOR) {
            pplay::Utility::setAccentColor(item->data_str);
        }
        option->setString(newValue);
    }
    int instanceNetwork = PPLAYConfig::networkOf(option_name, "_INSTANCE");
    if (instanceNetwork > 0) {
        auto *config = main->getConfig();
        if (newValue == "Built-in") {
            const std::string external = PPLAYConfig::withoutCredentials(
                    config->getOption(PPLAYConfig::networkOption(instanceNetwork))->getString());
            if (!external.empty() && external != "http://127.0.0.1:8090" && external != embeddedUrl(config, instanceNetwork)) {
                config->getOption(PPLAYConfig::networkExternalUrlOption(instanceNetwork))->setString(external);
            }
            config->setNetworkUrl(instanceNetwork, embeddedUrl(config, instanceNetwork));
            if (config->getOption(PPLAYConfig::networkOwnerPasswordOption(instanceNetwork))->getString().empty()) {
                config->getOption(PPLAYConfig::networkOwnerPasswordOption(instanceNetwork))->setString(PPLAYConfig::generateOwnerPassword());
            }
        } else {
            const std::string external = config->getOption(PPLAYConfig::networkExternalUrlOption(instanceNetwork))->getString();
            config->setNetworkUrl(instanceNetwork, external);
        }
    }
    int network = PPLAYConfig::networkOf(option_name, "_TYPE");
    if (network > 0) {
        const auto selectedType = pplay::Io::parseNetworkType(newValue);
        if (selectedType == pplay::Io::NetworkType::P2Play) {
            if (main->getConfig()->getOption(PPLAYConfig::networkInstanceOption(network))->getString() == "Built-in") {
                main->getConfig()->setNetworkUrl(network, embeddedUrl(main->getConfig(), network));
                if (main->getConfig()->getOption(PPLAYConfig::networkOwnerPasswordOption(network))->getString().empty()) {
                    main->getConfig()->getOption(PPLAYConfig::networkOwnerPasswordOption(network))->setString(PPLAYConfig::generateOwnerPassword());
                }
            } else {
                const std::string external = main->getConfig()->getOption(PPLAYConfig::networkExternalUrlOption(network))->getString();
                if (main->getConfig()->getOption(PPLAYConfig::networkOption(network))->getString().empty() && !external.empty()) {
                    main->getConfig()->setNetworkUrl(network, external);
                }
            }
        } else {
            main->getConfig()->updateNetworkCredentials(network);
        }
    }
    main->getConfig()->save();
    pplay::Utility::log(pplay::Utility::LogLevel::Info,
                        "Options: " + option_name + " changed from " + oldValue + " to " + newValue);
    main->applyConfig();
    restartEmbeddedService(option_name);
    if (network > 0) {
        // Refresh the parent network menu after changing its protocol; P2Play-only
        // engine settings must neither linger nor remain missing after the switch.
        main->getMenuMain()->updateNetworks(true);
    }
    setSelection(item->name);
}

bool MenuMainOptionsSubmenu::isSearch() const {
    return key.size() > 7 && key.compare(key.size() - 7, 7, " search") == 0;
}

pplay::Io::NetworkType MenuMainOptionsSubmenu::searchType() const {
    int network = std::atoi(key.c_str() + strlen("Network "));
    return pplay::Io::parseNetworkType(main->getConfig()->getOption(PPLAYConfig::networkTypeOption(network))->getString());
}

void MenuMainOptionsSubmenu::showSearch(bool start) {
    std::vector<MenuItem> items;
    std::vector<pplay::Discovery::Server> servers;
    if (start) {
        pplay::Discovery::start(searchType());
    }
    searching = !pplay::Discovery::result(searchType(), &servers);
    if (searching) {
        items.emplace_back("Searching...", "", MenuItem::Position::Top, 0, false);
    } else {
        for (auto &server: servers) {
            MenuItem item(server.name, "", MenuItem::Position::Top, 0, true, server.url);
            item.label = server.label;
            items.push_back(item);
        }
        if (servers.empty()) {
            MenuItem retry("Search again", "", MenuItem::Position::Top);
            retry.label = pplay::tr("No servers found");
            items.push_back(retry);
        } else {
            items.emplace_back("Search again", "", MenuItem::Position::Top);
        }
    }
    setItems(items);
    refresh();
}

void MenuMainOptionsSubmenu::scheduleConfigSave() {
    pendingConfigSave = true;
    pendingConfigSaveClock.restart();
}

void MenuMainOptionsSubmenu::flushConfigSave(bool force) {
    if (!pendingConfigSave && !force) return;
    pendingConfigSave = false;
    main->getConfig()->save();
}

void MenuMainOptionsSubmenu::onUpdate() {
    if (pendingConfigSave && pendingConfigSaveClock.getElapsedTime().asMilliseconds() >= 300) {
        flushConfigSave();
    }
    if (searching && isVisible()) {
        std::vector<pplay::Discovery::Server> servers;
        if (pplay::Discovery::result(searchType(), &servers)) {
            showSearch(false);
        }
    }
    Menu::onUpdate();
}

void MenuMainOptionsSubmenu::setVisibility(c2d::Visibility visibility, bool tweenPlay) {
    if (visibility != Visibility::Visible) flushConfigSave();
    if (visibility == Visibility::Visible && isSearch() && !isVisible()) {
        showSearch(true);
    }
    // the items shown (and the height made to them) before it slides in
    if (visibility == Visibility::Visible) {
        refresh();
    }
    Menu::setVisibility(visibility, tweenPlay);
    if (visibility == Visibility::Visible) {
        refresh();
    }
}

void MenuMainOptionsSubmenu::returnToParent() {
    Menu *parent = returnMenu;
    returnMenu = nullptr;
    setVisibility(Visibility::Hidden, true);
    if (parent != nullptr) {
        if (parent == main->getMenuVideo()) {
            main->getMenuMain()->closePlayerSettings();
        }
        parent->setVisibility(Visibility::Visible, true);
    } else {
        main->getMenuMain()->showParent(key);
    }
}

void MenuMainOptionsSubmenu::onPointerBack() {
    returnToParent();
}

bool MenuMainOptionsSubmenu::onInput(c2d::Input::Player *players) {
    unsigned int keys = players[0].buttons;
    // a group: left / right change the values of its options (back: B)
    if ((keys & (Input::Left | Input::Right)) && !hasOption() && !buttons.empty()) {
        MenuItem *item = getSelection();
        onOptionChange(item, (keys & Input::Right) ? 1 : -1);
        return true;
    }
    if (keys & Input::B) {
        returnToParent();
        return true;
    }

    bool result = Menu::onInput(players);
    updateSelectionHighlight();
    return result;
}
