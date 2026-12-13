#include <cassert>

#include <json.hpp>

#include "torrserve_playback_stats.h"

int main() {
    using nlohmann::json;

    pplay::PlaybackStats stats;
    const json matrix = {
        {"connected_seeders", 17},
        {"download_speed", 2.5 * 1024 * 1024}
    };
    assert(pplay::parseTorrServePlaybackStats(matrix, &stats));
    assert(stats.connectedSeeders == 17);
    assert(stats.downloadBytesPerSecond == 2.5 * 1024 * 1024);

    const json compatible = {
        {"Status", {{"ConnectedSeeders", 4}, {"DownloadSpeed", 8192}}}
    };
    assert(pplay::parseTorrServePlaybackStats(compatible, &stats));
    assert(stats.connectedSeeders == 4);
    assert(stats.downloadBytesPerSecond == 8192);

    const json partial = {{"download_speed", 0.0}};
    assert(pplay::parseTorrServePlaybackStats(partial, &stats));
    assert(stats.connectedSeeders == -1);
    assert(stats.downloadBytesPerSecond == 0.0);

    const json empty = {{"hash", "0123456789abcdef"}};
    assert(!pplay::parseTorrServePlaybackStats(empty, &stats));
    assert(!pplay::parseTorrServePlaybackStats(json::array(), &stats));
}
