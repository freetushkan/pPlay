#include "playback_watchdog.h"

#include <cassert>
#include <cmath>
#include <iostream>

using pplay::PlaybackWatchdog;

static PlaybackWatchdog::Result sample(PlaybackWatchdog &watchdog, double time, long frame,
                                       bool video, bool paused, bool cachePaused, double cache,
                                       double now, double timeout = 5.0) {
    return watchdog.update({time, frame, video, paused, cachePaused, cache}, now, timeout);
}

int main() {
    // First valid sample is a baseline, not a stall recovery or a retry reset.
    PlaybackWatchdog watchdog;
    watchdog.reset(0.0);
    auto result = sample(watchdog, 10.0, 100, true, false, false, 1.0, 0.0);
    assert(result.valid && !result.timeMoved && !result.recovered && !result.stalled);
    result = sample(watchdog, 10.1, 101, true, false, false, 1.0, 0.1);
    assert(result.timeMoved && result.recovered && std::fabs(result.position - 10.1) < 0.001);

    // Time and frame progress separated by more than the correlation window
    // must not be combined into a false recovery.
    watchdog.reset(0.0);
    sample(watchdog, 20.0, 200, true, false, false, 2.0, 0.0);
    result = sample(watchdog, 20.2, 200, true, false, false, 2.0, 0.1);
    assert(result.timeMoved && !result.recovered);
    result = sample(watchdog, 20.2, 201, true, false, false, 2.0, 2.2);
    assert(!result.recovered && !result.stalled);
    result = sample(watchdog, 20.4, 202, true, false, false, 2.0, 2.3);
    assert(result.recovered);

    // When the decoder does not expose estimated-frame-number, moving playback
    // time is the available recovery signal.
    watchdog.reset(0.0);
    sample(watchdog, 30.0, -1, true, false, false, 0.0, 0.0);
    result = sample(watchdog, 30.2, -1, true, false, false, 0.0, 0.2);
    assert(result.timeMoved && result.recovered);

    // Audio-only playback has no video frames; time progress remains sufficient.
    watchdog.reset(0.0);
    sample(watchdog, 40.0, -1, false, false, false, 0.0, 0.0);
    result = sample(watchdog, 40.2, -1, false, false, false, 0.0, 0.2);
    assert(result.timeMoved && result.recovered);

    // A user pause is never treated as a stalled stream, even beyond the timeout.
    watchdog.reset(0.0);
    sample(watchdog, 50.0, 500, true, false, false, 1.0, 0.0);
    result = sample(watchdog, 50.0, 500, true, true, false, 1.0, 20.0);
    assert(result.paused && !result.stalled);
    result = sample(watchdog, 50.0, 500, true, true, false, 1.0, 120.0);
    assert(result.paused && !result.stalled);

    // Buffer growth postpones a stall, but a full/unchanged buffer eventually
    // stops postponing it; cache activity is not a permanent keep-alive.
    watchdog.reset(0.0);
    sample(watchdog, 60.0, 600, true, false, false, 0.0, 0.0);
    result = sample(watchdog, 60.0, 600, true, false, true, 0.2, 1.0, 3.0);
    assert(result.buffering && !result.stalled);
    result = sample(watchdog, 60.0, 600, true, false, true, 0.2, 3.9, 3.0);
    assert(!result.buffering && !result.stalled);
    result = sample(watchdog, 60.0, 600, true, false, true, 0.2, 4.1, 3.0);
    assert(result.stalled);

    // Long uninterrupted playback must not spend retry budget or report a false stall.
    watchdog.reset(0.0);
    sample(watchdog, 0.0, 0, true, false, false, 0.0, 0.0, 20.0);
    for (int i = 1; i <= 18000; ++i) {
        const double now = i / 10.0;
        result = sample(watchdog, now, i, true, false, false, 0.0, now, 20.0);
        assert(result.valid && result.timeMoved && result.recovered && !result.stalled);
    }

    // A short network/cache pause is tolerated; actual frame/time progress after it
    // resumes is recognized within the same watchdog window.
    watchdog.reset(0.0);
    sample(watchdog, 80.0, 800, true, false, false, 0.5, 0.0, 20.0);
    result = sample(watchdog, 80.0, 800, true, true, true, 0.5, 10.0, 20.0);
    assert(!result.stalled && !result.recovered);
    result = sample(watchdog, 80.2, 801, true, false, false, 0.5, 10.2, 20.0);
    assert(result.timeMoved && result.recovered && !result.stalled);

    // A real no-progress/no-buffer-growth condition expires the retry window.
    watchdog.reset(0.0);
    sample(watchdog, 70.0, 700, true, false, false, 0.5, 0.0);
    result = sample(watchdog, 70.0, 700, true, false, false, 0.5, 4.9);
    assert(!result.stalled);
    result = sample(watchdog, 70.0, 700, true, false, false, 0.5, 5.0);
    assert(result.stalled);

    std::cout << "PASS playback watchdog: baseline, paired progress, stale-sample rejection, "
                 "unknown frames, audio-only, user pause, transient network pause, long playback, "
                 "cache growth and true stall\n";
}
