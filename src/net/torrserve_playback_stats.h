#ifndef PPLAY_TORRSERVE_PLAYBACK_STATS_H
#define PPLAY_TORRSERVE_PLAYBACK_STATS_H

#include <cmath>
#include <utility>

#include <json.hpp>

#include "playback_stats.h"

namespace pplay {

// Parse the status object returned by MatriX /torrents {action:get, hash:...}.
// Accept the nested spelling too, as some compatible servers wrap the status.
inline bool parseTorrServePlaybackStats(const nlohmann::json &response, PlaybackStats *stats) {
    if (stats == nullptr || !response.is_object()) return false;

    const nlohmann::json *status = &response;
    for (const char *key : {"status", "Status"}) {
        auto found = response.find(key);
        if (found != response.end() && found->is_object()) {
            status = &*found;
            break;
        }
    }

    PlaybackStats parsed;
    auto seeders = status->find("connected_seeders");
    if (seeders == status->end()) seeders = status->find("ConnectedSeeders");
    if (seeders != status->end() && seeders->is_number_integer()) {
        const int value = seeders->get<int>();
        if (value >= 0) parsed.connectedSeeders = value;
    }

    auto speed = status->find("download_speed");
    if (speed == status->end()) speed = status->find("DownloadSpeed");
    if (speed != status->end() && speed->is_number()) {
        const double value = speed->get<double>();
        if (std::isfinite(value) && value >= 0.0) {
            parsed.downloadBytesPerSecond = value;
        }
    }

    if (parsed.connectedSeeders < 0 && parsed.downloadBytesPerSecond < 0.0) return false;
    *stats = std::move(parsed);
    return true;
}

} // namespace pplay

#endif // PPLAY_TORRSERVE_PLAYBACK_STATS_H
