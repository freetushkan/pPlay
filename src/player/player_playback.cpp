//
// Player: end of playback (playback mode), reloads on errors / stalls, progress saving,
// mpv log.
//

#include <algorithm>
#include <cmath>
#include <random>
#include <cstdio>
#include <exception>
#include <utility>

#include "main.h"
#include "player.h"
#include "player_osd.h"
#include "video_texture.h"
#include "encodings.h"
#include "history.h"
#include "i18n.h"
#include "filer.h"
#include "io.h"
#include "torrserve.h"
#ifdef __P2PLAY__
#include "p2play.h"
#endif

using namespace c2d;

void Player::updatePlaybackStats() {
    // Join and publish a completed sample on the main thread; never wait for the HTTP
    // request from playback or OSD rendering.
    if (statsWorker != nullptr && statsDone.load()) {
        statsWorker->join();
        delete statsWorker;
        statsWorker = nullptr;
        std::string resultPath;
        pplay::PlaybackStats result;
        bool ok = false;
        {
            std::lock_guard<std::mutex> lock(statsResultMutex);
            resultPath = std::move(statsResultPath);
            result = statsResult;
            ok = statsResultOk;
            statsResultOk = false;
        }
        if (ok && resultPath == file.path && statsCacheKey == file.path) {
            // TorrServer/P2Play may omit one status field for a poll. Update only
            // fields present in this sample so a transient omission doesn't blank OSD.
            if (result.connectedSeeders >= 0) {
                statsCache.connectedSeeders = result.connectedSeeders;
            }
            if (std::isfinite(result.downloadBytesPerSecond) && result.downloadBytesPerSecond >= 0.0) {
                statsCache.downloadBytesPerSecond = result.downloadBytesPerSecond;
            }
            if (result.cacheFilledBytes >= 0) {
                statsCache.cacheFilledBytes = result.cacheFilledBytes;
            }
            if (result.cacheCapacityBytes > 0) {
                statsCache.cacheCapacityBytes = result.cacheCapacityBytes;
            }
#ifdef __P2PLAY__
            if (result.cacheDetailsAvailable) {
                // P2Play can report a real zero capacity when the cache is disabled.
                statsCache.cacheCapacityBytes = result.cacheCapacityBytes;
                statsCache.cacheDetailsAvailable = true;
                statsCache.cacheActive = result.cacheActive;
                statsCache.cacheStorage = result.cacheStorage;
                statsCache.cachePieceLength = result.cachePieceLength;
                statsCache.cachePieceCount = result.cachePieceCount;
                statsCache.globalCacheStatsAvailable = result.globalCacheStatsAvailable;
                statsCache.globalCacheBytes = result.globalCacheBytes;
                statsCache.globalCacheCapacityBytes = result.globalCacheCapacityBytes;
                statsCache.globalCachePieces = result.globalCachePieces;
                statsCache.globalCacheEvicted = result.globalCacheEvicted;
                statsCache.cacheReaders = result.cacheReaders;
            }
#endif
            if (osd != nullptr) osd->refreshNetworkStats();
        }
    }

    const std::string path = file.path;
    if (statsCacheKey != path) {
        statsCacheKey = path;
        statsCache = pplay::PlaybackStats{};
        statsLastRequestPath.clear();
        statsRequestClockStarted = false;
    }

    auto *io = pplay::Io::get();
    const auto type = io != nullptr ? io->getDeviceType(path) : pplay::Io::DeviceType::Local;
    const bool supported = !isSavedCopy() && !path.empty() &&
        (type == pplay::Io::DeviceType::TorrServe
#ifdef __P2PLAY__
         || type == pplay::Io::DeviceType::P2Play
#endif
        );
    if (!supported || mpv->isStopped()) {
        if (statsWorker == nullptr) {
            statsCache = pplay::PlaybackStats{};
            statsCacheKey.clear();
        }
        return;
    }

    // Network chips exist only in the expanded OSD. The info overlay needs live
    // network data only for P2Play, where it displays the torrent-cache summary.
    const bool osdStatsVisible = osd != nullptr && osd->isExpanded();
#ifdef __P2PLAY__
    const bool infoStatsVisible = isInfoVisible() && isP2PlayPlayback();
#else
    const bool infoStatsVisible = false;
#endif
    if (!pplay::shouldPollPlaybackStats(osdStatsVisible, infoStatsVisible)) return;
    if (statsWorker != nullptr) return;
    if (statsLastRequestPath == path && statsRequestClockStarted &&
        statsRequestClock.getElapsedTime().asSeconds() < 2.0f) {
        return;
    }

    statsRequestPath = path;
    statsLastRequestPath = path;
    statsRequestClock.restart();
    statsRequestClockStarted = true;
    statsDone.store(false);
#if defined(__cpp_exceptions)
    try {
#endif
        // Never run network I/O inline on the render thread if Switch cannot
        // allocate another pthread. Missing one OSD sample is safer than blocking
        // playback for the HTTP timeout.
        statsWorker = new pplay::Worker(playbackStatsThread, this, false);
        if (!statsWorker->isJoinable()) {
            delete statsWorker;
            statsWorker = nullptr;
            statsDone.store(true);
            pplay::Utility::log(pplay::Utility::LogLevel::Warning,
                                "Player: skipping OSD stats sample; worker thread unavailable");
        }
#if defined(__cpp_exceptions)
    } catch (const std::exception &exception) {
        statsDone.store(true);
        pplay::Utility::log(pplay::Utility::LogLevel::Error,
                            "Player: could not start OSD stats request: " + std::string(exception.what()));
    }
#endif
}

