#ifndef PPLAY_P2PLAY_LIST_UI_H
#define PPLAY_P2PLAY_LIST_UI_H

#include <algorithm>
#include <cctype>
#include <limits>
#include <map>
#include <string>
#include <vector>

#include "p2play_identifier_tag.h"

namespace pplay::P2PlayListUi {

    constexpr int kTorrentBrowseLimit = 300;

    // MediaMesh selector syntax: "*" includes every shard and "!name" excludes one.
    // Keep the default subscription future-proof so new/custom shards are included.
    inline std::vector<std::string> defaultSubscriptionShards() {
        return {"*", "!anime"};
    }

    inline bool allShardsRequested(const std::vector<std::string> &requested) {
        return std::find(requested.begin(), requested.end(), "*") != requested.end();
    }

    inline bool shardRequested(const std::vector<std::string> &requested, const std::string &shard) {
        if (allShardsRequested(requested)) {
            return std::find(requested.begin(), requested.end(), "!" + shard) == requested.end();
        }
        return std::find(requested.begin(), requested.end(), shard) != requested.end();
    }

    inline void toggleAllShards(std::vector<std::string> &requested) {
        if (allShardsRequested(requested)) requested.clear();
        else requested = {"*"};
    }

    inline void toggleShardSelection(std::vector<std::string> &requested, const std::string &shard) {
        if (allShardsRequested(requested)) {
            const std::string exclusion = "!" + shard;
            const auto found = std::find(requested.begin(), requested.end(), exclusion);
            if (found == requested.end()) requested.push_back(exclusion);
            else requested.erase(found);
            return;
        }
        const auto found = std::find(requested.begin(), requested.end(), shard);
        if (found == requested.end()) requested.push_back(shard);
        else requested.erase(found);
    }

    // /api/lists/discover reports remote HAVE peers in "holders" and this node's
    // local copy separately in "subscribed". Show the total copies, including us.
    inline int holdersIncludingLocal(int remoteHolders, bool locallySubscribed) noexcept {
        int count = std::max(0, remoteHolders);
        if (locallySubscribed && count < std::numeric_limits<int>::max()) ++count;
        return count;
    }

    inline std::string formatHolderCount(int remoteHolders, bool locallySubscribed,
                                          const std::string &holdersLabel) {
        return holdersLabel + ": " +
               std::to_string(holdersIncludingLocal(remoteHolders, locallySubscribed));
    }

    inline std::string formatListLabel(const std::string &name, int remoteHolders,
                                       bool locallySubscribed, const std::string &holdersLabel) {
        return name + " (" + formatHolderCount(remoteHolders, locallySubscribed, holdersLabel) + ")";
    }

    inline bool isTorrentHash(const std::string &hash) {
        return (hash.size() == 40 || hash.size() == 64) &&
               std::all_of(hash.begin(), hash.end(), [](unsigned char ch) {
                   return std::isxdigit(ch) != 0;
               });
    }

    // Native API revisions expose the infohash as "hash"; older wire adapters may
    // retain the core's "ih" field. Accept either without dropping valid results.
    inline std::string catalogRecordHash(const std::string &hash, const std::string &ih) {
        return hash.empty() ? ih : hash;
    }

