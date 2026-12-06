#include "safe_area.h"

#include <cassert>
#include <cmath>

int main() {
    const auto identity = pplay::SafeArea::horizontal(1920, 0, 0);
    assert(std::fabs(identity.width - 1920.0f) < 0.0001f);
    assert(std::fabs(identity.offsetX) < 0.0001f);

    const auto asymmetric = pplay::SafeArea::horizontal(1920, 120, 90);
    assert(std::fabs(asymmetric.width - 1710.0f) < 0.0001f);
    assert(std::fabs(asymmetric.offsetX - 120.0f) < 0.0001f);
    assert(std::fabs(pplay::SafeArea::toLogicalX(120.0f, asymmetric)) < 0.0001f);
    assert(std::fabs(pplay::SafeArea::toLogicalX(1830.0f, asymmetric)
                     - asymmetric.width) < 0.0001f);

    const auto clamped = pplay::SafeArea::horizontal(100, 80, 80);
    assert(std::fabs(clamped.offsetX - 45.0f) < 0.0001f);
    assert(std::fabs(clamped.width - 10.0f) < 0.0001f);
}
