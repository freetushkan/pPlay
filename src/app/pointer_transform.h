//
// Shared pointer hit-testing in the logical coordinate space of Main.
//
// SDL window/drawable coordinates are normalized once by DesktopWindow::mapPointer.
// UI hit testing then follows the same local-transform chain for every widget,
// rather than mixing logical input points with Rectangle::getGlobalBounds(),
// whose cached parent transform includes the desktop-window scale/letterbox.
//
#ifndef PPLAY_POINTER_TRANSFORM_H
#define PPLAY_POINTER_TRANSFORM_H

#include "cross2d/c2d.h"

namespace pplay {

    class PointerTransform {
    public:
        // The initial point is expressed in Main's logical coordinate space.
        explicit PointerTransform(const c2d::Vector2f &position)
            : point(position), localToMain(c2d::Transform::Identity) {}

        // For nested widgets: position is expressed in the immediate parent's space.
        static PointerTransform fromParent(const c2d::Vector2f &position) {
            return PointerTransform(position);
        }

        // Extend the chain with a widget's local transform (child -> parent).
        PointerTransform child(const c2d::Transformable &object) const {
            return PointerTransform(point, localToMain * object.getTransform());
        }

        // Pointer position in the current widget's local coordinate space.
        c2d::Vector2f localPosition() const {
            return localToMain.getInverse().transformPoint(point);
        }

        bool contains(const c2d::Transformable &object) const {
            return contains(object.getLocalBounds());
        }

        bool contains(const c2d::FloatRect &bounds) const {
            const c2d::Vector2f local = localPosition();
            return local.x >= bounds.left && local.y >= bounds.top
                   && local.x < bounds.left + bounds.width
                   && local.y < bounds.top + bounds.height;
        }

    private:
        PointerTransform(const c2d::Vector2f &position, const c2d::Transform &transform)
            : point(position), localToMain(transform) {}

        c2d::Vector2f point;
        c2d::Transform localToMain;
    };

} // namespace pplay

#endif // PPLAY_POINTER_TRANSFORM_H
