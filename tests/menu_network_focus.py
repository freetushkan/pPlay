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
