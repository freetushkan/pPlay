#include "breadcrumb_focus.h"

#include <cassert>
#include <iostream>

int main() {
    using namespace pplay::BreadcrumbFocus;

    assert(initialIndex(0, false) == -1);
    assert(initialIndex(0, true) == -1);
    assert(initialIndex(1, false) == 0);
    assert(initialIndex(1, true) == 0);

    // From Filer, start at the outermost/leftmost item: the optional menu
    // button, or the root crumb when the button is disabled.
    int focus = initialIndex(4, false);
    assert(focus == 0 && isMenu(focus, true));
    assert(crumbIndex(focus, true) == -1);

    // Walk right from the menu through the path to the current directory.
    focus = move(focus, 4, 1);
    assert(focus == 1 && crumbIndex(focus, true) == 0);
    focus = move(focus, 4, 1);
    assert(focus == 2 && crumbIndex(focus, true) == 1);
    focus = move(focus, 4, 1);
    assert(focus == 3 && crumbIndex(focus, true) == 2);

    // From Details, start at the innermost/rightmost current directory.
    focus = initialIndex(4, true);
    assert(focus == 3 && crumbIndex(focus, true) == 2);
    focus = move(focus, 4, -1);
    assert(focus == 2 && crumbIndex(focus, true) == 1);
    focus = move(focus, 4, -1);
    assert(focus == 1 && crumbIndex(focus, true) == 0);
    focus = move(focus, 4, -1);
    assert(focus == 0 && isMenu(focus, true));

    // Both directions clamp at the visible ends.
    assert(move(focus, 4, -1) == 0);
    assert(move(3, 4, 1) == 3);

    // With no menu button, the left edge is the root path crumb.
    focus = initialIndex(3, false);
    assert(focus == 0 && crumbIndex(focus, false) == 0);
    // And the right edge remains the current directory.
    focus = initialIndex(3, true);
    assert(focus == 2 && crumbIndex(focus, false) == 2);

    std::cout << "PASS breadcrumb focus starts at the left edge from Filer and right edge from Details\n";
}