    // The caller supplies only labels extracted from valid category:<label> tags.
    // Unknown custom category labels remain visible as-is.
    inline std::string catalogTagTranslationKey(const std::string &tag) {
        size_t first = tag.find_first_not_of(" \t\r\n");
        if (first == std::string::npos) return tag;
        size_t last = tag.find_last_not_of(" \t\r\n");
        std::string folded = tag.substr(first, last - first + 1);
        std::transform(folded.begin(), folded.end(), folded.begin(),
                       [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
        // These are the catalog tag names produced by our grabber/publisher
        // profiles. Do not translate arbitrary film genres that are not catalog tags.
        static const std::map<std::string, std::string> known = {
            {"anime", "Anime"}, {"other", "Other"},
            {"movie", "Movies"}, {"movies", "Movies"},
            {"movieuhd", "Movies UHD"}, {"movies-uhd", "Movies UHD"},
            {"series", "Series"},
            {"cartoonmovie", "Cartoon Movies"}, {"cartoonseries", "Cartoon Series"},
            {"cartoons", "Cartoons"},
            {"docmovie", "Documentary Movies"}, {"docseries", "Documentary Series"},
            {"documentaries", "Documentaries"},
            {"tvshow", "TV"}, {"tv", "TV"},
            {"music", "Music"}
        };
        const auto it = known.find(folded);
        return it == known.end() ? tag : it->second;
    }

    inline std::vector<std::string> visibleCatalogTags(const std::vector<std::string> &tags) {
        std::map<std::string, std::string> unique;
        for (const auto &raw : tags) {
            std::string label;
            if (!P2PlayCategoryTag::parseCategoryTag(raw, &label)) continue;
            std::string folded = label;
            std::transform(folded.begin(), folded.end(), folded.begin(),
                           [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
            unique.emplace(std::move(folded), std::move(label));
        }
        std::vector<std::string> result;
        result.reserve(unique.size());
        for (const auto &tag : unique) result.push_back(tag.second);
        return result;
    }

    inline bool isAllRecordsPath(const std::vector<std::string> &parts) {
        return parts.size() == 3 && parts[0] == ".p2play" &&
               parts[1] == "search" && parts[2] == "all";
    }

    inline bool isTagSearchPath(const std::vector<std::string> &parts) {
        return parts.size() >= 4 && parts[0] == ".p2play" &&
               parts[1] == "search" && parts[2] == "tag" && !parts[3].empty();
    }

    inline bool isTagBrowsePath(const std::vector<std::string> &parts) {
        return (parts.size() == 2 && parts[0] == ".p2play" && parts[1] == "tags") ||
               (parts.size() == 3 && parts[0] == ".p2play" && parts[1] == "discover" &&
                parts[2] == "__tags__") ||
               isAllRecordsPath(parts) || isTagSearchPath(parts);
    }

    // Service directories use symbols that distinguish their purpose from ordinary
    // folders. Entries inside a real torrent deliberately fall back to file_folder.
    inline std::string directoryIcon(const std::vector<std::string> &parts) {
        if (parts.size() < 2 || parts[0] != ".p2play") return {};
        const auto &section = parts[1];
        if (section == "library") {
            if (parts.size() == 2 || (parts.size() >= 3 && parts[2].rfind("q-", 0) == 0))
                return "p2play_library.png";
            if (parts.size() >= 3 && isTorrentHash(parts[2])) return "file_folder.png";
        }
        if (section == "history") return "time.png";
        if (section == "add") return "net_add.png";
        if (section == "search") {
            if (isTagSearchPath(parts) || isAllRecordsPath(parts)) return "p2play_tags.png";
            return "p2play_search.png";
        }
        if (section == "tags") return "p2play_tags.png";
        if (section == "catalogs" || section == "lists" || section == "disabled")
            return "p2play_lists.png";
        if (section == "discover")
            return parts.size() == 3 && parts[2] == "__tags__" ? "p2play_tags.png" : "p2play_search.png";
        if (section == "list") {
            if (parts.size() == 4 && parts[3] == "torrents") return "file_folder.png";
            return "p2play_lists.png";
        }
        if (section == "results") return "p2play_search.png";
        if (section == "action") {
            if (parts.size() < 3) return "p2play_lists.png";
            const auto &action = parts[2];
            if (action == "find-lists" || action == "list-key" || action == "search-list")
                return "p2play_search.png";
            if (action == "filter-library") return "p2play_library.png";
            if (action == "search-torrents") return "p2play_search.png";
            if (action == "add-torrent" || action == "add-file" || action == "add-link")
                return "net_add.png";
            return "p2play_lists.png";
        }
        if (section == "result" || section == "direct") return "file_folder.png";
        return {};
    }

    // Legacy persisted root sentinels must be normalized back to the network root.
    inline std::string catalogHashForDetails(const std::vector<std::string> &parts) {
        if (parts.size() < 3 || parts[0] != ".p2play") return {};
        if (parts[1] == "result" && parts.size() == 3)
            return isTorrentHash(parts[2]) ? parts[2] : std::string();
        if (parts[1] == "library" || parts[1] == "direct")
            return isTorrentHash(parts[2]) ? parts[2] : std::string();
        if (parts[1] != "file" || parts.size() < 4) return {};
        const size_t hashPart = (parts[2] == "library" || parts[2] == "progress" ||
                                 parts[2] == "direct") ? 3 : 2;
        return hashPart < parts.size() && isTorrentHash(parts[hashPart])
                   ? parts[hashPart] : std::string();
    }

    inline bool isP2PlayRootSentinel(const std::vector<std::string> &parts) {
        return parts.empty() || (parts.size() == 1 && parts[0] == ".p2play");
    }

    // A selected virtual directory used to be persisted as its parent, producing the
    // unsupported bare ".p2play" path on restore. Keep actual directory paths intact;
    // a bare sentinel is repaired to the network root by the caller.
    inline bool isP2PlayVirtualDirectory(const std::vector<std::string> &parts) {
        return parts.size() >= 2 && parts[0] == ".p2play" &&
               parts[1] != "action" && parts[1] != "file";
    }

    // A selected list directory is the earliest reliable point at which the UI
    // already has both its public key and display name. Cache it before navigating
    // deeper so breadcrumbs never have to wait for a status/discovery request.
    inline std::string catalogListKeyForName(const std::vector<std::string> &parts) {
        if (parts.size() != 3 || parts[0] != ".p2play" || parts[1] != "list" ||
            parts[2].size() != 64) return {};
        return std::all_of(parts[2].begin(), parts[2].end(), [](unsigned char c) {
            return std::isxdigit(c) != 0;
        }) ? parts[2] : std::string();
    }

    inline bool isTorrentBrowsePath(const std::vector<std::string> &parts) {
        return parts.size() == 4 && parts[0] == ".p2play" && parts[1] == "list" &&
               parts[3] == "torrents" && !catalogListKeyForName({parts[0], parts[1], parts[2]}).empty();
    }

} // namespace pplay::P2PlayListUi

#endif // PPLAY_P2PLAY_LIST_UI_H
