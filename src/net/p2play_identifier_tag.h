#ifndef PPLAY_P2PLAY_IDENTIFIER_TAG_H
#define PPLAY_P2PLAY_IDENTIFIER_TAG_H

#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

namespace pplay::P2PlayCategoryTag {

    inline bool parseCategoryTag(const std::string &tag, std::string *out = nullptr) {
        constexpr char prefix[] = "category:";
        constexpr size_t prefixSize = sizeof(prefix) - 1;
        if (tag.size() <= prefixSize || tag.size() > 128 ||
            tag.compare(0, prefixSize, prefix) != 0) return false;
        const size_t labelSize = tag.size() - prefixSize;
        const char first = tag[prefixSize], last = tag.back();
        if (first == ' ' || last == ' ' || first == '\t' || last == '\t' ||
            first == '\r' || last == '\r' || first == '\n' || last == '\n') return false;
        for (size_t i = prefixSize; i < tag.size(); ++i) {
            const unsigned char ch = static_cast<unsigned char>(tag[i]);
            if (ch < 0x20 || ch == 0x7f) return false;
        }
        if (out) *out = tag.substr(prefixSize, labelSize);
        return true;
    }

} // namespace pplay::P2PlayCategoryTag

namespace pplay::P2PlayIdentifierTag {

    struct Identifier {
        std::string provider;
        std::string value;
    };

    inline bool providerChar(char c, bool first) noexcept {
        return (c >= 'a' && c <= 'z') ||
               (!first && c >= '0' && c <= '9') ||
               (!first && (c == '_' || c == '-'));
    }

    inline bool valueChar(char c) noexcept {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
               (c >= '0' && c <= '9') || c == '.' || c == '_' ||
               c == '~' || c == '+' || c == '-';
    }

    inline bool parseIdentifierTag(const std::string &tag, Identifier *out = nullptr) {
        if (tag.size() < 6 || tag.compare(0, 3, "id:") != 0) return false;
        const size_t separator = tag.find(':', 3);
        if (separator == std::string::npos || separator == 3 || separator - 3 > 24) return false;
        const size_t valueStart = separator + 1;
        if (valueStart >= tag.size() || tag.size() - valueStart > 96) return false;
        for (size_t i = 3; i < separator; ++i) {
            if (!providerChar(tag[i], i == 3)) return false;
        }
        for (size_t i = valueStart; i < tag.size(); ++i) {
            if (!valueChar(tag[i])) return false;
        }
        std::string provider = tag.substr(3, separator - 3);
        std::string value = tag.substr(valueStart);
        if (provider == "imdb") {
            std::string digits = value.rfind("tt", 0) == 0 ? value.substr(2) : value;
            if (digits.empty() || digits.size() > 94) return false;
            for (unsigned char c : digits) if (c < '0' || c > '9') return false;
            value = "tt" + digits;
        } else if (provider == "kinopoisk") {
            if (value.empty() || value.size() > 12) return false;
            for (unsigned char c : value) if (c < '0' || c > '9') return false;
            if (value.find_first_not_of('0') == std::string::npos) return false;
        }
        if (out) {
            out->provider = std::move(provider);
            out->value = std::move(value);
        }
        return true;
    }

    inline bool isIdentifierTag(const std::string &tag) noexcept {
        if (parseIdentifierTag(tag)) return true;
        return tag.rfind("id:", 0) == 0;
    }

    inline std::string firstCategoryTag(const std::vector<std::string> &tags) {
        for (const auto &tag : tags) {
            std::string label;
            if (P2PlayCategoryTag::parseCategoryTag(tag, &label)) return label;
        }
        return {};
    }

} // namespace pplay::P2PlayIdentifierTag

#endif // PPLAY_P2PLAY_IDENTIFIER_TAG_H