void Player::updateBufferingStatus() {
    const bool buffering = mpv != nullptr && !mpv->isStopped() && !userPaused && mpv->isPausedForCache();
    if (buffering == bufferingStatusActive) return;
    bufferingStatusActive = buffering;
    if (main == nullptr || main->getStatus() == nullptr) return;
    if (buffering) {
        main->getStatus()->show("Wait", "Buffering", true);
    } else {
        main->getStatus()->hideIfMessage("Buffering");
    }
}

int Player::playbackStatsThread(void *data) {
    auto *self = static_cast<Player *>(data);
    const std::string path = self->statsRequestPath;
    pplay::PlaybackStats result;
    std::string error;
    auto *io = pplay::Io::get();
    const int timeout = io != nullptr
        ? std::max(1, std::min(4, io->networkTimeout(path))) : 4;
    bool ok = false;
    if (io != nullptr) {
        const auto type = io->getDeviceType(path);
        if (type == pplay::Io::DeviceType::TorrServe) {
            ok = pplay::TorrServe::getPlaybackStats(path, timeout, &result, &error);
#ifdef __P2PLAY__
        } else if (type == pplay::Io::DeviceType::P2Play) {
            ok = pplay::P2Play::getPlaybackStats(path, timeout, &result, &error);
#endif
        }
    }
    {
        std::lock_guard<std::mutex> lock(self->statsResultMutex);
        self->statsResultPath = path;
        self->statsResult = result;
        self->statsResultOk = ok;
    }
    if (!ok && !error.empty()) {
        pplay::Utility::log(pplay::Utility::LogLevel::Debug,
                            "Player: OSD network stats unavailable: " + error);
    }
    self->statsDone.store(true);
    return 0;
}

