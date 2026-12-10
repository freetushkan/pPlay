#ifndef PPLAY_BREADCRUMB_FOCUS_H
#define PPLAY_BREADCRUMB_FOCUS_H

#include <algorithm>

namespace pplay {
namespace BreadcrumbFocus {

inline int initialIndex(int itemCount, bool fromDetails) {
    if (itemCount <= 0) return -1;
    return fromDetails ? itemCount - 1 : 0;
}

inline int move(int index, int itemCount, int direction) {
    if (itemCount <= 0) return -1;
    if (index < 0) return initialIndex(itemCount, false);
    const int next = index + (direction > 0 ? 1 : direction < 0 ? -1 : 0);
    return std::max(0, std::min(itemCount - 1, next));
}

inline bool isMenu(int index, bool menuVisible) {
    return menuVisible && index == 0;
}

inline int crumbIndex(int index, bool menuVisible) {
    if (index < 0 || isMenu(index, menuVisible)) return -1;
    return index - (menuVisible ? 1 : 0);
}

} // namespace BreadcrumbFocus
} // namespace pplay

#endif // PPLAY_BREADCRUMB_FOCUS_H
