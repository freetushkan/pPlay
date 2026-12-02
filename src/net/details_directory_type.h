#ifndef PPLAY_DETAILS_DIRECTORY_TYPE_H
#define PPLAY_DETAILS_DIRECTORY_TYPE_H

#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

namespace pplay::DetailsDirectoryType {

    enum class Kind {
        Unrelated,
        Service,
        Torrent,
        Directory
    };

    inline bool isTorrentHash(const std::string &hash) {
        return (hash.size() == 40 || hash.size() == 64) &&
               std::all_of(hash.begin(), hash.end(), [](unsigned char ch) {
                   return std::isxdigit(ch) != 0;
               });
    }

    // Called only for a path whose device type has already been identified as P2Play.
    // Every virtual root/management/catalog directory is service UI; only a torrent
    // root and its real nested content directories get an object type label.
    inline Kind p2playDirectory(const std::vector<std::string> &parts) {
        if (parts.empty()) return Kind::Service;
        if (parts[0] != ".p2play") return Kind::Unrelated;
        if (parts.size() < 2) return Kind::Service;

        if (parts[1] == "library" && parts.size() >= 3 && isTorrentHash(parts[2])) {
            if (parts.size() <= 4) return Kind::Torrent;
            return Kind::Directory;
        }
        if (parts[1] == "direct" && parts.size() == 3 && isTorrentHash(parts[2])) {
            return Kind::Torrent;
        }
        return Kind::Service;
    }

    // TorrServer exposes a virtual tree of torrents. The server root is a listing,
    // each first-level folder is a torrent, and [all files] is a service shortcut.
    inline Kind torrServerDirectory(const std::vector<std::string> &parts) {
        if (parts.empty()) return Kind::Service;
        if (parts.size() == 1) return Kind::Torrent;
        if (parts.size() == 2 && parts[1] == "[all files]") return Kind::Service;
        return Kind::Directory;
    }

} // namespace pplay::DetailsDirectoryType

#endif // PPLAY_DETAILS_DIRECTORY_TYPE_H
