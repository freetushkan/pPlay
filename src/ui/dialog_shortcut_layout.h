#ifndef PPLAY_DIALOG_SHORTCUT_LAYOUT_H
#define PPLAY_DIALOG_SHORTCUT_LAYOUT_H

#include <algorithm>

namespace pplay::DialogShortcutLayout {

// Width needed to keep a centered label clear of a trailing shortcut image.
// The image occupies a right-side column; an equal-width reserve on the left
// keeps the label centered in the row rather than shifting it toward the image.
inline float minimumRowWidth(float textWidth, float shortcutWidth,
                             float horizontalPadding, float shortcutGap) {
    const float text = std::max(0.0f, textWidth);
    const float padding = std::max(0.0f, horizontalPadding);
    const float shortcut = std::max(0.0f, shortcutWidth);
    const float gap = shortcut > 0.0f ? std::max(0.0f, shortcutGap) : 0.0f;
    return text + 2.0f * (padding + shortcut + gap);
}

// Available label width using the same geometry as minimumRowWidth().
inline float centeredTextWidth(float rowWidth, float shortcutWidth,
                               float horizontalPadding, float shortcutGap) {
    const float padding = std::max(0.0f, horizontalPadding);
    const float shortcut = std::max(0.0f, shortcutWidth);
    const float gap = shortcut > 0.0f ? std::max(0.0f, shortcutGap) : 0.0f;
    return std::max(1.0f, rowWidth - 2.0f * (padding + shortcut + gap));
}

} // namespace pplay::DialogShortcutLayout

#endif // PPLAY_DIALOG_SHORTCUT_LAYOUT_H
