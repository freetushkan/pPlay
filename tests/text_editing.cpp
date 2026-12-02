#include "text_editing.h"

#include <cassert>
#include <iostream>

int main() {
    // Deleting to the left of the cursor removes complete UTF-8 code points,
    // including a four-byte emoji, and keeps the byte cursor at a valid boundary.
    std::string text = u8"Aé🙂Z";
    size_t cursor = text.find('Z');
    assert(cursor == 7);

    assert(pplay::TextEditing::erasePreviousCharacter(text, cursor));
    assert(text == u8"AéZ");
    assert(cursor == 3);

    assert(pplay::TextEditing::erasePreviousCharacter(text, cursor));
    assert(text == "AZ");
    assert(cursor == 1);

    assert(pplay::TextEditing::erasePreviousCharacter(text, cursor));
    assert(text == "Z");
    assert(cursor == 0);

    // Backspace at the beginning is a no-op, not navigation or wraparound.
    assert(!pplay::TextEditing::erasePreviousCharacter(text, cursor));
    assert(text == "Z");
    assert(cursor == 0);

    // Editing in the middle preserves the text to the right of the cursor.
    text = "one two";
    cursor = 5; // immediately after 't'
    assert(pplay::TextEditing::erasePreviousCharacter(text, cursor));
    assert(text == "one wo");
    assert(cursor == 4);

    // Clamp a stale cursor safely if the text was shortened externally.
    text = "x";
    cursor = 10;
    assert(pplay::TextEditing::erasePreviousCharacter(text, cursor));
    assert(text.empty());
    assert(cursor == 0);


    // Mouse/touch coordinates select UTF-8 byte boundaries using measured glyph
    // widths; a click on the visible caret and emoji never splits a code point.
    const std::string positioned = u8"Aé🙂Z";
    const auto unitWidth = [](const std::string &value) {
        size_t count = 0;
        for (unsigned char ch : value) {
            if ((ch & 0xC0) != 0x80) ++count;
        }
        return static_cast<float>(count);
    };
    assert(pplay::TextEditing::cursorAtLineX(positioned, 0, positioned.size(), 3, 0.1f, unitWidth) == 0);
    assert(pplay::TextEditing::cursorAtLineX(positioned, 0, positioned.size(), 3, 1.2f, unitWidth) == 1);
    assert(pplay::TextEditing::cursorAtLineX(positioned, 0, positioned.size(), 3, 2.4f, unitWidth) == 3);
    assert(pplay::TextEditing::cursorAtLineX(positioned, 0, positioned.size(), 3, 3.7f, unitWidth) == 7);
    assert(pplay::TextEditing::cursorAtLineX(positioned, 0, positioned.size(), 3, 4.8f, unitWidth) == positioned.size());

    const std::string multiline = "first\nsecond\nthird";
    const size_t secondStart = multiline.find("second");
    assert(pplay::TextEditing::cursorAtVisibleLineX(
        multiline, secondStart + 2, 0, 2, 2.2f, unitWidth) == 2);
    assert(pplay::TextEditing::cursorAtVisibleLineX(
        multiline, secondStart + 2, 1, 2, 2.4f, unitWidth) == secondStart + 2);
    assert(pplay::TextEditing::cursorAtVisibleLineX(
        multiline, secondStart + 2, 9, 2, 2.4f, unitWidth) == secondStart + 2);


    // Soft wrapping uses the same measured visual rows for display and hit testing.
    const std::string wrapped = "one two three four";
    const auto visual = pplay::TextEditing::visualLines(wrapped, 8.0f, unitWidth);
    assert(visual.size() == 3);
    assert(wrapped.substr(visual[0].start, visual[0].end - visual[0].start) == "one two");
    assert(wrapped.substr(visual[1].start, visual[1].end - visual[1].start) == "three");
    assert(wrapped.substr(visual[2].start, visual[2].end - visual[2].start) == "four");
    assert(pplay::TextEditing::visualLineForCursor(visual, 8) == 1);
    assert(pplay::TextEditing::visualLineForCursor(visual, 7) == 0);
    const std::string visibleWrapped = pplay::TextEditing::visibleTextWrapped(
        wrapped, 15, 2, 8.0f, unitWidth);
    assert(visibleWrapped == std::string("three\nf") + "\xE2\x94\x82" + "our");
    assert(pplay::TextEditing::cursorAtVisualLineX(
        wrapped, 15, 0, 2, 8.0f, 1.2f, unitWidth) == 9);
    assert(pplay::TextEditing::cursorAtVisualLineX(
        wrapped, 15, 1, 2, 8.0f, 0.1f, unitWidth) == 14);

    const std::string wrappedUtf8 = u8"ab é🙂 cd";
    const auto visualUtf8 = pplay::TextEditing::visualLines(wrappedUtf8, 5.0f, unitWidth);
    for (const auto &line : visualUtf8) {
        assert(line.start <= wrappedUtf8.size() && line.end <= wrappedUtf8.size());
        if (line.end < wrappedUtf8.size())
            assert((static_cast<unsigned char>(wrappedUtf8[line.end]) & 0xC0) != 0x80);
        if (line.next < wrappedUtf8.size())
            assert((static_cast<unsigned char>(wrappedUtf8[line.next]) & 0xC0) != 0x80);
    }
    const std::string hardAndSoft = "one two\nthree four";
    const auto hardLines = pplay::TextEditing::visualLines(hardAndSoft, 8.0f, unitWidth);
    assert(hardLines.size() == 3);
    assert(hardAndSoft.substr(hardLines[1].start, hardLines[1].end - hardLines[1].start) == "three");
    assert(hardAndSoft.substr(hardLines[2].start, hardLines[2].end - hardLines[2].start) == "four");

    std::cout << "PASS text editing: UTF-8 editing and pointer caret placement\n";
}
