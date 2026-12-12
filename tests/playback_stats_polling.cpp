#include <cassert>

#include "playback_stats.h"

int main() {
    using pplay::shouldPollPlaybackStats;

    assert(!shouldPollPlaybackStats(false, false));
    assert(shouldPollPlaybackStats(true, false));
    assert(shouldPollPlaybackStats(false, true));
    assert(shouldPollPlaybackStats(true, true));
}
