#ifndef PPLAY_PLAYBACK_STATS_H
#define PPLAY_PLAYBACK_STATS_H

#include <cstdint>
#include <string>
#ifdef PPLAY_ENABLE_P2PLAY
#include <vector>
#endif

namespace pplay {

constexpr bool shouldPollPlaybackStats(bool osdVisible, bool infoVisible) noexcept {
    return osdVisible || infoVisible;
}


#ifdef PPLAY_ENABLE_P2PLAY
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

#ifdef PPLAY_ENABLE_P2PLAY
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
