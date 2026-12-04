#include <cassert>
#include <vector>

#include "focus_navigator.h"

using pplay::ControlItem;
using pplay::FocusDirection;
using pplay::FocusNavigator;

int main() {
    // A compact text field followed by a horizontal action group and results.
    ControlItem input("input", "", "", 0, true, true);
    ControlItem close("close", "", "", 1, true, true);
    ControlItem lists("lists", "", "", 2, true, true);
    ControlItem search("search", "", "", 3, true, true);
    ControlItem result("result", "", "", 4, true, true);
    ControlItem disabled("disabled", "", "", 5, true, false);
    close.rowGroup = lists.rowGroup = search.rowGroup = 2;

    std::vector<const ControlItem *> rows = {
        &input, &close, &lists, &search, &result, &disabled
    };
    assert(FocusNavigator::move(rows, 0, FocusDirection::Down, true) == 1);
    assert(FocusNavigator::move(rows, 1, FocusDirection::Right, false) == 2);
    assert(FocusNavigator::move(rows, 2, FocusDirection::Right, false) == 3);
    assert(FocusNavigator::move(rows, 3, FocusDirection::Left, false) == 2);
    assert(FocusNavigator::move(rows, 3, FocusDirection::Down, true) == 4);
    assert(FocusNavigator::move(rows, 4, FocusDirection::Down, true) == 0);
    assert(FocusNavigator::move(rows, 4, FocusDirection::Down, true) == 0);
    assert(FocusNavigator::move(rows, 5, FocusDirection::Up, true) == 5);

    // Explicit links override the default linear traversal.
    result.focusUpId = 2;
    assert(FocusNavigator::move(rows, 4, FocusDirection::Up, true) == 2);

    // Grid movement remains directional and skips disabled tiles.
    ControlItem tile00("00", "", "", 10, true, true);
    ControlItem tile01("01", "", "", 11, true, true);
    ControlItem tile10("10", "", "", 12, true, true);
    ControlItem tile11("11", "", "", 13, true, false);
    tile00.gridRow = 0; tile00.gridColumn = 0;
    tile01.gridRow = 0; tile01.gridColumn = 1;
    tile10.gridRow = 1; tile10.gridColumn = 0;
    tile11.gridRow = 1; tile11.gridColumn = 1;
    std::vector<const ControlItem *> grid = {&tile00, &tile01, &tile10, &tile11};
    assert(FocusNavigator::move(grid, 0, FocusDirection::Right, false) == 1);
    assert(FocusNavigator::move(grid, 0, FocusDirection::Down, false) == 2);
    assert(FocusNavigator::move(grid, 2, FocusDirection::Right, false) == 2);
    assert(FocusNavigator::move(grid, 1, FocusDirection::Down, false) == 1);
    assert(FocusNavigator::move(grid, 1, FocusDirection::Right, true) == 0);

    // A non-wrapping container stays on its edge.
    assert(FocusNavigator::move(grid, 0, FocusDirection::Left, false) == 0);
}
