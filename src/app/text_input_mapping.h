#ifndef PPLAY_TEXT_INPUT_MAPPING_H
#define PPLAY_TEXT_INPUT_MAPPING_H

#include <algorithm>
#include <vector>

namespace pplay::TextInputMapping {

    // Remove only shortcuts that collide with ordinary text editing. Other
    // mappings for the same key (for example a remote's dedicated Back key)
    // remain untouched.
    template <typename Mapping, typename Button, typename Scancode>
    std::vector<Mapping> forTextEntry(const std::vector<Mapping> &defaults,
                                      Button confirmButton, Scancode spaceKey,
                                      Button backButton, Scancode backspaceKey) {
        auto mapping = defaults;
        mapping.erase(std::remove_if(mapping.begin(), mapping.end(), [&](const Mapping &key) {
            return (key.button == confirmButton && key.value == spaceKey) ||
                   (key.button == backButton && key.value == backspaceKey);
        }), mapping.end());
        return mapping;
    }

} // namespace pplay::TextInputMapping

#endif // PPLAY_TEXT_INPUT_MAPPING_H
