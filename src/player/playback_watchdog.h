// Deterministic state machine behind Player's playback stall watchdog.
#ifndef PPLAY_PLAYBACK_WATCHDOG_H
#define PPLAY_PLAYBACK_WATCHDOG_H

#include <cmath>

namespace pplay {
    class PlaybackWatchdog {
    public:
        struct Sample {
            double time;
            long frame;
            bool video;
            bool paused; // User or decoder-switch pause; excludes MPV's automatic cache pause.
            bool cachePaused;
            double cache;
        };

        struct Result {
            bool valid = false;
            bool timeMoved = false;
            bool recovered = false;
            bool paused = false;
            bool buffering = false;
            bool stalled = false;
            double position = 0.0;
        };

        void reset(double now) {
            hasBaseline = false;
            initialCachePause = false;
            watchTime = -1.0;
            watchFrame = -1;
            watchTimeProgress = false;
            watchFrameProgress = false;
            watchTimeProgressAt = now;
            watchFrameProgressAt = now;
            watchCache = -1.0;
            stallSince = now;
        }

        Result update(const Sample &sample, double now, double stallSeconds) {
            Result result;
            if (sample.paused) {
                result.paused = true;
                stallSince = now;
                return result;
            }
            if (sample.time < 0.0) {
                // With cache-pause-initial, mpv can be buffering before it exposes a
                // playback timestamp. Track this state separately so a dead source
                // cannot leave the initial spinner up forever.
                if (!sample.cachePaused) {
                    initialCachePause = false;
                    return result;
                }
                result.valid = true;
                result.buffering = true;
                if (!initialCachePause) {
                    initialCachePause = true;
                    watchCache = sample.cache;
                    stallSince = now;
                    return result;
                }
                if (sample.cache > watchCache + 0.1) {
                    watchCache = sample.cache;
                    stallSince = now;
                    return result;
                }
                if (now - stallSince >= stallSeconds) {
                    result.buffering = false;
                    result.stalled = true;
                    stallSince = now;
                }
                return result;
            }
            initialCachePause = false;
            result.valid = true;

            // The first valid observation must establish both baselines. Do not treat
            // it as progress: loading a file or restoring a seek position is not recovery.
            if (!hasBaseline) {
                hasBaseline = true;
                watchTime = sample.time;
                watchFrame = sample.frame;
                watchCache = sample.cache;
                return result;
            }

            const bool timeMoved = watchTime >= 0.0 && std::fabs(sample.time - watchTime) > 0.05;
            const bool frameUnavailable = sample.frame < 0 && watchFrame < 0;
            const bool frameBecameAvailable = sample.frame >= 0 && watchFrame < 0 && watchTime >= 0.0;
            const bool frameMoved = !sample.video ||
                                    (sample.frame >= 0 && watchFrame >= 0 && sample.frame != watchFrame) ||
                                    frameBecameAvailable || (frameUnavailable && timeMoved);
            if (timeMoved) {
                watchTime = sample.time;
                result.timeMoved = true;
                result.position = sample.time;
                watchTimeProgress = true;
                watchTimeProgressAt = now;
            }
            if (frameMoved) {
                watchFrameProgress = true;
                watchFrameProgressAt = now;
            }
            watchFrame = sample.frame;

            constexpr double progressWindowSeconds = 2.0;
            if (watchTimeProgress && now - watchTimeProgressAt > progressWindowSeconds) {
                watchTimeProgress = false;
            }
            if (watchFrameProgress && now - watchFrameProgressAt > progressWindowSeconds) {
                watchFrameProgress = false;
            }
            if (watchTimeProgress && watchFrameProgress) {
                watchTimeProgress = false;
                watchFrameProgress = false;
                watchCache = sample.cache;
                stallSince = now;
                result.recovered = true;
                return result;
            }

            // A growing demuxer buffer is useful activity while a slow source is
            // filling. A static cache-speed value is deliberately not used here.
            if (sample.cache > watchCache + 0.1) {
                watchCache = sample.cache;
                stallSince = now;
                result.buffering = true;
                return result;
            }

            if (now - stallSince >= stallSeconds) {
                stallSince = now;
                result.stalled = true;
            }
            return result;
        }

    private:
        bool hasBaseline = false;
        bool initialCachePause = false;
        double watchTime = -1.0;
        long watchFrame = -1;
        bool watchTimeProgress = false;
        bool watchFrameProgress = false;
        double watchTimeProgressAt = 0.0;
        double watchFrameProgressAt = 0.0;
        double watchCache = -1.0;
        double stallSince = 0.0;
    };
}

#endif // PPLAY_PLAYBACK_WATCHDOG_H
