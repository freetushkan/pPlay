#include <cassert>
#include <cmath>

#include "android_dpi_scale.h"

namespace {

bool near(float actual, float expected) {
    return std::fabs(actual - expected) < 0.0001f;
}

} // namespace

int main() {
    const auto at426 = pplay::AndroidDpiScale::forDpi(426.0f);
    assert(near(at426.main, 1.7f));
    assert(near(at426.osd, 1.5f));
    assert(near(at426.menu, 1.4f));

    // The existing 240 DPI baseline is neutral; lower densities do not shrink UI.
    const auto at160 = pplay::AndroidDpiScale::forDpi(160.0f);
    const auto at240 = pplay::AndroidDpiScale::forDpi(240.0f);
    assert(near(at160.main, 1.0f) && near(at160.osd, 1.0f) && near(at160.menu, 1.0f));
    assert(near(at240.main, 1.0f) && near(at240.osd, 1.0f) && near(at240.menu, 1.0f));

    // Intermediate densities grow smoothly and preserve the ordering of scales.
    const auto at320 = pplay::AndroidDpiScale::forDpi(320.0f);
    assert(at320.main > at240.main && at320.main < at426.main);
    assert(at320.osd > at240.osd && at320.osd < at426.osd);
    assert(at320.menu > at240.menu && at320.menu < at426.menu);
    assert(at320.main > at320.osd && at320.osd > at320.menu);

    // Keep the ranges consistent with the three settings sliders.
    const auto at600 = pplay::AndroidDpiScale::forDpi(600.0f);
    assert(near(at600.main, 2.0f));
    assert(near(at600.osd, 2.0f));
    assert(near(at600.menu, 1.5f));

    // Invalid / unavailable densities fall back to the neutral scale.
    const auto invalid = pplay::AndroidDpiScale::forDpi(0.0f);
    assert(near(invalid.main, 1.0f) && near(invalid.osd, 1.0f) && near(invalid.menu, 1.0f));
}
