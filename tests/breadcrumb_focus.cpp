#include "breadcrumb_focus.h"

#include <cassert>
#include <iostream>

int main() {
    using namespace pplay::BreadcrumbFocus;

    assert(initialIndex(0) == -1);
    assert(initialIndex(1) == 0);

    // Menu + three path entries: enter on current directory, then move
    // left through parents until the hamburger button is reached.
    int focus = initialIndex(4);
    assert(focus == 3 && crumbIndex(focus, true) == 2);
    focus = move(focus, 4, -1);
    assert(focus == 2 && crumbIndex(focus, true) == 1);
    focus = move(focus, 4, -1);
    assert(focus == 1 && crumbIndex(focus, true) == 0);
    focus = move(focus, 4, -1);
    assert(focus == 0 && isMenu(focus, true) && crumbIndex(focus, true) == -1);

    assert(move(focus, 4, 1) == 1);
    assert(move(0, 4, -1) == 0);
    assert(move(3, 4, 1) == 3);

    // Without a menu button, the first path item remains selectable.
    focus = initialIndex(3);
    assert(focus == 2 && crumbIndex(focus, false) == 2);
    focus = move(focus, 3, -1);
    assert(focus == 1 && crumbIndex(focus, false) == 1);
    focus = move(focus, 3, -1);
    assert(focus == 0 && crumbIndex(focus, false) == 0);
    assert(!isMenu(focus, false));

    std::cout << "PASS breadcrumb focus order, parent navigation and optional menu entry\n";
}
