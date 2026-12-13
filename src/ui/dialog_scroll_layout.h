#ifndef PPLAY_DIALOG_SCROLL_LAYOUT_H
#define PPLAY_DIALOG_SCROLL_LAYOUT_H
namespace pplay::DialogScrollLayout {
inline bool fullyVisible(float rowTop, float rowHeight, float viewportTop, float viewportBottom) noexcept {
    constexpr float epsilon = 0.5f;
    return rowTop >= viewportTop - epsilon && rowTop + rowHeight <= viewportBottom + epsilon;
}
}
#endif