void Player::onMpvEvent(mpv_event *event) {
    switch (event->event_id) {
        case MPV_EVENT_VIDEO_RECONFIG: {
            // the video, its display size, what mpv renders to
            Mpv *m = mpv;
            pplay::Utility::log(pplay::Utility::LogLevel::Info,
                                "Resolution: video " + std::to_string(m->getInt("video-params/w", 0)) + "x"
                                        + std::to_string(m->getInt("video-params/h", 0)) + ", display "
                                        + std::to_string(m->getInt("video-params/dw", 0)) + "x"
                                        + std::to_string(m->getInt("video-params/dh", 0)) + ", osd "
                                        + std::to_string(m->getInt("osd-dimensions/w", 0)) + "x"
                                        + std::to_string(m->getInt("osd-dimensions/h", 0)) + ", hwdec "
                                        + m->getString("hwdec-current"));
            break;
        }
        case MPV_EVENT_HOOK: {
            auto *hook = (mpv_event_hook *) event->data;
            if (std::string(hook->name) == "on_load") {
                char *url = mpv_get_property_string(mpv->getHandle(), "path");
                std::string path = url != nullptr ? url : "";
                mpv_free(url);
                if (!copyPath.empty() && copyUrl == path) {
                    mpv_set_property_string(mpv->getHandle(), "stream-open-filename", copyPath.c_str());
                    pplay::Utility::log(pplay::Utility::LogLevel::Info, "Player: saved copy " + copyPath);
                } else if (!path.empty()) {
                    // the network user and password in place of the url ones (the url: the watch
                    // later key, kept)
                    std::string open = pplay::Io::get()->withCredentials(path);
                    if (open != path) {
                        mpv_set_property_string(mpv->getHandle(), "stream-open-filename", open.c_str());
                    }
                }
            }
            mpv_hook_continue(mpv->getHandle(), hook->id);
            break;
        }
        case MPV_EVENT_START_FILE:
            pplay::Utility::log(pplay::Utility::LogLevel::Debug, "Player::onUpdate::event MPV_EVENT_START_FILE");
            texture->clearFrame();
            texture->setWaiting(true);
            // Do not install a filter until watch_later options have been restored.
            audioFilterFileLoaded = false;
            audioFilterPending = false;
            // the previous file filter may not fit (channels): set again on audio start
            if (!appliedAudioFilter.empty()) {
                const char *remove[] = {"af", "remove", "@pplaynorm", nullptr};
                mpv_command(mpv->getHandle(), remove);
            }
            appliedAudioFilter = AudioFilterUnknown;
            showLoading();
            startPlaybackPosition = -1;
            frameDrawn = false;
            playbackStarted = false;
            playingKey = keyOf(file.path);
            main->getFiler()->refresh();
            break;
        case MPV_EVENT_FILE_LOADED:
            pplay::Utility::log(pplay::Utility::LogLevel::Debug, "Player::onUpdate::event MPV_EVENT_FILE_LOADED");
            onLoadEvent();
            // Reconcile after per-file/watch_later options: old saved configs may
            // still restore @pplaynorm even though new saves exclude the filter.
            audioFilterFileLoaded = true;
            applyAudioFilter();
            pplay::History::touch(playingKey);
            // "Loading file..." kept until the playback starts (resume position may be long)
            break;
        case MPV_EVENT_END_FILE: {
            auto *end = (mpv_event_end_file *) event->data;
            bool failed = end->reason == MPV_END_FILE_REASON_ERROR;
            pplay::Utility::log(failed ? pplay::Utility::LogLevel::Error : pplay::Utility::LogLevel::Debug,
                                std::string("Player::onUpdate::event MPV_EVENT_END_FILE")
                                        + (failed ? std::string(": ") + mpv_error_string(end->error) : ""));
            playingKey.clear();
            audioFilterFileLoaded = false;
            audioFilterPending = false;
            clearAudioScreen();
            onStopEvent(end->reason);
            main->getFiler()->refresh();
            break;
        }
        case MPV_EVENT_IDLE:
            if (main->isExiting()) main->setRunningStop();
            break;
        case MPV_EVENT_AUDIO_RECONFIG:
            if (audioFilterFileLoaded) {
                applyAudioFilter();
            }
            break;
        case MPV_EVENT_PLAYBACK_RESTART:
            // the new file first frame is shown (mpv waits for it): visible again
            texture->setWaiting(false);
            if (!playbackStarted) {
                playbackStarted = true;
                main->getStatus()->hide();
            }
            break;
        case MPV_EVENT_COMMAND_REPLY:
            if (event->reply_userdata == ExternalReply + (uint64_t) externalGeneration) {
                if (event->error < 0) {
                    pplay::Utility::log(pplay::Utility::LogLevel::Error,
                                        std::string("Player: external track not loaded: ")
                                                + mpv_error_string(event->error));
                }
                if (--externalPending <= 0) {
                    externalPending = 0;
                    onExternalTracksAdded();
                }
            }
            break;
        case MPV_EVENT_LOG_MESSAGE:
            onMpvLog((mpv_event_log_message *) event->data);
            break;
        default:
            break;
    }
}

void Player::showLoading() {
    main->getStatus()->show("Wait", pplay::tr("Loading file") + " \"" + encoding::fix(file.name) + "\"", true);
}

