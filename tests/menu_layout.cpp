#include "menu_layout.h"

#include <cassert>
#include <iostream>

int main() {
    constexpr float row = 64.0f;

    static_assert(pplay::MenuLayout::kBottomPadding == 16.0f,
                  "compact menus should use the reduced bottom padding");

    // The automatic height for two rows leaves half a row between the first
    // center and the panel's lower content edge.
    assert(pplay::MenuLayout::visibleSlots(1.5f * row, row) == 2);

    // fit() and menuTop() each round to whole pixels. Their worst combined
    // loss is one pixel, which must not force a two-row menu to scroll.
    assert(pplay::MenuLayout::visibleSlots(1.5f * row - 1.0f, row) == 2);

    // Scroll once there is a real shortage beyond the rounding tolerance.
    assert(pplay::MenuLayout::visibleSlots(1.5f * row - 1.01f, row) == 1);

    // The same boundary applies to longer menus, not just the two-row case.
    assert(pplay::MenuLayout::visibleSlots(4.5f * row - 0.8f, row) == 5);
    assert(pplay::MenuLayout::visibleSlots(4.5f * row - 1.1f, row) == 4);

    assert(pplay::MenuLayout::visibleSlots(0.0f, row) == 1);
    assert(pplay::MenuLayout::visibleSlots(row, 0.0f) == 1);

    std::cout << "PASS compact menu layout: bottom padding and visible row count\n";
}
