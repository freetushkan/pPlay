#ifndef PPLAY_PLAYBACK_STATS_H
#define PPLAY_PLAYBACK_STATS_H

namespace pplay {

// Unknown values remain negative so the player can display a dash until a sample arrives.
struct PlaybackStats {
    int connectedSeeders = -1;
    double downloadBytesPerSecond = -1.0;
    int64_t cacheFilledBytes = -1;
    int64_t cacheCapacityBytes = -1;
};

} // namespace pplay

#endif // PPLAY_PLAYBACK_STATS_H