void Player::onStopEvent(int reason) {
    bool reloading = skipStopEvent && reason == MPV_END_FILE_REASON_STOP;
    skipStopEvent = false;
    if (!reloading) {
        main->getStatus()->hide();
    }
    // the player menu: its position kept (another file)
    osd->reset();

    menusDeletePending = true;
    menusDeleteAllPending = menusDeleteAllPending || main->isExiting();

    if (main->isExiting()) {
        if (volumeDirty) {
            saveVolume();
        }
        main->setRunningStop();
        return;
    }

    if (reloading) {
        return;
    }

    long duration = mpv->getDuration();
    long position = mpv->getPosition();
    if (duration <= 0) {
        duration = lastKnownDuration;
    }
    if (position <= 0) {
        position = lastKnownPosition;
    }
    bool playbackCompleted = duration > 0 && ((double) position / duration) >= 0.98;
    pplay::Utility::log(pplay::Utility::LogLevel::Info,
                        "Player::onStopEvent reason=" + std::to_string(reason) + " duration=" + std::to_string(duration)
                                + " position=" + std::to_string(position)
                                + " delta=" + std::to_string(duration - position)
                                + " playbackCompleted=" + std::to_string(playbackCompleted ? 1 : 0) + " isPlaylist="
                                + std::to_string(isPlaylistFile() ? 1 : 0) + " retries=" + std::to_string(retryCount));

    if (stalledStop) {
        stalledStop = false;
        main->getStatus()->show("Error", "Playback stalled");
    }

    if (reason == MPV_END_FILE_REASON_ERROR) {
        if (scheduleReload("error", true)) {
            return;
        }
        main->getStatus()->show("Error", "Could not load file");
        pplay::Utility::log(pplay::Utility::LogLevel::Info, "Player::onStopEvent could not load file");
    } else if (reason == MPV_END_FILE_REASON_EOF && playbackCompleted && !isPlaylistFile()) {
        endSleep = main->getConfig()->getOption(OPT_SLEEP_TIMER)->getInteger() < 0;
        const int playbackMode = endSleep ? 0 : main->getConfig()->getOption(OPT_PLAYBACK_MODE)->getInteger();
        if (playbackMode == 2) {
            pplay::Utility::log(pplay::Utility::LogLevel::Info, "Player::onStopEvent loopFile current=" + file.path);
            load(file, true, "pause=yes,start=0");
            return;
        }
        if (playbackMode == 4) {
            const MediaFile *next = shuffleSibling(1);
            if (next != nullptr) {
                texture->clearFrame();
                pplay::Utility::log(pplay::Utility::LogLevel::Info,
                                    "Player::onStopEvent shuffleNext current=" + file.path + " next=" + next->path);
                MediaFile f = *next;
                load(f, true, "pause=yes,start=0");
                return;
            }
        }
        if ((playbackMode == 1 || playbackMode == 3) && !playbackQueue.empty()) {
            texture->clearFrame();
            int currentIndex = -1;
            for (size_t i = 0; i < playbackQueue.size(); i++) {
                if (playbackQueue[i].path == file.path) {
                    currentIndex = (int) i;
                    break;
                }
            }
            if (currentIndex >= 0) {
                for (size_t idx = (size_t) currentIndex + 1; idx < playbackQueue.size(); idx++) {
                    if (pplay::Utility::isMedia(playbackQueue[idx])) {
                        pplay::Utility::log(pplay::Utility::LogLevel::Info,
                                            "Player::onStopEvent sequentialNext current=" + file.path
                                                    + " next=" + playbackQueue[idx].path);
                        load(playbackQueue[idx], true, "pause=yes,start=0");
                        return;
                    }
                }
                if (playbackMode == 3) {
                    if (playbackQueue.size() == 1) {
                        load(file, true, "pause=yes,start=0");
                        return;
                    }
                    for (size_t idx = 0; idx < (size_t) currentIndex; idx++) {
                        if (pplay::Utility::isMedia(playbackQueue[idx])) {
                            pplay::Utility::log(pplay::Utility::LogLevel::Info,
                                                "Player::onStopEvent queueLoop current=" + file.path
                                                        + " next=" + playbackQueue[idx].path);
                            load(playbackQueue[idx], true, "pause=yes,start=0");
                            return;
                        }
                    }
                }
            }
        }
    } else if (reason == MPV_END_FILE_REASON_EOF && !isPlaylistFile()) {
        if (scheduleReload("early end of file", true)) {
            return;
        }
        main->getStatus()->show("Error", "Unexpected end of file");
        pplay::Utility::log(pplay::Utility::LogLevel::Info, "Player::onStopEvent Unexpected end of file");
    }

    if (mpv->isStopped()) {
        texture->clearFrame();
        setFullscreen(false, true);
#ifdef __SWITCH__
        if (main->getConfig()->getOption(OPT_CPU_BOOST)->getString() == "Enabled") {
            pplay::Utility::setCpuClock(pplay::Utility::CpuClock::Min);
        }
    #endif
    }
}

