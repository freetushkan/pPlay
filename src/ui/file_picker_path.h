#ifndef PPLAY_FILE_PICKER_PATH_H
#define PPLAY_FILE_PICKER_PATH_H

#include <algorithm>
#include <string>
#include <vector>

namespace pplay::FilePickerPath {

// Normalize a FilePicker path independently of Paths::normalizePath(), whose
// trailing "/.." marker is intentional for the Filer but is not an openable path.
inline std::string normalizeDirectory(const std::string &path) {
    if (path.empty()) return "/";

    std::string prefix;
    std::string rest;
    bool absolute = false;

    const size_t scheme = path.find("://");
    if (scheme != std::string::npos) {
        const size_t pathStart = path.find_first_of("/\\", scheme + 3);
        if (pathStart == std::string::npos) return path + "/";
        prefix = path.substr(0, pathStart);
        rest = path.substr(pathStart);
        std::replace(rest.begin(), rest.end(), '\\', '/');
        absolute = true;
    } else {
        const size_t volume = path.find(":/");
        if (volume != std::string::npos) {
            prefix = path.substr(0, volume + 1);
            rest = path.substr(volume + 1);
            absolute = true;
        } else {
            rest = path;
            absolute = rest.front() == '/';
        }
    }

    std::vector<std::string> segments;
    size_t start = 0;
    while (start <= rest.size()) {
        const size_t end = rest.find('/', start);
        const std::string part = rest.substr(start,
            end == std::string::npos ? std::string::npos : end - start);
        if (!part.empty() && part != ".") {
            if (part == "..") {
                if (!segments.empty() && segments.back() != "..") {
                    segments.pop_back();
                } else if (!absolute) {
                    segments.push_back(part);
                }
            } else {
                segments.push_back(part);
            }
        }
        if (end == std::string::npos) break;
        start = end + 1;
    }

    std::string normalized = prefix;
    if (absolute) normalized += "/";
    for (const std::string &part : segments) {
        if (!normalized.empty() && normalized.back() != '/') normalized += "/";
        normalized += part;
    }
    if (normalized.empty()) return absolute ? "/" : ".";
    return normalized;
}

inline std::string rootDirectory(const std::string &path) {
    const std::string current = normalizeDirectory(path);
    const size_t volume = current.find(":/");
    if (volume != std::string::npos) return current.substr(0, volume + 2);
    if (!current.empty() && current.front() == '/') return "/";
    return ".";
}

inline std::string parentDirectory(const std::string &path) {
    const std::string current = normalizeDirectory(path);
    std::string root;

    const size_t scheme = current.find("://");
    if (scheme != std::string::npos) {
        const size_t firstPathSlash = current.find('/', scheme + 3);
        root = firstPathSlash == std::string::npos ? current + "/"
                                                   : current.substr(0, firstPathSlash + 1);
    } else {
        const size_t volume = current.find(":/");
        if (volume != std::string::npos) root = current.substr(0, volume + 2);
        else if (!current.empty() && current.front() == '/') root = "/";
    }

    if (!root.empty() && current == root) return current;
    const size_t slash = current.find_last_of('/');
    if (slash == std::string::npos) return ".";
    if (root.empty()) return slash == 0 ? "/" : current.substr(0, slash);

    const size_t rootSlash = root.back() == '/' ? root.size() - 1 : root.find_last_of('/');
    if (slash <= rootSlash) return root;
    return current.substr(0, slash);
}

inline bool isWithinRoot(const std::string &path, const std::string &rootPath) {
    const std::string normalizedPath = normalizeDirectory(path);
    const std::string root = normalizeDirectory(rootPath);
    if (normalizedPath == root) return true;
    if (root.empty() || normalizedPath.size() <= root.size() ||
        normalizedPath.compare(0, root.size(), root) != 0) return false;
    return root.back() == '/' || normalizedPath[root.size()] == '/';
}

} // namespace pplay::FilePickerPath

#endif // PPLAY_FILE_PICKER_PATH_H
