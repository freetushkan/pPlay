#ifndef PPLAY_CONTROL_ITEM_H
#define PPLAY_CONTROL_ITEM_H

#include <string>

namespace pplay {

// Shared data contract for focusable UI controls. This deliberately excludes
// file metadata and navigation: Filer keeps those in its own row model.
struct ControlItem {
    ControlItem() = default;

    ControlItem(const std::string &key, const std::string &caption,
                const std::string &displayValue, int stableId,
                bool canSelect, bool isEnabled)
        : name(key), label(caption), value(displayValue), id(stableId),
          selectable(canSelect), enabled(isEnabled) {}

    std::string name;
    std::string label;
    std::string value;
    int id = 0;
    bool selectable = true;
    bool enabled = true;
    // Adjacent controls with the same non-zero group share one horizontal row.
    int rowGroup = 0;
    bool valueAccent = false;

    // Optional explicit focus links use stable control IDs; grid coordinates
    // are container-neutral hints used when an explicit link is absent.
    int focusLeftId = -1;
    int focusRightId = -1;
    int focusUpId = -1;
    int focusDownId = -1;
    int gridRow = -1;
    int gridColumn = -1;
};

} // namespace pplay

#endif // PPLAY_CONTROL_ITEM_H
