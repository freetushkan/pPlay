#include <cassert>
#include <string>
#include <utility>
#include <vector>

#include "p2play_service_help.h"
#include "details_service_help.h"

using pplay::P2PlayServiceHelp::isServiceEntry;
using pplay::P2PlayServiceHelp::translationKey;

int main() {
    const std::string root = ".p2play";

    const std::vector<std::pair<std::vector<std::string>, std::string>> actions = {
        {{root, "action", "add-torrent"}, "Add a P2Play torrent from a magnet URI, URL or local torrent file."},
        {{root, "action", "filter-library"}, "Search, filter and sort the torrents in your P2Play library."},
        {{root, "action", "find-lists"}, "Find published catalog lists by name or public key."},
        {{root, "action", "list-key"}, "Open a catalog list using its 64-character public key."},
        {{root, "action", "add-link"}, "Add a torrent using a magnet URI or an HTTP(S) link."},
        {{root, "action", "add-file"}, "Select a local .torrent file and add it to your P2Play library."},
        {{root, "action", "refresh-list", "aabb"}, "Refresh this list's manifest and its current entries."},
        {{root, "action", "retry-list", "aabb"}, "Retry downloading this list's manifest after a previous failure."},
        {{root, "action", "subscribe", "aabb"}, "Subscribe to this catalog list after its manifest is available."},
        {{root, "action", "catalog-shards", "aabb"}, "Choose which catalog shards to download and keep."},
        {{root, "action", "catalog-budget", "aabb"}, "Set the maximum amount of catalog data downloaded for this list."},
        {{root, "action", "unsubscribe", "aabb"}, "Stop following this list; torrents already in your library are kept."},
        {{root, "action", "search-list", "aabb"}, "Search for torrent records contained in this catalog list."},
        {{root, "action", "remove", "aabb"}, "Remove this torrent from your library without affecting other users."}
    };
    for (const auto &entry : actions) {
        assert(isServiceEntry(entry.first));
        const char *key = translationKey(entry.first);
        assert(key != nullptr && entry.second == key);
    }

    const std::vector<std::pair<std::vector<std::string>, std::string>> pages = {
        {{root, "library"}, "Browse the torrents added to your P2Play library."},
        {{root, "catalogs"}, "Browse published catalog lists and open a list to inspect its torrents."},
        {{root, "add"}, "Choose whether to add a magnet/link or a local .torrent file."},
        {{root, "search"}, "Search for torrents across all available P2Play catalog lists."},
        {{root, "tags"}, "Browse catalog records by category or tag."},
        {{root, "lists"}, "Browse the catalog lists available on this P2Play server."},
        {{root, "discover"}, "Discover catalog lists shared by other P2Play servers."}
    };
    for (const auto &entry : pages) {
        assert(isServiceEntry(entry.first));
        const char *key = translationKey(entry.first);
        assert(key != nullptr && entry.second == key);
    }

    assert(!isServiceEntry({root}));
    assert(!isServiceEntry({root, "history"}));
    assert(!isServiceEntry({root, "file", "library", "hash", "0", "video.mkv"}));
    assert(!isServiceEntry({"ordinary", "path"}));
    assert(translationKey({root, "action"} ) == nullptr);
    assert(translationKey({root, "action", "unknown"}) == nullptr);
    assert(translationKey({root, "history"}) == nullptr);
    assert(translationKey({"ordinary", "path"}) == nullptr);

    using pplay::FilerDetailsServiceHelp::append;
    assert(append("torrent details", "service help", false) == "torrent details");
    assert(append("", "service help", false).empty());
    assert(append("torrent details", "service help", true) == "torrent details\n\nservice help");
    assert(append("", "service help", true) == "service help");
    assert(append("torrent details", "", true) == "torrent details");

    return 0;
}
