#include "safe_area.h"

#include <cassert>
#include <cmath>

int main() {
    const auto identity = pplay::SafeArea::fit(1920, 1080, {0, 0, 0, 0}, true);
    assert(std::fabs(identity.scale - 1.0f) < 0.0001f);
    assert(std::fabs(identity.offsetX) < 0.0001f);
    assert(std::fabs(identity.offsetY) < 0.0001f);

    const auto disabled = pplay::SafeArea::fit(1920, 1080, {120, 80, 120, 80}, false);
    assert(std::fabs(disabled.scale - 1.0f) < 0.0001f);
    assert(std::fabs(disabled.offsetX) < 0.0001f);
    assert(std::fabs(disabled.offsetY) < 0.0001f);

    const pplay::SafeArea::Insets cutout{120, 80, 90, 60};
    const auto fitted = pplay::SafeArea::fit(1920, 1080, cutout, true);
    assert(fitted.scale > 0.0f && fitted.scale < 1.0f);
    assert(fitted.offsetX >= cutout.left && fitted.offsetY >= cutout.top);

    const auto origin = pplay::SafeArea::toLogical(fitted.offsetX, fitted.offsetY, fitted);
    assert(std::fabs(origin.x) < 0.0001f);
    assert(std::fabs(origin.y) < 0.0001f);

    const auto bottomRight = pplay::SafeArea::toLogical(
            fitted.offsetX + 1920.0f * fitted.scale,
            fitted.offsetY + 1080.0f * fitted.scale, fitted);
    assert(std::fabs(bottomRight.x - 1920.0f) < 0.01f);
    assert(std::fabs(bottomRight.y - 1080.0f) < 0.01f);
}