bool Player::scheduleReload(const std::string &reason, bool counted) {
    int retries = main->getConfig()->getOption(OPT_NETWORK_RETRIES)->getInteger();
    if (counted) {
        if (retries != 0 && retryCount >= retries) {
            return false;
        }
        retryCount++;
    }
    reloadPending = true;
    // a sleeping network source may take a while to wake up
    reloadDelayMs = counted ? std::min(5000 * retryCount, 30000) : 500;
    reloadPosition = lastTime;
    reloadPaused = userPaused;
    reloadClock.restart();

    pplay::Utility::log(pplay::Utility::LogLevel::Info,
                        "Player: reload (" + reason + ") at " + std::to_string((int) reloadPosition) + " s in "
                                + std::to_string(reloadDelayMs) + " ms, try " + std::to_string(retryCount) + "/"
                                + (retries ? std::to_string(retries) : "-"));
    std::string text = pplay::tr("Reconnecting");
    if (counted) {
        text += " (" + std::to_string(retryCount) + (retries ? "/" + std::to_string(retries) : "") + ")";
    }
    main->getStatus()->show("Wait", text, true);
    return true;
}

void Player::saveProgress(bool wait) {
    if (holdProgress) {
        return;
    }
    // external tracks ids depend on the order they are added: not in watch later
    // (a stale id leaves the file without audio / with other subtitles)
    std::vector<Mpv::TrackEntry> tracks = mpv->getTrackList();
    for (int t = 0; t < 2; t++) {
        const std::string type = t == 0 ? "audio" : "sub";
        bool external = false;
        for (auto &track: tracks) {
            external |= track.type == type && track.selected && track.external;
        }
        if (external != watchLaterSkip[t]) {
            watchLaterSkip[t] = external;
            const char *cmd[] = {"change-list", "watch-later-options", external ? "remove" : "append",
                                 t == 0 ? "aid" : "sid", nullptr};
            mpv_command(mpv->getHandle(), cmd);
        }
    }
    mpv->save(wait);
    if (syncsProgress() && lastKnownPosition > 0) writeServerProgress(wait);
}

int Player::progressWriteThread(void *self) {
    auto *player = static_cast<Player *>(self);
    auto *io = pplay::Io::get();
    std::string error;
    const auto &job = player->progressWrite;
    if (io != nullptr && !io->setPlaybackProgress(job.path, job.position, job.duration, &error)
        && !error.empty()) {
        pplay::Utility::log(pplay::Utility::LogLevel::Debug, "Server progress write: " + error);
    }
    player->progressWriteDone = true;
    return 0;
}

void Player::updateServerProgress() {
    if (progressWorker && progressWriteDone) {
        delete progressWorker;
        progressWorker = nullptr;
    }
    if (!progressWorker && !pendingProgressWrite.path.empty()) {
        progressWrite = pendingProgressWrite;
        pendingProgressWrite = {};
        progressWriteDone = false;
        progressWorker = new pplay::Worker(progressWriteThread, this);
    }
}

void Player::writeServerProgress(bool wait) {
    // Periodic saves and Pause must not wait for a remote server. Coalesce
    // updates of the same file; explicit exit saves retain write ordering.
    ProgressWrite next{file.path, (double) lastKnownPosition, (double) lastKnownDuration};
    if (wait || (!pendingProgressWrite.path.empty() && pendingProgressWrite.path != next.path)) {
        delete progressWorker;
        progressWorker = nullptr;
        auto *io = pplay::Io::get();
        std::string error;
        if (io && !pendingProgressWrite.path.empty()) {
            io->setPlaybackProgress(pendingProgressWrite.path, pendingProgressWrite.position,
                                    pendingProgressWrite.duration, &error);
        }
        pendingProgressWrite = {};
        if (wait) {
            if (io) io->setPlaybackProgress(next.path, next.position, next.duration, &error);
            return;
        }
    }
    pendingProgressWrite = next;
    updateServerProgress();
}

