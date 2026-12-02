#include "modal_bounds.h"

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

    std::cout << "PASS modal bounds: translation, scaling, rotation and reflection\n";
}
