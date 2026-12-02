#ifndef PPLAY_TEXT_EDITING_H
#define PPLAY_TEXT_EDITING_H

#include <algorithm>
#include <cstddef>
#include <string>
#include <vector>

namespace pplay::TextEditing {

    // UTF-8 byte offsets are kept throughout the editor; cursor movement and
    // deletion must therefore stop at code-point boundaries.
    inline size_t previousCharacter(const std::string &text, size_t position) {
        position = std::min(position, text.size());
        if (position == 0) return 0;
        --position;
        while (position > 0 && (static_cast<unsigned char>(text[position]) & 0xC0) == 0x80) {
            --position;
        }
        return position;
    }

    inline size_t nextCharacter(const std::string &text, size_t position) {
        if (position >= text.size()) return text.size();
        ++position;
        while (position < text.size() &&
               (static_cast<unsigned char>(text[position]) & 0xC0) == 0x80) {
            ++position;
        }
        return position;
    }

    // Map a horizontal text-field coordinate to the nearest UTF-8 byte boundary
    // on one source line. measure() returns rendered width; include the visible
    // cursor glyph so mouse/touch coordinates stay aligned around the caret.
    template <typename Measure>
    inline size_t cursorAtLineX(const std::string &text, size_t lineStart, size_t lineEnd,
                                size_t cursor, float x, Measure measure) {
        lineStart = std::min(lineStart, text.size());
        lineEnd = std::min(std::max(lineStart, lineEnd), text.size());
        cursor = std::min(cursor, text.size());
        if (cursor > 0 && cursor < text.size() &&
            (static_cast<unsigned char>(text[cursor]) & 0xC0) == 0x80) {
            cursor = previousCharacter(text, cursor);
        }
        const std::string marker = "\xE2\x94\x82";
        std::string prefix;
        size_t position = lineStart;
        while (position < lineEnd) {
            if (position == cursor) {
                const float before = measure(prefix);
                const float after = measure(prefix + marker);
                if (x <= (before + after) * 0.5f) return cursor;
                prefix += marker;
            }
            const size_t next = std::min(nextCharacter(text, position), lineEnd);
            const std::string glyph = text.substr(position, next - position);
            const float before = measure(prefix);
            const float after = measure(prefix + glyph);
            if (x < (before + after) * 0.5f) return position;
            prefix += glyph;
            position = next;
        }
        if (cursor == lineEnd) {
            const float before = measure(prefix);
            const float after = measure(prefix + marker);
            if (x <= (before + after) * 0.5f) return cursor;
        }
        return lineEnd;
    }

    // visibleText() keeps a window of lines around the existing cursor. Resolve
    // the clicked row against the same window and then map its x position.
    template <typename Measure>
    inline size_t cursorAtVisibleLineX(const std::string &text, size_t cursor,
                                       int visibleRow, int maxLines, float x, Measure measure) {
        cursor = std::min(cursor, text.size());
        if (cursor > 0 && cursor < text.size() &&
            (static_cast<unsigned char>(text[cursor]) & 0xC0) == 0x80) {
            cursor = previousCharacter(text, cursor);
        }
        size_t cursorLine = 0, lineCount = 1;
        for (size_t i = 0; i < text.size(); ++i) {
            if (text[i] == '\n') {
                ++lineCount;
                if (i < cursor) ++cursorLine;
            }
        }
        maxLines = std::max(1, maxLines);
        size_t firstLine = 0;
        if (lineCount > static_cast<size_t>(maxLines)) {
            firstLine = cursorLine >= static_cast<size_t>(maxLines / 2)
                            ? cursorLine - static_cast<size_t>(maxLines / 2) : 0;
            firstLine = std::min(firstLine, lineCount - static_cast<size_t>(maxLines));
        }
        const size_t visibleCount = std::min(static_cast<size_t>(maxLines), lineCount);
        const size_t row = static_cast<size_t>(std::max(0, std::min(
            visibleRow, static_cast<int>(visibleCount) - 1)));
        const size_t targetLine = firstLine + row;
        size_t lineStart = 0;
        for (size_t line = 0; line < targetLine; ++line) {
            const size_t newline = text.find('\n', lineStart);
            if (newline == std::string::npos) return text.size();
            lineStart = newline + 1;
        }
        const size_t newline = text.find('\n', lineStart);
        const size_t lineEnd = newline == std::string::npos ? text.size() : newline;
        return cursorAtLineX(text, lineStart, lineEnd, cursor, x, measure);
    }


    struct VisualLine { size_t start = 0; size_t end = 0; size_t next = 0; };

