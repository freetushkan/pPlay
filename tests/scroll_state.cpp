#include <cassert>
#include <cmath>

#include "scroll_state.h"

int main() {
    pplay::ScrollState state;
    state.configure(100.0f, 25.0f);
    assert(std::fabs(state.maxOffset() - 75.0f) < 0.001f);
    assert(state.canScroll());
    assert(std::fabs(state.thumbExtent(100.0f) - 25.0f) < 0.001f);
    assert(std::fabs(state.thumbOffset(100.0f, 25.0f, 37.5f) - 37.5f) < 0.001f);
    assert(std::fabs(state.progressAt(37.5f) - 0.5f) < 0.001f);

    state.setOffset(20.0f);
    assert(std::fabs(state.scrollBy(10.0f) - 30.0f) < 0.001f);
    assert(std::fabs(state.scrollBy(-100.0f)) < 0.001f);
    assert(std::fabs(state.scrollBy(100.0f) - 75.0f) < 0.001f);
    assert(std::fabs(state.setOffset(1000.0f) - 75.0f) < 0.001f);

    // A new viewport clamps the existing position, and a short page hides its thumb.
    state.configure(40.0f, 40.0f);
    assert(!state.canScroll());
    assert(std::fabs(state.maxOffset()) < 0.001f);
    assert(std::fabs(state.thumbExtent(80.0f, 12.0f) - 80.0f) < 0.001f);
    assert(std::fabs(state.offset()) < 0.001f);

    state.configure(200.0f, 20.0f);
    assert(std::fabs(state.thumbExtent(100.0f, 18.0f) - 18.0f) < 0.001f);
    assert(std::fabs(state.thumbOffset(100.0f, 18.0f, state.maxOffset()) - 82.0f) < 0.001f);
}
