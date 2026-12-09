#include "p2play_activity.h"

#include <cassert>
#include <iostream>
#include <limits>
#include <thread>
#include <vector>

using pplay::P2PlayActivity::isActiveState;
using pplay::P2PlayActivity::isLibraryTorrentDirectory;

int main() {
    assert(!isActiveState(-1));
    assert(!isActiveState(0));
    assert(isActiveState(1)); // getting metadata
    assert(isActiveState(2)); // preloading
    assert(isActiveState(3)); // working
    assert(!isActiveState(4)); // closed
    assert(!isActiveState(5)); // stored, not active

    const std::string v1(40, 'a');
    const std::string v2(64, 'B');
    assert(isLibraryTorrentDirectory({".p2play", "library", v1, "Example torrent"}));
    assert(isLibraryTorrentDirectory({".p2play", "library", v2, "V2 torrent"}));
    assert(pplay::P2PlayActivity::isLibraryRoot({}));
    assert(pplay::P2PlayActivity::isLibraryListing({}));
    assert(pplay::P2PlayActivity::isLibraryRoot({".p2play", "library"}));
    assert(pplay::P2PlayActivity::isLibraryListing({".p2play", "library"}));
    assert(pplay::P2PlayActivity::isHistoryRoot({".p2play", "history"}));
    assert(!pplay::P2PlayActivity::isHistoryRoot({".p2play", "progress"}));
    assert(!pplay::P2PlayActivity::isHistoryRoot({".p2play", "search"}));
    assert(pplay::P2PlayActivity::isLibraryListing({".p2play", "library", "q-drama", "all", "date", "desc"}));
    assert(pplay::P2PlayActivity::isLibraryListing({".p2play", "library", "q-", "category-none", "size", "asc"}));
    assert(!pplay::P2PlayActivity::isLibraryListing({".p2play", "library", v1, "Title"}));
    assert(!pplay::P2PlayActivity::isLibraryListing({".p2play", "library", "q-drama", "all", "unknown", "desc"}));
    assert(!pplay::P2PlayActivity::isLibraryRoot({".p2play", "library", v1, "Torrent"}));
    assert(!pplay::P2PlayActivity::isLibraryRoot({".p2play", "direct"}));
    assert(!isLibraryTorrentDirectory({".p2play", "library"}));
    assert(!isLibraryTorrentDirectory({".p2play", "library", v1}));
    assert(!isLibraryTorrentDirectory({".p2play", "library", v1, "Title", "Nested"}));
    assert(!isLibraryTorrentDirectory({".p2play", "direct", v1, "Title"}));
    assert(!isLibraryTorrentDirectory({".p2play", "library", "not-an-infohash", "Title"}));
    using pplay::P2PlayActivity::isLibraryContentsDirectory;
    assert(!isLibraryContentsDirectory({".p2play", "library"}));
    assert(!isLibraryContentsDirectory({".p2play", "history"}));
    assert(!isLibraryContentsDirectory({".p2play", "library", "q-drama", "all", "date", "desc"}));
    assert(isLibraryContentsDirectory({".p2play", "library", v1, "Example torrent"}));
    assert(isLibraryContentsDirectory({".p2play", "library", v1, "Example torrent", "Season"}));
    assert(!isLibraryContentsDirectory({".p2play", "library", "not-an-infohash", "Title"}));


    // Exercise the same activity cache used by the native UI: partial responses
    // may not erase unseen torrents, complete snapshots do, and accounts are isolated.
    {
        pplay::P2PlayActivity::LibraryActivityCache cache;
        const std::string firstHash(40, 'a');
        const std::string secondHash(40, 'b');
        const std::string thirdHash(64, 'C');
        const std::string alice = "https://server.example/\\nalice";
        const std::string bob = "https://server.example/\\nbob";
        const std::string otherServer = "https://other.example/\\nalice";

        cache.observe(alice, {{firstHash, true}, {secondHash, true}}, true);
        assert(cache.isActive(alice, firstHash));
        assert(cache.isActive(alice, secondHash));
        assert(cache.generation(alice) == 1);

        // A filtered or paged result updates only the torrent it contains.
        cache.observe(alice, {{firstHash, false}}, false);
        assert(!cache.isActive(alice, firstHash));
        assert(cache.isActive(alice, secondHash));
        assert(cache.generation(alice) == 2);

        // A no-op partial refresh does not trigger unnecessary row refreshes.
        cache.observe(alice, {{secondHash, true}}, false);
        assert(cache.generation(alice) == 2);

        // A complete snapshot is authoritative and removes unseen active hashes.
        cache.observe(alice, {{thirdHash, true}}, true);
        assert(!cache.isActive(alice, secondHash));
        assert(cache.isActive(alice, thirdHash));
        assert(cache.generation(alice) == 3);

        // An identical complete snapshot leaves the generation unchanged.
        cache.observe(alice, {{thirdHash, true}}, true);
        assert(cache.generation(alice) == 3);

        // The same torrent ID on a different user or server cannot leak activity.
        cache.observe(bob, {{thirdHash, false}}, true);
        cache.observe(otherServer, {{thirdHash, false}}, true);
        assert(cache.isActive(alice, thirdHash));
        assert(!cache.isActive(bob, thirdHash));
        assert(!cache.isActive(otherServer, thirdHash));
        assert(cache.generation(bob) == 0);
        assert(cache.generation(otherServer) == 0);

        // Hash lookups are case-insensitive, matching the API cache normalization.
        const std::string upperHash(64, 'C');
        assert(cache.isActive(alice, upperHash));
    }

    // Download-rate observations follow the same account/hash boundaries as activity.
    {
        pplay::P2PlayActivity::LibraryActivityCache cache;
        const std::string firstHash(40, 'a');
        const std::string secondHash(40, 'b');
        const std::string alice = "https://server.example/\\nalice";
        const std::string bob = "https://server.example/\\nbob";
        cache.observeRates(alice, {{firstHash, 1024.0}, {secondHash, 1536.0}}, true);
        double rate = -1.0;
        assert(cache.downloadRate(alice, firstHash, &rate) && rate == 1024.0);
        assert(cache.downloadRate(alice, secondHash, &rate) && rate == 1536.0);
        cache.observeRates(alice, {{firstHash, 4096.0}}, false);
        assert(cache.downloadRate(alice, firstHash, &rate) && rate == 4096.0);
        assert(cache.downloadRate(alice, secondHash, &rate) && rate == 1536.0);
        cache.observeRates(bob, {{firstHash, 7.0}}, true);
        assert(cache.downloadRate(alice, firstHash, &rate) && rate == 4096.0);
        assert(cache.downloadRate(bob, firstHash, &rate) && rate == 7.0);
        cache.observeRates(alice, {{secondHash, 0.0}}, true);
        assert(!cache.downloadRate(alice, firstHash, &rate));
        assert(cache.downloadRate(alice, secondHash, &rate) && rate == 0.0);
        cache.observeRates(alice, {{firstHash, std::numeric_limits<double>::quiet_NaN()}}, false);
        assert(!cache.downloadRate(alice, firstHash, &rate));
    }

    // Concurrent partial observations for one account must not lose updates to other hashes.
    {
        pplay::P2PlayActivity::LibraryActivityCache cache;
        const std::string account = "https://server.example/\\nconcurrent";
        std::vector<std::string> hashes;
        std::vector<std::thread> writers;
        for (int i = 0; i < 4; ++i) hashes.emplace_back(40, static_cast<char>('a' + i));
        for (const auto &hash : hashes) {
            writers.emplace_back([&cache, &account, hash]() {
                for (int i = 0; i < 1000; ++i) {
                    const bool active = (i % 2) == 0;
                    cache.observe(account, {{hash, active}}, false);
                    assert(cache.isActive(account, hash) == active);
                    (void) cache.generation(account);
                }
                cache.observe(account, {{hash, true}}, false);
            });
        }
        for (auto &writer : writers) writer.join();
        for (const auto &hash : hashes) assert(cache.isActive(account, hash));
        assert(cache.generation(account) > 0);
    }

    std::cout << "PASS P2Play activity: active states, path identity, and concurrent cache updates\n";
}
