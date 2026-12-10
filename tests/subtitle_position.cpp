#include <cassert>
#include <cmath>

#include "subtitle_position.h"

int main() {
    using pplay::SubtitlePosition::fromBottomPixels;

    // Zero is the original bottom position; offset is measured in screen pixels.
    assert(fromBottomPixels(0.0f, 700.0f, 0.0f, 1000.0f) == 100.0f);
    assert(fromBottomPixels(100.0f, 700.0f, 0.0f, 1000.0f) == 90.0f);
    assert(fromBottomPixels(250.0f, 700.0f, 0.0f, 1000.0f) == 75.0f);

    // The OSD lifts only when the subtitle's lower edge is inside its bounds.
    assert(fromBottomPixels(200.0f, 700.0f, 1.0f, 1000.0f) == 70.0f);
    assert(fromBottomPixels(300.0f, 700.0f, 1.0f, 1000.0f) == 70.0f);
    assert(fromBottomPixels(400.0f, 700.0f, 1.0f, 1000.0f) == 60.0f);
    assert(fromBottomPixels(200.0f, 700.0f, 0.5f, 1000.0f) == 75.0f);

    // Neither a large saved offset nor the OSD can move subtitles beyond the top.
    assert(fromBottomPixels(1200.0f, 0.0f, 1.0f, 1000.0f) == 0.0f);
    assert(fromBottomPixels(900.0f, 0.0f, 1.0f, 1000.0f) == 0.0f);

    // Invalid dimensions/visibility do not generate NaN or an off-screen position.
    assert(fromBottomPixels(100.0f, 0.0f, 1.0f, 0.0f) == 100.0f);
    assert(fromBottomPixels(100.0f, 0.0f, NAN, 1000.0f) == 90.0f);
}
