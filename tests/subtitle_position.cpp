#include <cassert>
#include <cmath>

#include "subtitle_position.h"

int main() {
    using pplay::SubtitlePosition::fromBottomPixels;
    const auto near = [](float actual, float expected) {
        assert(std::fabs(actual - expected) < 0.001f);
    };

    // Zero is the original bottom position; offset is measured in screen pixels.
    near(fromBottomPixels(0.0f, 700.0f, 0.0f, 1000.0f), 100.0f);
    near(fromBottomPixels(100.0f, 700.0f, 0.0f, 1000.0f), 90.0f);
    near(fromBottomPixels(250.0f, 700.0f, 0.0f, 1000.0f), 75.0f);

    // One pixel remains representable as a fractional sub-pos on 4K output.
    const float positionAtZero = fromBottomPixels(0.0f, 2160.0f, 0.0f, 2160.0f);
    const float positionAtOne = fromBottomPixels(1.0f, 2160.0f, 0.0f, 2160.0f);
    near(positionAtZero - positionAtOne, 100.0f / 2160.0f);

    // The OSD lifts only when the subtitle's lower edge is inside its bounds.
    near(fromBottomPixels(200.0f, 700.0f, 1.0f, 1000.0f), 70.0f);
    near(fromBottomPixels(300.0f, 700.0f, 1.0f, 1000.0f), 70.0f);
    near(fromBottomPixels(400.0f, 700.0f, 1.0f, 1000.0f), 60.0f);
    // A subtitle in the middle stays exactly there when the OSD is lower down.
    near(fromBottomPixels(500.0f, 700.0f, 1.0f, 1000.0f), 50.0f);
    near(fromBottomPixels(200.0f, 700.0f, 0.5f, 1000.0f), 75.0f);

    // Neither a large saved offset nor the OSD can move subtitles beyond the top.
    near(fromBottomPixels(1200.0f, 0.0f, 1.0f, 1000.0f), 0.0f);
    near(fromBottomPixels(900.0f, 0.0f, 1.0f, 1000.0f), 0.0f);

    // Invalid dimensions/visibility do not generate NaN or an off-screen position.
    near(fromBottomPixels(100.0f, 0.0f, 1.0f, 0.0f), 100.0f);
    near(fromBottomPixels(100.0f, 0.0f, NAN, 1000.0f), 90.0f);
}
