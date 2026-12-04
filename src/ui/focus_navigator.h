#ifndef PPLAY_FOCUS_NAVIGATOR_H
#define PPLAY_FOCUS_NAVIGATOR_H

#include <climits>
#include <cstddef>
#include <vector>

#include "control_item.h"

namespace pplay {

enum class FocusDirection {
    Left,
    Right,
    Up,
    Down
};

// Shared four-way focus navigation for Menu and Dialog controls. Containers
// retain their own scrolling/animation policy; this helper selects the next
// eligible item and supports explicit links, grids, and grouped rows.
class FocusNavigator {
public:
    static int move(const std::vector<const ControlItem *> &items, int current,
                    FocusDirection direction, bool wrap) {
        if (items.empty() || current < 0 || current >= static_cast<int>(items.size()) ||
            items[current] == nullptr) return current;

        const ControlItem &item = *items[current];
        if (!item.enabled || !item.selectable) return current;

        const int explicitId = explicitTarget(item, direction);
        if (explicitId >= 0) {
            for (size_t i = 0; i < items.size(); ++i) {
                if (items[i] != nullptr && items[i]->id == explicitId &&
                    items[i]->enabled && items[i]->selectable) return static_cast<int>(i);
            }
        }

        const bool horizontal = direction == FocusDirection::Left ||
                                direction == FocusDirection::Right;
        if (item.gridRow >= 0 && item.gridColumn >= 0) {
            const int gridTarget = moveGrid(items, item, current, direction, wrap);
            return gridTarget >= 0 ? gridTarget : current;
        }

        if (horizontal) {
            if (item.rowGroup == 0) return current;
            const int step = direction == FocusDirection::Right ? 1 : -1;
            for (int next = current + step; next >= 0 && next < static_cast<int>(items.size());
                 next += step) {
                if (items[next] == nullptr || items[next]->rowGroup != item.rowGroup) break;
                if (items[next]->enabled && items[next]->selectable) return next;
            }
            return current;
        }

        const int step = direction == FocusDirection::Down ? 1 : -1;
        int next = current;
        for (size_t attempt = 0; attempt < items.size(); ++attempt) {
            next += step;
            if (next < 0 || next >= static_cast<int>(items.size())) {
                if (!wrap) return current;
                next = next < 0 ? static_cast<int>(items.size()) - 1 : 0;
            }
            if (item.rowGroup != 0 && items[next] != nullptr &&
                items[next]->rowGroup == item.rowGroup) continue;
            if (items[next] != nullptr && items[next]->enabled && items[next]->selectable) {
                return next;
            }
        }
        return current;
    }

private:
    static int explicitTarget(const ControlItem &item, FocusDirection direction) {
        switch (direction) {
            case FocusDirection::Left: return item.focusLeftId;
            case FocusDirection::Right: return item.focusRightId;
            case FocusDirection::Up: return item.focusUpId;
            case FocusDirection::Down: return item.focusDownId;
        }
        return -1;
    }

    static int moveGrid(const std::vector<const ControlItem *> &items,
                        const ControlItem &current, int currentIndex,
                        FocusDirection direction, bool wrap) {
        const bool horizontal = direction == FocusDirection::Left ||
                                direction == FocusDirection::Right;
        const bool forward = direction == FocusDirection::Right ||
                             direction == FocusDirection::Down;
        int best = -1;
        int bestDistance = INT_MAX;
        int wrapTarget = -1;
        int wrapCoordinate = forward ? INT_MAX : -1;
        for (size_t i = 0; i < items.size(); ++i) {
            const ControlItem *candidate = items[i];
            if (static_cast<int>(i) == currentIndex || candidate == nullptr ||
                !candidate->enabled || !candidate->selectable ||
                candidate->gridRow < 0 || candidate->gridColumn < 0) continue;
            const int candidateAxis = horizontal ? candidate->gridRow : candidate->gridColumn;
            const int currentAxis = horizontal ? current.gridRow : current.gridColumn;
            const int coordinate = horizontal ? candidate->gridColumn : candidate->gridRow;
            const int currentCoordinate = horizontal ? current.gridColumn : current.gridRow;
            if (candidateAxis != currentAxis) continue;

            const int distance = forward ? coordinate - currentCoordinate : currentCoordinate - coordinate;
            if (distance > 0 && distance < bestDistance) {
                best = static_cast<int>(i);
                bestDistance = distance;
            }
            if (forward ? coordinate < wrapCoordinate : coordinate > wrapCoordinate) {
                wrapCoordinate = coordinate;
                wrapTarget = static_cast<int>(i);
            }
        }
        if (best >= 0) return best;
        return wrap ? wrapTarget : -1;
    }
};

} // namespace pplay

#endif // PPLAY_FOCUS_NAVIGATOR_H