void Player::updateWatchdog() {
    const double time = mpv->getTime();
    const bool paused = mpv->isPaused();
    const bool cachePaused = mpv->isPausedForCache();
    const double cache = mpv->getCacheDuration();
    const long frame = mpv->getFrameNumber();
    const bool video = mpv->hasMovingVideo();
    // Cache pauses and decoder switches are automatic. Preserve explicit pause intent
    // while either internal state is active; otherwise track the actual pause property.
    if (!switchPaused && !cachePaused) {
        userPaused = paused;
    }

    auto state = [&]() {
        char buf[192];
        snprintf(buf, sizeof(buf), "time=%.2f frame=%ld video=%d pause=%d cache-pause=%d cache=%.1fs cache-speed=%ld",
                 time, frame, video ? 1 : 0, paused ? 1 : 0, cachePaused ? 1 : 0, cache, mpv->getCacheSpeed());
        return std::string(buf);
    };
    if (watchLogClock.getElapsedTime().asSeconds() >= 5) {
        watchLogClock.restart();
        pplay::Utility::log(pplay::Utility::LogLevel::Debug, "Player: watch " + state());
    }

    // Before the first sample, the watchdog only establishes a baseline. Subsequent
    // progress must pair time and frame movement within a short window; buffer growth
    // and a user pause are activity, but are not evidence of recovered playback.
    const int timeout = pplay::Io::get()->networkTimeout(file.path);
    const double stallSec = playbackStarted ? (double) std::max(timeout * 2, 20)
                                             : (double) std::max(timeout * 10, 300);
    const bool pauseRequested = userPaused || switchPaused;
    const auto sample = playbackWatchdog.update(
            {time, frame, video, pauseRequested, cachePaused, cache},
            watchClock.getElapsedTime().asSeconds(), stallSec);
    if (sample.timeMoved) {
        lastTime = sample.position;
    }
    if (sample.recovered) {
        if (retryCount > 0) {
            // A retry only consumes budget until playback actually resumes.
            pplay::Utility::log(pplay::Utility::LogLevel::Info,
                                "Player: playback recovered; retry counter reset");
            retryCount = 0;
        }
        return;
    }
    if (sample.paused || sample.buffering) {
        return;
    }
    if (sample.stalled) {
        const std::string reason = time < 0.0 ? "initial buffering stalled " : "stalled ";
        pplay::Utility::log(pplay::Utility::LogLevel::Info, "Player: " + reason + state());
        if (!scheduleReload(reason + std::to_string((int) stallSec) + " s", true)) {
            pplay::Utility::log(pplay::Utility::LogLevel::Info, "Player: stalled, no retry left");
            stalledStop = true;
            stop();
        }
    }
}

void Player::updateMpvLog() {
    auto level = (int) pplay::Utility::getLogLevel();
    if (level == mpvLogLevel) {
        return;
    }
    mpvLogLevel = level;
    // Error: errors, Info: warnings, Debug: verbose (network, streams), Trace: debug
    static const char *levels[] = {"no", "error", "warn", "v", "debug"};
    mpv_request_log_messages(mpv->getHandle(), levels[std::max(0, std::min(level, 4))]);
}

void Player::onMpvLog(const mpv_event_log_message *message) {
    std::string text = message->text ? message->text : "";
    while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) {
        text.pop_back();
    }
    auto level = message->log_level <= MPV_LOG_LEVEL_ERROR  ? pplay::Utility::LogLevel::Error
                 : message->log_level <= MPV_LOG_LEVEL_WARN ? pplay::Utility::LogLevel::Info
                 : message->log_level <= MPV_LOG_LEVEL_V    ? pplay::Utility::LogLevel::Debug
                                                            : pplay::Utility::LogLevel::Trace;
    pplay::Utility::log(level, std::string("mpv[") + (message->prefix ? message->prefix : "") + "] "
                                       + (message->level ? message->level : "") + ": " + text);
}

