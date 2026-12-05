#include "modal_bounds.h"
#include "../src/ui/keyboard_avoidance.h"

#include <array>
#include <cassert>
#include <cmath>
#include <iostream>

struct Point { float x; float y; };

static void expect(const pplay::ModalBounds::Rect &actual,
                   float left, float top, float width, float height) {
    constexpr float epsilon = 0.001f;
    assert(std::fabs(actual.left - left) < epsilon);
    assert(std::fabs(actual.top - top) < epsilon);
    assert(std::fabs(actual.width - width) < epsilon);
    assert(std::fabs(actual.height - height) < epsilon);
}

int main() {
    // Translation and non-uniform scaling are already reflected in each corner.
    expect(pplay::ModalBounds::fromCorners(std::array<Point, 4>{{
        {120, 80}, {220, 80}, {120, 140}, {220, 140}
    }}), 120, 80, 100, 60);

    // A quarter-turn changes the top-left corner and swaps the extents.
    expect(pplay::ModalBounds::fromCorners(std::array<Point, 4>{{
        {210, 130}, {210, 230}, {170, 130}, {170, 230}
    }}), 170, 130, 40, 100);

    // Reflections / negative scale must still produce a positive-size rectangle.
    expect(pplay::ModalBounds::fromCorners(std::array<Point, 4>{{
        {250, 190}, {150, 190}, {250, 130}, {150, 130}
    }}), 150, 130, 100, 60);

    using pplay::KeyboardAvoidance::offset;
    using pplay::KeyboardAvoidance::UnknownKeyboardTop;
    using pplay::KeyboardAvoidance::HiddenKeyboardTop;

    // Measured IME geometry only shifts the dialog when the input overlaps it.
    assert(std::fabs(offset(380.0f, 40.0f, 400.0f, 20.0f, 12.0f) + 32.0f) < 0.001f);
    assert(std::fabs(offset(50.0f, 40.0f, 300.0f, 20.0f, 12.0f)) < 0.001f);
    // Switch fallback moves the active editor to the top without clamping the dialog.
    assert(std::fabs(offset(140.0f, 40.0f, UnknownKeyboardTop, 18.0f, 12.0f) + 122.0f) < 0.001f);
    // A hidden Android keyboard always restores the normal centered position.
    assert(std::fabs(offset(140.0f, 40.0f, HiddenKeyboardTop, 18.0f, 12.0f)) < 0.001f);

    std::cout << "PASS modal bounds and keyboard avoidance: transforms, measured IME, fallback and restore\n";
}
