#ifndef PPLAY_P2PLAY_SERVICE_HELP_H
#define PPLAY_P2PLAY_SERVICE_HELP_H

#include <string>
#include <vector>

namespace pplay::P2PlayServiceHelp {

    inline bool isServiceEntry(const std::vector<std::string> &parts) noexcept {
        return parts.size() >= 2 && parts[0] == ".p2play" &&
            (parts[1] == "action" ||
             (parts.size() == 2 && parts[1] != "file" && parts[1] != "history"));
    }

    inline const char *translationKey(const std::vector<std::string> &parts) noexcept {
        if (!isServiceEntry(parts)) return nullptr;

        if (parts[1] == "action" && parts.size() >= 3) {
            const std::string &action = parts[2];
            if (action == "add-torrent") return "Add a P2Play torrent from a magnet URI, URL or local torrent file.";
            if (action == "filter-library") return "Search, filter and sort the torrents in your P2Play library.";
            if (action == "find-lists") return "Find published catalog lists by name or public key.";
            if (action == "list-key") return "Open a catalog list using its 64-character public key.";
            if (action == "add-link") return "Add a torrent using a magnet URI or an HTTP(S) link.";
            if (action == "add-file") return "Select a local .torrent file and add it to your P2Play library.";
            if (action == "refresh-list") return "Refresh this list's manifest and its current entries.";
            if (action == "retry-list") return "Retry downloading this list's manifest after a previous failure.";
            if (action == "subscribe") return "Subscribe to this catalog list after its manifest is available.";
            if (action == "catalog-shards") return "Choose which catalog shards to download and keep.";
            if (action == "catalog-budget") return "Set the maximum amount of catalog data downloaded for this list.";
            if (action == "unsubscribe") return "Stop following this list; torrents already in your library are kept.";
            if (action == "search-list") return "Search for torrent records contained in this catalog list.";
            if (action == "remove") return "Remove this torrent from your library without affecting other users.";
            return nullptr;
        }

        if (parts.size() != 2) return nullptr;
        if (parts[1] == "library") return "Browse the torrents added to your P2Play library.";
        if (parts[1] == "catalogs") return "Browse published catalog lists and open a list to inspect its torrents.";
        if (parts[1] == "add") return "Choose whether to add a magnet/link or a local .torrent file.";
        if (parts[1] == "search") return "Search for torrents across all available P2Play catalog lists.";
        if (parts[1] == "tags") return "Browse catalog records by category or tag.";
        if (parts[1] == "lists") return "Browse the catalog lists available on this P2Play server.";
        if (parts[1] == "discover") return "Discover catalog lists shared by other P2Play servers.";
        return nullptr;
    }

} // namespace pplay::P2PlayServiceHelp

#endif // PPLAY_P2PLAY_SERVICE_HELP_H