void Player::updateShuffle() {
    if (main->getConfig()->getOption(OPT_PLAYBACK_MODE)->getInteger() != 4 || isPlaylistFile()) {
        if (!shuffleOrder.empty()) {
            shuffleOrder.clear();
            menusPlaylistBuildPending = true;
        }
        return;
    }
    if (!shuffleOrder.empty() || playbackQueue.empty() || mpv->isStopped()) {
        return;
    }
    for (auto &f: playbackQueue) {
        if (pplay::Utility::isMedia(f) && f.path != file.path) {
            shuffleOrder.push_back(f.path);
        }
    }
    std::shuffle(shuffleOrder.begin(), shuffleOrder.end(), std::mt19937(std::random_device()()));
    shuffleOrder.insert(shuffleOrder.begin(), file.path);
    menusPlaylistBuildPending = true;
}

const MediaFile *Player::shuffleSibling(int direction) const {
    auto it = std::find(shuffleOrder.begin(), shuffleOrder.end(), file.path);
    if (it == shuffleOrder.end()) {
        return nullptr;
    }
    // looped
    long count = (long) shuffleOrder.size();
    long index = ((it - shuffleOrder.begin()) + direction + count) % count;
    for (auto &f: playbackQueue) {
        if (f.path == shuffleOrder[index]) {
            return &f;
        }
    }
    return nullptr;
}

std::string Player::nextTitle() const {
    int mode = main->getConfig()->getOption(OPT_PLAYBACK_MODE)->getInteger();
    if (!isPlaylistFile() && mode == 4) {
        const MediaFile *next = shuffleSibling(1);
        return next != nullptr && next->path != file.path ? next->name : "";
    }
    if (isPlaylistFile() || (mode != 1 && mode != 3)) {
        return "";
    }
    int current = -1;
    for (size_t i = 0; i < playbackQueue.size(); i++) {
        if (playbackQueue[i].path == file.path) {
            current = (int) i;
            break;
        }
    }
    if (current < 0) {
        return "";
    }
    size_t count = playbackQueue.size();
    // the directory loop goes on from the first one
    size_t last = mode == 3 ? count : count - (size_t) current - 1;
    for (size_t step = 1; step <= last && step < count + 1; step++) {
        const MediaFile &next = playbackQueue[((size_t) current + step) % count];
        if (pplay::Utility::isMedia(next) && ((size_t) current + step) % count != (size_t) current) {
            return next.name;
        }
    }
    return "";
}

bool Player::playSibling(int direction) {
    if (mpv->isStopped()) {
        return false;
    }
    // previous, some seconds in: the start of this one first
    if (direction < 0 && mpv->getTime() > 5) {
        const char *cmd[] = {"seek", "0", "absolute", nullptr};
        return mpv_command(mpv->getHandle(), cmd) >= 0;
    }
    if (isPlaylistFile()) {
        const char *cmd[] = {direction > 0 ? "playlist-next" : "playlist-prev", nullptr};
        return mpv_command(mpv->getHandle(), cmd) >= 0;
    }
    // shuffled: its order
    if (main->getConfig()->getOption(OPT_PLAYBACK_MODE)->getInteger() == 4 && !shuffleOrder.empty()) {
        const MediaFile *sibling = shuffleSibling(direction);
        if (sibling != nullptr) {
            pplay::Utility::log(pplay::Utility::LogLevel::Info,
                                "Player: " + std::string(direction > 0 ? "next" : "previous") + " " + sibling->path);
            MediaFile next = *sibling;
            return load(next);
        }
        main->getStatus()->show("Info", pplay::tr(direction > 0 ? "Next" : "Previous") + ": -");
        return false;
    }
    int current = -1;
    for (size_t i = 0; i < playbackQueue.size(); i++) {
        if (playbackQueue[i].path == file.path) {
            current = (int) i;
            break;
        }
    }
    if (current < 0) {
        return false;
    }
    for (int i = current + direction; i >= 0 && i < (int) playbackQueue.size(); i += direction) {
        if (pplay::Utility::isMedia(playbackQueue[i])) {
            pplay::Utility::log(pplay::Utility::LogLevel::Info,
                                "Player: " + std::string(direction > 0 ? "next" : "previous") + " "
                                        + playbackQueue[i].path);
            MediaFile next = playbackQueue[i];
            return load(next);
        }
    }
    main->getStatus()->show("Info", pplay::tr(direction > 0 ? "Next" : "Previous") + ": -");
    return false;
}