    // Shared layout model for visible text and pointer hit-testing. Offsets refer
    // to the original UTF-8 byte string; hard newlines and soft-wrap spaces are
    // tracked separately so a caret never splits a code point.
    template <typename Measure>
    inline std::vector<VisualLine> visualLines(const std::string &text, float maxWidth,
                                                Measure measure) {
        std::vector<VisualLine> lines;
        if (text.empty()) return {{0, 0, 0}};
        maxWidth = maxWidth > 0.0f ? maxWidth : 1.0e30f;
        size_t paragraphStart = 0;
        while (paragraphStart <= text.size()) {
            const size_t newline = text.find('\n', paragraphStart);
            const size_t paragraphEnd = newline == std::string::npos ? text.size() : newline;
            if (paragraphStart == paragraphEnd) {
                lines.push_back({paragraphStart, paragraphEnd,
                                 newline == std::string::npos ? paragraphEnd : paragraphEnd + 1});
            } else {
                size_t lineStart = paragraphStart;
                while (lineStart < paragraphEnd) {
                    size_t fit = lineStart, lastSpace = std::string::npos, position = lineStart;
                    while (position < paragraphEnd) {
                        const size_t next = std::min(nextCharacter(text, position), paragraphEnd);
                        const float width = measure(text.substr(lineStart, next - lineStart));
                        if (width > maxWidth && fit > lineStart) break;
                        fit = next;
                        if (text[position] == ' ' && position > lineStart) lastSpace = position;
                        position = next;
                        if (width > maxWidth) break;
                    }
                    if (fit >= paragraphEnd) {
                        lines.push_back({lineStart, paragraphEnd,
                                         newline == std::string::npos ? paragraphEnd : paragraphEnd + 1});
                        lineStart = paragraphEnd;
                    } else {
                        const size_t lineEnd =
                            lastSpace != std::string::npos && lastSpace < fit ? lastSpace : fit;
                        size_t nextStart = lineEnd;
                        if (lineEnd == lastSpace) {
                            while (nextStart < paragraphEnd && text[nextStart] == ' ') ++nextStart;
                        }
                        if (nextStart <= lineStart) nextStart = fit;
                        lines.push_back({lineStart, lineEnd, nextStart});
                        lineStart = nextStart;
                    }
                }
            }
            if (newline == std::string::npos) break;
            paragraphStart = newline + 1;
            if (paragraphStart == text.size()) {
                lines.push_back({paragraphStart, paragraphStart, paragraphStart});
                break;
            }
        }
        return lines;
    }

    inline size_t visualLineForCursor(const std::vector<VisualLine> &lines, size_t cursor) {
        if (lines.empty()) return 0;
        for (size_t i = 0; i < lines.size(); ++i) {
            const auto &line = lines[i];
            if (cursor >= line.start && cursor <= line.end) return i;
            if (cursor > line.end && cursor < line.next) return i;
        }
        return lines.size() - 1;
    }

    inline size_t firstVisibleLine(const std::vector<VisualLine> &lines, size_t cursorLine,
                                   int maxLines) {
        if (lines.empty()) return 0;
        const size_t visible = static_cast<size_t>(std::max(1, maxLines));
        if (lines.size() <= visible) return 0;
        const size_t first = cursorLine >= visible / 2 ? cursorLine - visible / 2 : 0;
        return std::min(first, lines.size() - visible);
    }

    template <typename Measure>
    inline std::string visibleTextWrapped(const std::string &text, size_t cursor, int maxLines,
                                          float maxWidth, Measure measure) {
        cursor = std::min(cursor, text.size());
        const auto lines = visualLines(text, maxWidth, measure);
        if (lines.empty()) return {};
        const size_t cursorLine = visualLineForCursor(lines, cursor);
        const size_t first = firstVisibleLine(lines, cursorLine, maxLines);
        const size_t count = std::min(lines.size(), first + static_cast<size_t>(std::max(1, maxLines)));
        const std::string marker = "\xE2\x94\x82";
        std::string out;
        for (size_t i = first; i < count; ++i) {
            const auto &line = lines[i];
            std::string shown = text.substr(line.start, line.end - line.start);
            if (i == cursorLine) {
                const size_t offset = cursor >= line.start && cursor <= line.end
                                          ? cursor - line.start : shown.size();
                shown.insert(std::min(offset, shown.size()), marker);
            }
            if (shown.empty()) shown = " ";
            if (i > first) out += '\n';
            out += shown;
        }
        return out;
    }

    template <typename Measure>
    inline size_t cursorAtVisualLineX(const std::string &text, size_t cursor, int visibleRow,
                                      int maxLines, float maxWidth, float x, Measure measure) {
        cursor = std::min(cursor, text.size());
        const auto lines = visualLines(text, maxWidth, measure);
        if (lines.empty()) return 0;
        const size_t cursorLine = visualLineForCursor(lines, cursor);
        const size_t first = firstVisibleLine(lines, cursorLine, maxLines);
        const size_t count = std::min(lines.size(), first + static_cast<size_t>(std::max(1, maxLines)));
        const size_t row = static_cast<size_t>(std::max(0, std::min(
            visibleRow, static_cast<int>(count - first) - 1)));
        const auto &line = lines[first + row];
        const size_t lineCursor = cursor >= line.start && cursor <= line.end ? cursor : line.end;
        return cursorAtLineX(text, line.start, line.end, lineCursor, x, measure);
    }

    // Delete exactly one UTF-8 code point to the left of the cursor.
    // Returns false at the beginning of the text.
    inline bool erasePreviousCharacter(std::string &text, size_t &cursor) {
        cursor = std::min(cursor, text.size());
        if (cursor == 0) return false;
        const size_t start = previousCharacter(text, cursor);
        text.erase(start, cursor - start);
        cursor = start;
        return true;
    }

} // namespace pplay::TextEditing

#endif // PPLAY_TEXT_EDITING_H
