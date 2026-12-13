#include "miniature_panel_dock.h"

#include <cassert>
#include <iostream>

enum class Dock { Free, Left, Right };

static void checkRestores(Dock initialDock) {
    float x = -137.0f;
    float y = -83.0f;
    const float originalX = x;
    const float originalY = y;
    Dock dock = initialDock;
    bool saved = false;
    float savedX = 0.0f;
    float savedY = 0.0f;
    Dock savedDock = Dock::Right;

    pplay::MiniaturePanelDock::update(true, -900.0f, x, y, dock,
                                      saved, savedX, savedY, savedDock);
    assert(saved);
    assert(x == -900.0f && y == originalY && dock == Dock::Left);

    // Repeated expansion must not replace the original snapshot.
    x = -880.0f;
    y = -60.0f;
    pplay::MiniaturePanelDock::update(true, -900.0f, x, y, dock,
                                      saved, savedX, savedY, savedDock);
    assert(savedX == originalX && savedY == originalY);
    assert(savedDock == initialDock);
    assert(x == -900.0f && dock == Dock::Left);

    // Even user movement while Details is open is temporary.
    x = -700.0f;
    y = -25.0f;
    dock = Dock::Free;
    pplay::MiniaturePanelDock::update(false, -900.0f, x, y, dock,
                                      saved, savedX, savedY, savedDock);
    assert(!saved);
    assert(x == originalX && y == originalY && dock == initialDock);
}

int main() {
    checkRestores(Dock::Right);
    checkRestores(Dock::Free);
    checkRestores(Dock::Left);
    std::cout << "PASS miniature panel docking always moves left and restores the original position\n";
}
