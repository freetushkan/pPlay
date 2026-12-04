// Small, dependency-free predicates shared by the native P2Play library UI and its tests.
#ifndef PPLAY_P2PLAY_ACTIVITY_H
#define PPLAY_P2PLAY_ACTIVITY_H

#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <vector>

namespace pplay::P2PlayActivity {
    // Core::status() uses 1 (getting info), 2 (preload), 3 (working) for active
    // sessions; 4 (closed) and 5 (stored) are not active.
    inline bool isActiveState(int state) noexcept {
        return state >= 1 && state <= 3;
    }

    inline bool isTorrentHash(const std::string &hash) {
        return (hash.size() == 40 || hash.size() == 64) &&
               std::all_of(hash.begin(), hash.end(), [](unsigned char ch) {
                   return std::isxdigit(ch) != 0;
               });
    }

    // The P2Play network root is now the library listing. Keep recognizing the
    // old virtual library directory so persisted paths and older callers migrate safely.
    inline bool isLibraryRoot(const std::vector<std::string> &parts) {
        return parts.empty() ||
               (parts.size() == 2 && parts[0] == ".p2play" && parts[1] == "library");
    }

    inline bool isHistoryRoot(const std::vector<std::string> &parts) {
        return parts.size() == 2 && parts[0] == ".p2play" && parts[1] == "progress";
    }

    // The Filer may be showing either the full library or a filtered/sorted
    // listing. Do not refresh while inside an individual torrent folder.
    inline bool isLibraryListing(const std::vector<std::string> &parts) {
        if (isLibraryRoot(parts)) return true;
        if (parts.size() != 6 || parts[0] != ".p2play" || parts[1] != "library" ||
            parts[2].rfind("q-", 0) != 0) return false;
        const bool validCategory = parts[3] == "all" || parts[3].rfind("category-", 0) == 0;
        const bool validSort = parts[4] == "date" || parts[4] == "title" || parts[4] == "size";
        const bool validOrder = parts[5] == "asc" || parts[5] == "desc";
        return validCategory && validSort && validOrder;
    }

    // Real torrent directories include the library entry and all nested content folders.
    // The library/history/search section roots are deliberately excluded.
    inline bool isLibraryContentsDirectory(const std::vector<std::string> &parts) {
        return parts.size() >= 4 && parts[0] == ".p2play" && parts[1] == "library" &&
               isTorrentHash(parts[2]);
    }

    // Only the top-level folder for a library torrent gets the activity marker:
    // .p2play/library/<infohash>/<title>. Nested media folders must not.
    inline bool isLibraryTorrentDirectory(const std::vector<std::string> &parts) {
        return parts.size() == 4 && parts[0] == ".p2play" && parts[1] == "library" &&
               isTorrentHash(parts[2]);
    }

    // Production cache used by the library rows. Partial/search pages only update
    // hashes they contain; only a verified complete snapshot removes unseen hashes.
    // The account key includes the normalized server root and authenticated username.
    class LibraryActivityCache {
    public:
        void observe(const std::string &account, const std::map<std::string, bool> &states,
                     bool completeSnapshot) {
            if (account.empty()) return;
            std::lock_guard<std::mutex> lock(mutex_);
            auto &active = activeByAccount_[account];
            const auto previous = active;
            if (completeSnapshot) active.clear();
            for (const auto &entry : states) {
                const std::string hash = normalizeHash(entry.first);
                if (hash.empty()) continue;
                if (entry.second) active.insert(hash);
                else active.erase(hash);
            }
            if (active != previous) {
                unsigned int &generation = generations_[account];
                ++generation;
                if (generation == 0) ++generation;
            }
        }

        void observeRates(const std::string &account, const std::map<std::string, double> &rates,
                          bool completeSnapshot) {
            if (account.empty()) return;
            std::lock_guard<std::mutex> lock(mutex_);
            auto &known = downloadRatesByAccount_[account];
            if (completeSnapshot) known.clear();
            for (const auto &entry : rates) {
                const std::string hash = normalizeHash(entry.first);
                if (hash.empty() || !std::isfinite(entry.second) || entry.second < 0) continue;
                known[hash] = entry.second;
            }
        }

        bool downloadRate(const std::string &account, const std::string &hash, double *rate) const {
            if (account.empty() || rate == nullptr) return false;
            const std::string normalized = normalizeHash(hash);
            if (normalized.empty()) return false;
            std::lock_guard<std::mutex> lock(mutex_);
            const auto accountIt = downloadRatesByAccount_.find(account);
            if (accountIt == downloadRatesByAccount_.end()) return false;
            const auto rateIt = accountIt->second.find(normalized);
            if (rateIt == accountIt->second.end()) return false;
            *rate = rateIt->second;
            return true;
        }

        void observeUploadRates(const std::string &account, const std::map<std::string, double> &rates,
                                bool completeSnapshot) {
            if (account.empty()) return;
            std::lock_guard<std::mutex> lock(mutex_);
            auto &known = uploadRatesByAccount_[account];
            if (completeSnapshot) known.clear();
            for (const auto &entry : rates) {
                const std::string hash = normalizeHash(entry.first);
                if (hash.empty() || !std::isfinite(entry.second) || entry.second < 0) continue;
                known[hash] = entry.second;
            }
        }

        bool uploadRate(const std::string &account, const std::string &hash, double *rate) const {
            if (account.empty() || rate == nullptr) return false;
            const std::string normalized = normalizeHash(hash);
            if (normalized.empty()) return false;
            std::lock_guard<std::mutex> lock(mutex_);
            const auto accountIt = uploadRatesByAccount_.find(account);
            if (accountIt == uploadRatesByAccount_.end()) return false;
            const auto rateIt = accountIt->second.find(normalized);
            if (rateIt == accountIt->second.end()) return false;
            *rate = rateIt->second;
            return true;
        }

        bool isActive(const std::string &account, const std::string &hash) const {
            if (account.empty()) return false;
            const std::string normalized = normalizeHash(hash);
            if (normalized.empty()) return false;
            std::lock_guard<std::mutex> lock(mutex_);
            const auto found = activeByAccount_.find(account);
            return found != activeByAccount_.end() && found->second.count(normalized) != 0;
        }

        unsigned int generation(const std::string &account) const {
            if (account.empty()) return 0;
            std::lock_guard<std::mutex> lock(mutex_);
            const auto found = generations_.find(account);
            return found == generations_.end() ? 0u : found->second;
        }

    private:
        static std::string normalizeHash(const std::string &hash) {
            std::string normalized = hash;
            std::transform(normalized.begin(), normalized.end(), normalized.begin(),
                           [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
            return normalized;
        }

        mutable std::mutex mutex_;
        std::map<std::string, std::set<std::string>> activeByAccount_;
        std::map<std::string, std::map<std::string, double>> downloadRatesByAccount_;
        std::map<std::string, std::map<std::string, double>> uploadRatesByAccount_;
        std::map<std::string, unsigned int> generations_;
    };

}

#endif // PPLAY_P2PLAY_ACTIVITY_H
