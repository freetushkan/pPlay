#ifndef PPLAY_MINIATURE_PANEL_DOCK_H
#define PPLAY_MINIATURE_PANEL_DOCK_H

namespace pplay {
namespace MiniaturePanelDock {

template <typename Dock>
inline void update(bool detailsFocused, float leftX,
                   float &x, float &y, Dock &dock,
                   bool &hasSavedPosition,
                   float &savedX, float &savedY, Dock &savedDock) {
    if (detailsFocused) {
        if (!hasSavedPosition) {
            savedX = x;
            savedY = y;
            savedDock = dock;
            hasSavedPosition = true;
        }
        x = leftX;
        dock = Dock::Left;
    } else if (hasSavedPosition) {
        x = savedX;
        y = savedY;
        dock = savedDock;
        hasSavedPosition = false;
    }
}

} // namespace MiniaturePanelDock
} // namespace pplay

#endif // PPLAY_MINIATURE_PANEL_DOCK_H
