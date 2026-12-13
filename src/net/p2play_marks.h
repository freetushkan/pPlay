#pragma once

// Comma-separated UI representation of the array-valued P2Play marks API.
#include <algorithm>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace pplay::P2PlayMarks {

    inline std::vector<std::string> split(const std::string &text) {
        std::vector<std::string> result;
        std::size_t pos = 0;
        while (pos <= text.size()) {
            const std::size_t end = text.find(',', pos);
            std::string value = text.substr(
                pos, end == std::string::npos ? std::string::npos : end - pos);
            const std::size_t first = value.find_first_not_of(" \t\r\n");
            if (first != std::string::npos) {
                const std::size_t last = value.find_last_not_of(" \t\r\n");
                value = value.substr(first, last - first + 1);
                if (std::find(result.begin(), result.end(), value) == result.end())
                    result.push_back(std::move(value));
            }
            if (end == std::string::npos) break;
            pos = end + 1;
        }
        return result;
    }

    inline std::string join(const std::vector<std::string> &marks) {
        std::string result;
        for (const std::string &mark : marks) {
            if (mark.empty()) continue;
            if (!result.empty()) result += ", ";
            result += mark;
        }
        return result;
    }

    template <typename Json>
    inline Json toJsonArray(const std::string &text) {
        Json result = Json::array();
        for (const std::string &mark : split(text)) result.push_back(mark);
        return result;
    }

    template <typename Json>
    inline std::string fromJson(const Json &value) {
        if (value.is_string()) return join(split(value.template get<std::string>()));
        if (!value.is_array()) return {};
        std::vector<std::string> result;
        for (const auto &item : value) {
            if (!item.is_string()) continue;
            for (std::string mark : split(item.template get<std::string>())) {
                if (std::find(result.begin(), result.end(), mark) == result.end())
                    result.push_back(std::move(mark));
            }
        }
        return join(result);
    }

} // namespace pplay::P2PlayMarks
