#include "text_input_mapping.h"

#include <cassert>
#include <iostream>
#include <vector>

enum class Button { Confirm, Back, Other };
struct Mapping { Button button; int value; };

int main() {
    constexpr int kReturn = 1, kSpace = 2, kEscape = 3, kBackspace = 4, kRemoteBack = 5;
    const std::vector<Mapping> defaults = {
        {Button::Confirm, kReturn}, {Button::Confirm, kSpace},
        {Button::Back, kEscape}, {Button::Back, kBackspace},
        {Button::Back, kRemoteBack}, {Button::Other, kBackspace}
    };
    const auto textMapping = pplay::TextInputMapping::forTextEntry(
        defaults, Button::Confirm, kSpace, Button::Back, kBackspace);
    assert(textMapping.size() == 4);
    auto contains = [&](Button button, int key) {
        for (const auto &mapping : textMapping)
            if (mapping.button == button && mapping.value == key) return true;
        return false;
    };
    assert(contains(Button::Confirm, kReturn));
    assert(!contains(Button::Confirm, kSpace));
    assert(contains(Button::Back, kEscape));
    assert(!contains(Button::Back, kBackspace));
    assert(contains(Button::Back, kRemoteBack));
    assert(contains(Button::Other, kBackspace));

    // The full mapping is restored unchanged after the text-entry mode ends.
    assert(defaults.size() == 6);
    bool normalSpace = false, normalBackspace = false;
    for (const auto &mapping : defaults) {
        normalSpace |= mapping.button == Button::Confirm && mapping.value == kSpace;
        normalBackspace |= mapping.button == Button::Back && mapping.value == kBackspace;
    }
    assert(normalSpace && normalBackspace);
    std::cout << "PASS text input mapping: Space and Backspace are text, remote Back remains mapped\n";
}
