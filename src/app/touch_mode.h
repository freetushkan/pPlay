#ifndef PPLAY_TOUCH_MODE_H
#define PPLAY_TOUCH_MODE_H

namespace pplay {
    // Auto follows the detected device capability; Off and On are explicit overrides.
    inline bool touchModeEnabled(int configuredMode, bool detectedTouchDevice) {
        if (configuredMode > 0) return true;
        if (configuredMode == 0) return false;
        return detectedTouchDevice;
    }
}

#endif // PPLAY_TOUCH_MODE_H
