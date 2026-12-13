#include "dialog_shortcut_layout.h"

#include <cassert>
#include <cmath>
#include <iostream>

static void expectNear(float actual, float expected) {
    assert(std::fabs(actual - expected) < 0.001f);
}

int main() {
    using pplay::DialogShortcutLayout::centeredTextWidth;
    using pplay::DialogShortcutLayout::minimumRowWidth;

    // Centered text plus a trailing image needs an equal reserve on both sides.
    constexpr float labelWidth = 120.0f;
    constexpr float shortcutWidth = 32.0f;
    constexpr float padding = 8.0f;
    constexpr float gap = 8.0f;
    const float minimum = minimumRowWidth(labelWidth, shortcutWidth, padding, gap);
    expectNear(minimum, 216.0f);
    expectNear(centeredTextWidth(minimum, shortcutWidth, padding, gap), labelWidth);
    expectNear(centeredTextWidth(minimum - 1.0f, shortcutWidth, padding, gap), labelWidth - 1.0f);

    // Without a shortcut image, the original symmetric text padding is unchanged.
    const float plainMinimum = minimumRowWidth(labelWidth, 0.0f, padding, gap);
    expectNear(plainMinimum, labelWidth + 2.0f * padding);
    expectNear(centeredTextWidth(plainMinimum, 0.0f, padding, gap), labelWidth);

    // The geometry also works with non-integer scaled icon and spacing sizes.
    const float scaledMinimum = minimumRowWidth(78.0f, 19.5f, 5.0f, 4.0f);
    expectNear(scaledMinimum, 135.0f);
    expectNear(centeredTextWidth(scaledMinimum, 19.5f, 5.0f, 4.0f), 78.0f);

    std::cout << "PASS dialog shortcut layout: centered label and separate trailing image\n";
}
