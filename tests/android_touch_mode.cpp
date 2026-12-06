#include "touch_mode.h"

#include <cassert>

int main() {
    assert(!pplay::touchModeEnabled(-1, false));
    assert(pplay::touchModeEnabled(-1, true));
    assert(!pplay::touchModeEnabled(0, false));
    assert(!pplay::touchModeEnabled(0, true));
    assert(pplay::touchModeEnabled(1, false));
    assert(pplay::touchModeEnabled(1, true));
}
