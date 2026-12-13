#ifndef PPLAY_PLAYBACK_STATS_H
#define PPLAY_PLAYBACK_STATS_H

#include <cstdint>
#include <string>
#ifdef __P2PLAY__
#include <vector>
#endif

namespace pplay {

constexpr bool shouldPollPlaybackStats(bool osdStatsVisible, bool infoStatsVisible) noexcept {
    return osdStatsVisible || infoStatsVisible;
}


#ifdef __P2PLAY__
struct PlaybackCacheReader {
    std::string id;
    int64_t start = -1;
    int64_t end = -1;
};
#endif

// Unknown values remain negative so the player can display a dash until a sample arrives.
struct PlaybackStats {
    int connectedSeeders = -1;
    double downloadBytesPerSecond = -1.0;
    int64_t cacheFilledBytes = -1;
    int64_t cacheCapacityBytes = -1;

#ifdef __P2PLAY__
    // P2Play's detailed /cache diagnostics. They are optional for older external servers.
    bool cacheDetailsAvailable = false;
    bool cacheActive = false;
    std::string cacheStorage;
    int64_t cachePieceLength = -1;
    int64_t cachePieceCount = -1;
    bool globalCacheStatsAvailable = false;
    int64_t globalCacheBytes = -1;
    int64_t globalCacheCapacityBytes = -1;
    int64_t globalCachePieces = -1;
    int64_t globalCacheEvicted = -1;
    std::vector<PlaybackCacheReader> cacheReaders;
#endif
};

} // namespace pplay

#endif // PPLAY_PLAYBACK_STATS_H
