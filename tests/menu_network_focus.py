#!/usr/bin/env python3
"""Guard network option updates against rebuilding the focused menu row."""

from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def read(relative):
    value = (ROOT / relative).read_text(encoding="utf-8")
    if not value:
        raise AssertionError(f"{relative} is empty")
    return value


main = read("src/menus/menu_main.cpp")
submenu = read("src/menus/menu_main_options_submenu.cpp")

structure_start = main.find("bool sameNetworkMenuStructure(")
structure_end = main.find("\n}\n\nMenuMain::MenuMain(", structure_start)
assert structure_start >= 0 and structure_end > structure_start
structure = main[structure_start:structure_end]
assert "a.name != b.name" in structure
assert "a.position != b.position" in structure
assert "a.id != b.id" in structure
assert "a.data_str != b.data_str" in structure
assert "a.line != b.line" in structure
assert "a.activateOnPointerDown != b.activateOnPointerDown" in structure
# Enabled/selectable and slider/value are dynamic row state, not structure. A
# hidden rows, delegated submenu chevrons, slider values and slider positions are
# dynamic row state, not structure. They must not force a rebuild on key press.
assert "a.opens != b.opens" not in structure
assert "(!b.selectable && a.selectable)" in structure
assert "(!b.enabled && a.enabled)" in structure
assert "a.enabled != b.enabled" not in structure
assert "a.selectable != b.selectable" not in structure
assert "a.slider != b.slider" not in structure
assert "a.value != b.value" not in structure

add_start = main.find("void MenuMain::addNetworkMenus(")
add_end = main.find("std::vector<MenuItem> MenuMain::networkCategoryItems()", add_start)
assert add_start >= 0 and add_end > add_start
add_networks = main[add_start:add_end]
assert "sameNetworkMenuStructure(current, items)" in add_networks
assert "if (!sameNetworkMenuStructure(current, items))" in add_networks
assert "submenu->setItems(items);" in add_networks
assert "submenu->refresh();" in add_networks

# Left/Right on a network group delegates to its child Adjust menu, which saves
# and applies config. The parent must refresh row values without replacing buttons.
assert "bool MenuMainOptionsSubmenu::onOptionChange(MenuItem *item, int direction)" in submenu
assert "sub->step(direction)" in submenu
assert "main->applyConfig();" in submenu
assert "void MenuMainOptionsSubmenu::refreshValues()" in submenu
assert 'addSubmenu(name + " timeout"' in main
assert "Submenu::MenuType::Adjust, 1.0f, 300.0f, 5.0f" in main
print("PASS network setting changes preserve the focused row when menu structure is unchanged")


# Pointer clicks away from an inline editor hide its popup without dropping focus.
text_input_header = read("src/ui/text_input.h")
text_input = read("src/ui/text_input.cpp")
dialog = read("src/ui/dialog.cpp")
assert "void hideSuggestions();" in text_input_header
hide_start = text_input.find("void TextInput::hideSuggestions()")
focus_start = text_input.find("void TextInput::setFocused(", hide_start)
assert hide_start >= 0 and focus_start > hide_start
hide_method = text_input[hide_start:focus_start]
assert "suggestionsVisible = false;" in hide_method
assert "historyActive = false;" in hide_method
assert "setFocused(false)" not in hide_method
pointer_start = dialog.find("if ((keys & pplay::InputMap::PointerDown)")
pointer_end = dialog.find("\n    if (keys & Input::Touch)", pointer_start)
assert pointer_start >= 0 and pointer_end > pointer_start
pointer_down = dialog[pointer_start:pointer_end]
assert "hideInputSuggestionsExcept" in pointer_down
assert "input->hideSuggestions()" in pointer_down
assert "hideInputSuggestionsExcept(rows.size())" in pointer_down
print("PASS dialog pointer clicks outside an input dismiss suggestions without resetting editor focus")


# Horizontal directions close only the root main menu. Child option menus keep
# their independent Left/Right handlers for changing values and moving focus.
main_input_start = main.find("bool MenuMain::onInput(")
main_input_end = main.find("\nbool MenuMain::isMenuVisible()", main_input_start)
assert main_input_start >= 0 and main_input_end > main_input_start
main_input = main[main_input_start:main_input_end]
horizontal_close = main_input.find("if (keys & (Input::Left | Input::Right))")
base_dispatch = main_input.find("Menu::onInput(players)")
assert horizontal_close >= 0 and base_dispatch > horizontal_close
assert "setVisibility(Visibility::Hidden, true);" in main_input[horizontal_close:base_dispatch]
options = read("src/menus/menu_main_options.cpp")
options_input = options[options.find("bool MenuMainOptions::onInput("):]
assert "Input::Left | Input::Right" not in options_input
assert "return Menu::onInput(players);" in options_input
assert "onOptionChange(item, (keys & Input::Right) ? 1 : -1);" in submenu
print("PASS Left/Right close only the root Main menu; child option menus retain their own navigation")
