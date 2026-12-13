#include <cassert>

#include "playback_stats.h"

int main() {
    using pplay::shouldPollPlaybackStats;

    // The caller passes only surfaces that actually display network statistics:
    // expanded OSD chips, or the P2Play cache summary in the info overlay.
    assert(!shouldPollPlaybackStats(false, false));
    assert(shouldPollPlaybackStats(true, false));
    assert(shouldPollPlaybackStats(false, true));
    assert(shouldPollPlaybackStats(true, true));
}
