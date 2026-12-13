//
// Created by cpasjuste on 03/10/18.
//

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <sstream>
#include "main.h"
#include "player.h"
#include "miniature_panel_dock.h"
#include "folder_marks.h"
#include "player_osd.h"
#include "paths.h"
#include "input_map.h"
#include "video_texture.h"
#include "audio_view.h"
#include "external_tracks.h"
#include "utility.h"
#include "pplay_config.h"
#include "encodings.h"
#include "i18n.h"
#include "history.h"
#include "filer.h"
#include "io.h"
#include "menu_video_submenu.h"

#ifdef __SMB2__
#include "smb.h"
#endif

using namespace c2d;

Player::Player(Main *_main) : Rectangle(_main->getSize()) {

    main = _main;

    // Video, OSD and the rest of the interface share the same safe viewport.
    Vector2f pos = main->getSize();
    Player::setPosition(pos);
    Player::setOrigin(Origin::BottomRight);
    // Store offsets from the bottom-right corner, not absolute screen coordinates.
    miniaturePosition = {-16 * main->getScaling().x, -16 * main->getScaling().y};

    tweenScale = new TweenScale({0.25f, 0.25f}, {1.0f, 1.0f}, 0.5f);
    Player::add(tweenScale);
    tweenPosition = new TweenPosition({pos.x - 16, pos.y - 16}, {pos}, 0.5f);
    Player::add(tweenPosition);

    Player::setVisibility(Visibility::Hidden);

    mpv = new Mpv(main->getIo()->getDataPath() + "mpv", true);
    if (mpv->isAvailable()) {
        // mpv.conf languages, used when the settings ones are not set
        for (auto *lang: {&confAudioLang, &confSubLang}) {
            char *value = mpv_get_property_string(mpv->getHandle(), lang == &confAudioLang ? "alang" : "slang");
            *lang = value ? value : "";
            mpv_free(value);
        }
        // last volume, set on the next file
        int volume = main->getConfig()->getOption(OPT_VOLUME)->getInteger();
        if (volume >= 0) {
            mpv->setLastVolume(volume);
        }
    }

    texture = new VideoTexture(main, pos);
    pplay::Utility::log(pplay::Utility::LogLevel::Info, "Resolution: video buffer " + std::to_string((int) pos.x) + "x"
                                                                + std::to_string((int) pos.y));
    Player::add(texture);

    // the minimized frame: out of the scaled player (even sides), shown as it shrinks
    frame = new RectangleShape(Vector2f{0, 0});
    frame->setFillColor(Color::Transparent);
    frame->setOutlineThickness(std::max(1.0f, static_cast<float>(std::round(main->getScaling().x * 4 / 3))));
    frame->setVisibility(Visibility::Hidden);
    frame->setLayer(2);
    main->add(frame);

    audioView = new AudioView(main);
    Player::add(audioView);

    osd = new PlayerOSD(main);
    Player::add(osd);

    applyConfig();

    info_text = new Text("", main->getFontSize(Main::FontSize::Medium), main->getFont());
    info_text->setFillColor(COLOR_FONT);
    info_text->setOutlineColor(COLOR_GRAY_DARK);
    info_text->setOutlineThickness(3.0f);
    info_text->setLineSpacingModifier((int) (4 * main->getScaling().y));
    info_text->setPosition(20 * main->getScaling().x, 60 * main->getScaling().y);
    info_text->setVisibility(Visibility::Hidden);
    info_text->setLayer(3);
    add(info_text);

    // Miniature movement affordances: four inward-pointing arrows and a central
    // maximize square. They are children of Player, so they scale with the preview.
    const float uiScale = main->getScaling().y;
    const char *arrows[] = {"↑", "→", "↓", "←"};
    const char *corners[] = {"⌜", "⌝", "⌞", "⌟"};
    const unsigned int arrowSize = static_cast<unsigned int>(std::round(40 * uiScale));
    const unsigned int cornerSize = static_cast<unsigned int>(std::round(72 * uiScale));
    for (size_t i = 0; i < 4; ++i) {
        miniatureMoveArrows[i] = new Text(arrows[i], arrowSize, main->getFont());
        miniatureMoveArrows[i]->setOrigin(Origin::Center);
        miniatureMoveArrows[i]->setFillColor(COLOR_FONT);
        miniatureMoveArrows[i]->setOutlineColor(COLOR_GRAY_DARK);
        miniatureMoveArrows[i]->setOutlineThickness(std::max(1.0f, static_cast<float>(std::round(4 * uiScale))));
        miniatureMoveArrows[i]->setVisibility(Visibility::Hidden, false);
        miniatureMoveArrows[i]->setLayer(4);
        add(miniatureMoveArrows[i]);

        miniatureCorners[i] = new Text(corners[i], cornerSize, main->getFont());
        miniatureCorners[i]->setOrigin(Origin::Center);
        miniatureCorners[i]->setFillColor(COLOR_FONT);
        miniatureCorners[i]->setOutlineColor(COLOR_GRAY_DARK);
        miniatureCorners[i]->setOutlineThickness(std::max(1.0f, static_cast<float>(std::round(3 * uiScale))));
        miniatureCorners[i]->setVisibility(Visibility::Hidden, false);
        miniatureCorners[i]->setLayer(5);
        add(miniatureCorners[i]);
    }

    updateMiniatureControls();
}

Player::~Player() {
    // The request uses IO/config. Join before Main tears either down.
    delete progressWorker;
    progressWorker = nullptr;
    if (!pendingProgressWrite.path.empty()) {
        auto *io = pplay::Io::get();
        std::string error;
        if (io) io->setPlaybackProgress(pendingProgressWrite.path, pendingProgressWrite.position,
                                       pendingProgressWrite.duration, &error);
    }
    if (externalThread != nullptr) {
        externalThread->join();
        delete (externalThread);
    }
    if (statsWorker != nullptr) {
        statsWorker->join();
        delete statsWorker;
        statsWorker = nullptr;
    }
    delete (mpv);
}

bool Player::hasNetworkPlaybackStats() const {
    if (isSavedCopy() || file.path.empty()) return false;
    auto *io = pplay::Io::get();
    if (io == nullptr) return false;
    const auto type = io->getDeviceType(file.path);
#ifdef PPLAY_ENABLE_P2PLAY
    return type == pplay::Io::DeviceType::TorrServe || type == pplay::Io::DeviceType::P2Play;
#else
    return type == pplay::Io::DeviceType::TorrServe;
#endif
}

#ifdef PPLAY_ENABLE_P2PLAY
bool Player::isP2PlayPlayback() const {
    if (isSavedCopy() || file.path.empty()) return false;
    auto *io = pplay::Io::get();
    return io != nullptr && io->getDeviceType(file.path) == pplay::Io::DeviceType::P2Play;
}
#endif

pplay::PlaybackStats Player::getNetworkPlaybackStats() const {
    return statsCacheKey == file.path ? statsCache : pplay::PlaybackStats{};
}

std::string Player::keyOf(const std::string &path) {
    std::string key = pplay::Io::get()->streamUrl(pplay::Paths::normalizeSmbPathSeparators(path));
    std::replace(key.begin(), key.end(), '\\', '/');
    while (key.size() > 1 && key.back() == '/') {
        key.pop_back();
    }
    return key;
}

bool Player::isPlaying(const std::string &path) {
    return !playingKey.empty() && !path.empty() && keyOf(path) == playingKey;
}

bool Player::isPlayingKey(const std::string &key) const {
    return !playingKey.empty() && key == playingKey;
}

void Player::forgetProgress() {
    progressForgotten = true;
    pplay::Utility::log(pplay::Utility::LogLevel::Info, "Player::forgetProgress: " + playingKey);
}

bool Player::load(const MediaFile &f, bool firstTry, const std::string &options) {
    // (the last seek target: of another file)
    scrubSent = -1;
    auto *io = pplay::Io::get();
    if (io != nullptr) io->touchSavedFile(f.path);
    MediaInfo::touch(f);
    if (reloadPending) {
        reloadPending = false;
        main->getStatus()->hide();
    }

    // Keep the explicit pre-load stop: it prevents the previous file's frame from
    // surviving a replacement on platforms where loadfile takes longer to switch.
    texture->clearFrame();
    texture->setWaiting(true);
    if (!mpv->isStopped()) {
        skipStopEvent = true;
        mpv->stop();
    }

    eofPaused = false;
    file = f;
    mpv->setKeepOpen(!isPlaylistFile()
                     && main->getConfig()->getOption(OPT_PLAYBACK_MODE)->getInteger() == 0
                     && main->getConfig()->getOption(OPT_SLEEP_TIMER)->getInteger() >= 0);
    std::string opts = options;
    if (!isPlaylistFile()) {
        bool existsInQueue = false;
        for (auto &queueFile: playbackQueue) {
            if (queueFile.path == file.path) {
                existsInQueue = true;
                break;
            }
        }
        const bool filterByType =
                main->getConfig()->getOption(OPT_PLAYBACK_TYPE_FILTER)->getInteger() != 0;
        if (!existsInQueue || queueTypeFiltered != filterByType) {
            refreshPlaybackQueue();
        }
    }

    if (firstTry) {
        startDecoding();
        retryCount = 0;
        lastTime = 0;
        userPaused = loadPaused;
        progressForgotten = false;
        // restored session: progress written only after playing a while,
        // another client may have a newer one
        holdProgress = loadPaused;
        holdFrom = -1;
    }
    reloadPending = false;
    watchClock.restart();
    playbackWatchdog.reset(0.0);
    lastProgressSave = 0;
    lastKnownDuration = 0;
    lastKnownPosition = 0;
    durationProbeRequested = false;
    pplay::Utility::log(pplay::Utility::LogLevel::Debug,
                        "Player::load path=" + encoding::fix(file.path) + " name=" + encoding::fix(file.name) + " type="
                                + std::to_string((int) file.type) + " firstTry=" + std::to_string(firstTry ? 1 : 0)
                                + " retryCount=" + std::to_string(retryCount));
    std::string path = io != nullptr ? io->streamUrl(file.path) : file.path;
    copyPath = io != nullptr ? io->localCopy(file.path) : std::string();
#ifdef __SMB2__
    if (Utility::startWith(path, "smb://")) {
        std::replace(path.begin(), path.end(), '\\', '/');
        path.replace(0, strlen("smb://"), "smb2://");
        if (copyPath.empty()) {
            opts += ",hr-seek=no";
        }
    }
#endif
    copyUrl = copyPath.empty() ? "" : path;
    // http(s) with "user:password@": credentials sent with the first request (ffmpeg
    // waits for the 401 answer otherwise, a request more on each open / seek, or fails
    // when the server sends no challenge). Not set for all: an empty "Basic" header then.
    size_t scheme = path.find("://");
    if (scheme != std::string::npos && (Utility::startWith(path, "http://") || Utility::startWith(path, "https://"))) {
        size_t hostEnd = path.find_first_of("/?#", scheme + 3);
        size_t at = path.find('@', scheme + 3);
        if (at != std::string::npos && (hostEnd == std::string::npos || at < hostEnd)) {
            opts += std::string(opts.empty() ? "" : ",") + "stream-lavf-o-append=auth_type=basic";
        }
    }

    applyLanguages();
    // no subtitles by default without a preferred language (a watch_later choice still applies)
    char *slang = mpv_get_property_string(mpv->getHandle(), "slang");
    mpv_set_property_string(mpv->getHandle(), "sid", slang && slang[0] ? "auto" : "no");
    mpv_free(slang);

    externalGeneration++;
    externalPending = 0;
    externalAdded.clear();
    externalAll.clear();
    externalBindings.clear();
    externalSelect[0].clear();
    externalSelect[1].clear();
    hadWatchLater = pplay::Utility::isWatchLaterExist(path);
    // a video may have its audio off on purpose
    bool moving = false;
    for (auto &video: file.mediaInfo.videos) {
        moving |= !video.albumart;
    }
    if (hadWatchLater && !moving) {
        pplay::Utility::fixWatchLater(path);
    }
    // A marked-watched file, or a watch-later position in its final 10 seconds,
    // starts over instead of resuming near the end.
    const double watchLaterPosition = pplay::Utility::watchLaterPosition(path);
    const bool watchLaterNearEnd = pplay::Utility::isWatchLaterNearEnd(path, file.mediaInfo.duration)
                                   || pplay::Utility::isNearEnd(watchLaterPosition, file.mediaInfo.duration);
    if (hadWatchLater && opts.find("start=") == std::string::npos
        && (pplay::Utility::isWatchLaterWatched(path) || watchLaterNearEnd)) {
        opts += std::string(opts.empty() ? "" : ",") + "start=0";
    }
    // Restore per-user server progress, keeping the configured source priority.
    const bool serverFirst = main->getConfig()->getOption(OPT_SERVER_PROGRESS)->getInteger() == 2;
    if ((!hadWatchLater || serverFirst) && opts.find("start=") == std::string::npos && syncsProgress()) {
        double position = 0, storedDuration = 0;
        long duration = file.mediaInfo.duration;
        std::string error;
        if (io != nullptr && io->getPlaybackProgress(file.path, copyPath.empty(), &position, &storedDuration, &error)) {
            if (duration <= 0 && storedDuration > 0) {
                duration = (long) storedDuration;
                file.mediaInfo.duration = duration;
                file.mediaInfo.save(file);
                main->getFiler()->setMediaInfo(file, file.mediaInfo);
            }
        } else if (!error.empty()) {
            pplay::Utility::log(pplay::Utility::LogLevel::Debug, "Server progress read: " + error);
        }
        if (duration > 0) lastKnownDuration = duration;
        if (position > 10 && (duration <= 0 || position < (double) duration - 30)) {
            opts += std::string(opts.empty() ? "" : ",") + "start=" + std::to_string((int) position);
            pplay::Utility::log(pplay::Utility::LogLevel::Info,
                                "Player: " + pplay::Io::networkTypeName(io->getNetworkType(io->originalPath(file.path)))
                                        + " position " + std::to_string((int) position));
        }
    }
    clearAudioScreen();
    // the previous file track may not exist here ("no" would fail an audio file)
    mpv_set_property_string(mpv->getHandle(), "aid", "auto");

    pplay::Utility::log(pplay::Utility::LogLevel::Debug, "Player::load effective_url=" + path + " options=" + opts);
    // Apply this network's MPV memory cap before opening the stream.
    mpv->setCache(io != nullptr ? io->mpvBuffer(f.path) : 150);
    int res = mpv->load(path, Mpv::LoadType::Replace, opts);
    if (res != 0) {
        pplay::Utility::log(pplay::Utility::LogLevel::Error, "Player::load error code=" + std::to_string(res) + " msg="
                                                                     + std::string(mpv_error_string(res)) + " opts="
                                                                     + opts + " try=" + std::to_string(retryCount));
        main->getStatus()->show("Error", "Could not play file: " + std::string(mpv_error_string(res)));
        return false;
    }

    if (!isMenuVisible()) {
        osd->peek();
    }

    return true;
}

void Player::onLoadEvent() {
    MediaInfo loadedInfo = mpv->getMediaInfo(file);
    if (loadedInfo.duration <= 0 && file.mediaInfo.duration > 0) loadedInfo.duration = file.mediaInfo.duration;
    file.mediaInfo = loadedInfo;
    file.mediaInfo.save(file);
    // the details panel shows it
    main->getFiler()->setMediaInfo(file, file.mediaInfo);
    if (file.mediaInfo.duration <= 0 && pplay::Io::get() != nullptr &&
        pplay::Io::get()->needsDurationProbe(file.path)) {
        durationProbeRequested = true;
        durationProbeClock.restart();
        main->getFiler()->requestMediaProbe(file);
    }

    menusBuildPending = true;
    pictureUrls = pictureUrlsOf(file);
    picturesFailed = false;
    updateAudioScreen();

    mpv->restoreVolume();
    mpv->restoreSpeed();
    mpv->saveVolume();
    if (loadPaused) {
        loadPaused = false;
        userPaused = true;
    } else {
        resume();
    }

    // the tracks chosen for the previous file: mpv drops them when the tracks differ,
    // and they do (the external tracks of the previous file)
    applyTrackChoices();
    startExternalTracks();
    if (externalPending == 0) {
        selectAudioIfNone();
    }
}

void Player::updateFrame() {
    const float scale = getScale().x;
    const float alpha = isVisible() ? std::max(0.0f, std::min(1.0f, (1 - scale) / 0.75f)) : 0;
    if (alpha <= 0 || fullscreen) {
        frame->setVisibility(Visibility::Hidden);
        return;
    }
    // In the parent's coordinates (as the frame): no window scaling (a resized window).
    const FloatRect bounds = getTransform().transformRect(getLocalBounds());
    frame->setPosition(std::round(bounds.left), std::round(bounds.top));
    frame->setSize(std::round(bounds.left + bounds.width) - std::round(bounds.left),
                   std::round(bounds.top + bounds.height) - std::round(bounds.top));
    Color color = COLOR_ACCENT;
    // The unselected miniature uses the same subdued accent as the current breadcrumb.
    color.a = (uint8_t) (255 * alpha * (miniatureSelected ? 1.0f : 0.28f));
    frame->setOutlineColor(color);
    frame->setVisibility(Visibility::Visible);
}
 
void Player::refreshPlaybackQueue() {
    playbackQueue = main->getFiler()->getFilesSnapshot();
    queueTypeFiltered = main->getConfig()->getOption(OPT_PLAYBACK_TYPE_FILTER)->getInteger() != 0;
    if (queueTypeFiltered) {
        const bool audio = pplay::ExternalTracks::isAudio(file.name);
        playbackQueue.erase(
                std::remove_if(playbackQueue.begin(), playbackQueue.end(), [audio](const MediaFile &candidate) {
                    if (!pplay::Utility::isMedia(candidate)) {
                        return false;
                    }
                    // A playlist has no single audio/video type of its own.
                    if (c2d::Utility::endsWith(candidate.name, ".m3u", false)
                        || c2d::Utility::endsWith(candidate.name, ".m3u8", false)) {
                        return true;
                    }
                    return pplay::ExternalTracks::isAudio(candidate.name) != audio;
                }),
                playbackQueue.end());
    }
    shuffleOrder.clear();
    menusPlaylistBuildPending = true;
}

void Player::onUpdate() {
    if (audioFilterPending && audioFilterRetryClock.getElapsedTime().asMilliseconds() >= 250) {
        audioFilterRetryClock.restart();
        applyAudioFilter();
    }
    if (miniatureSelected && miniatureSnapPending &&
        miniatureMoveClock.getElapsedTime().asMilliseconds() >= 350) {
        miniatureSnapPending = false;
        snapMiniatureToNearestEdge();
    }
    updateServerProgress();
    mpv->setKeepOpen(!isPlaylistFile()
                     && main->getConfig()->getOption(OPT_PLAYBACK_MODE)->getInteger() == 0
                     && main->getConfig()->getOption(OPT_SLEEP_TIMER)->getInteger() >= 0);
    if (!mpv->isStopped() && mpv->isAtEnd() && !eofPaused
        && main->getConfig()->getOption(OPT_PLAYBACK_MODE)->getInteger() == 0
        && main->getConfig()->getOption(OPT_SLEEP_TIMER)->getInteger() >= 0 && !isPlaylistFile()) {
        eofPaused = true;
        pause();
        osd->expand();
    }
    if (!mpv->isAtEnd()) eofPaused = false;
    if (!mpv->isStopped() && !isPlaylistFile()) {
        const bool filterByType =
                main->getConfig()->getOption(OPT_PLAYBACK_TYPE_FILTER)->getInteger() != 0;
        if (queueTypeFiltered != filterByType) {
            refreshPlaybackQueue();
        }
    }
    updateShuffle();
    updateScrub();
    updateExternalTracks();
    updatePlaybackStats();
    updateBufferingStatus();
    updateMiniatureControls();
    updateDecoding();
    if (volumeDirty && volumeClock.getElapsedTime().asSeconds() >= 2) {
        saveVolume();
    }
    // playback-abort may briefly become true while mpv replaces a decoder
    // or switches tracks. Preserve the user's overlay choice; only pause refresh.
    if (info_text->isVisible() && !mpv->isStopped()
        && infoClock.getElapsedTime().asMilliseconds() >= 500) {
        updateInfo();
    }

    if (reloadPending && reloadClock.getElapsedTime().asMilliseconds() >= reloadDelayMs) {
        reloadPending = false;
        // the stalled file stop event is not an end of playback
        skipStopEvent = !mpv->isStopped();
        std::string opts;
        if (reloadPosition > 0) {
            opts = "start=" + std::to_string(reloadPosition);
        }
        if (reloadPaused) {
            opts += std::string(opts.empty() ? "" : ",") + "pause=yes";
        }
        load(file, false, opts);
    }

    if (mpv->isAvailable()) {
        long position = mpv->getPosition();
        long duration = mpv->getDuration();
        if (duration <= 0 && durationProbeRequested &&
            durationProbeClock.getElapsedTime().asMilliseconds() >= 500) {
            durationProbeClock.restart();
            const long probed = main->getFiler()->mediaDuration(file.path);
            if (probed > 0) {
                duration = probed;
                file.mediaInfo.duration = duration;
                file.mediaInfo.save(file);
                main->getFiler()->setMediaInfo(file, file.mediaInfo);
            }
        }
        if (duration > 0.0) {
            lastKnownDuration = duration;
            if (file.mediaInfo.duration <= 0) {
                file.mediaInfo.duration = duration;
                file.mediaInfo.save(file);
                main->getFiler()->setMediaInfo(file, file.mediaInfo);
            }
        }
        if (position > 0.0) {
            lastKnownPosition = position;
        }
        int interval = main->getConfig()->getOption(OPT_PROGRESS_INTERVAL)->getInteger();
        if (holdProgress && position > 0 && !mpv->isPaused()) {
            if (holdFrom < 0) {
                holdFrom = position;
            } else if (std::labs(position - holdFrom) >= interval) {
                holdProgress = false;
            }
        }
        if (keepsProgress(position, duration) && std::labs(position - lastProgressSave) >= interval) {
            saveProgress(false);
            pplay::Utility::log(pplay::Utility::LogLevel::Debug,
                                "Player::onUpdate::saveProgress position=" + std::to_string(position)
                                        + " duration=" + std::to_string(duration));
            lastProgressSave = position;
        }
        updateMpvLog();
        // all the queued events (log messages may come by many)
        for (int count = 0; count < 128; count++) {
            mpv_event *event = mpv->getEvent();
            if (event == nullptr || event->event_id == MPV_EVENT_NONE) {
                break;
            }
            onMpvEvent(event);
        }
        if (!mpv->isStopped()) {
            if (!reloadPending) {
                updateWatchdog();
            }
            if (!playbackStarted && !main->getStatus()->isVisible()) {
                showLoading();
            }
            if (!frameDrawn && mpv->isAvailable()) {
                if (position > 0.0 && startPlaybackPosition == -1) {
                    startPlaybackPosition = position;
                }
                if (startPlaybackPosition != -1 && position >= (startPlaybackPosition + 0.5)) {
                    texture->drawFrame();
                    frameDrawn = true;
                }
            }
        }
    }

    if (isVisible()) {
        Rectangle::onUpdate();
    }
}

void Player::pause() {
    userPaused = true;
    mpv->pause();
    if (keepsProgress(lastKnownPosition, lastKnownDuration)) {
        saveProgress(false);
        pplay::Utility::log(pplay::Utility::LogLevel::Info,
                            "Player::pause::saveProgress lastKnownPosition=" + std::to_string(lastKnownPosition)
                                    + " lastKnownDuration=" + std::to_string(lastKnownDuration));
    }
#ifdef __SWITCH__
    if (main->getConfig()->getOption(OPT_CPU_BOOST)->getString() == "Enabled") {
        pplay::Utility::setCpuClock(pplay::Utility::CpuClock::Min);
    }
#endif
}

void Player::resume() {
    userPaused = false;
    if (mpv->isAtEnd()) {
        // Keep the EOF latch until the observed eof-reached flag clears;
        // otherwise the next update could pause the just-restarted file again.
        mpv->seekTo(0, true);
        lastProgressSave = 0;
    }
    mpv->resume();
#ifdef __SWITCH__
    if (main->getConfig()->getOption(OPT_CPU_BOOST)->getString() == "Enabled") {
        pplay::Utility::setCpuClock(pplay::Utility::CpuClock::Max);
    }
#endif
}

void Player::keepProgressNow() {
    if (mpv->isStopped()) {
        return;
    }
    long position = mpv->getPosition();
    long duration = mpv->getDuration();
    if (position > 0) {
        lastKnownPosition = position;
    }
    if (duration > 0) {
        lastKnownDuration = duration;
    }
    if (keepsProgress(lastKnownPosition, lastKnownDuration)) {
        saveProgress(true);
    }
    if (auto *io = pplay::Io::get()) io->flushPlaybackProgress(file.path);
}

void Player::stop() {
    if (reloadPending) {
        reloadPending = false;
        main->getStatus()->hide();
    }
    setInfoVisible(false);
    mpv->stop();
    // the directory marks after the progress saved
    pplay::FolderMarks::forget();
}

bool Player::isFullscreen() {
    return fullscreen;
}

void Player::selectMiniature() {
    if (fullscreen || mpv->isStopped()) return;
    miniatureSelected = true;
    setVisibility(Visibility::Visible, true);
}

void Player::deselectMiniature() {
    miniatureSelected = false;
    miniatureSnapPending = false;
}

void Player::moveMiniature(float dx, float dy, bool animate) {
    if (fullscreen || (dx == 0.0f && dy == 0.0f)) return;
    const Vector2f window = main->getSize();
    const Vector2f size = getSize() * 0.25f;
    const float minX = std::min(0.0f, size.x - window.x);
    const float minY = std::min(0.0f, size.y - window.y);
    miniaturePosition.x = std::max(minX, std::min(0.0f, miniaturePosition.x + dx));
    miniaturePosition.y = std::max(minY, std::min(0.0f, miniaturePosition.y + dy));

    // Leaving the weak (15%) edge zone makes the position user-controlled and
    // prevents automatic relocation when the active panel changes.
    const float edgeZone = window.x * 0.15f;
    if (miniatureDock == MiniatureDock::Right && miniaturePosition.x < -edgeZone) {
        miniatureDock = MiniatureDock::Free;
    } else if (miniatureDock == MiniatureDock::Left
               && miniaturePosition.x > minX + edgeZone) {
        miniatureDock = MiniatureDock::Free;
    }

    const Vector2f target = window + miniaturePosition;
    if (animate) {
        tweenPosition->setFromTo(getPosition(), target, 0.12f);
        tweenPosition->play(TweenDirection::Forward, true);
        miniatureSnapPending = true;
        miniatureMoveClock.restart();
    } else {
        // Do not restart a short tween on every touch/mouse motion event: it
        // continually resets before becoming visible, so the miniature appears stuck.
        tweenPosition->setState(TweenState::Stopped);
        setPosition(target);
        miniatureSnapPending = false;
    }
}

void Player::snapMiniatureToNearestEdge() {
    miniatureSnapPending = false;
    if (fullscreen) return;
    const Vector2f window = main->getSize();
    const Vector2f size = getSize() * 0.25f;
    const float minX = std::min(0.0f, size.x - window.x);
    const float edgeZone = window.x * 0.15f;
    const float inset = std::min(12.0f * main->getScaling().x,
                                 std::max(0.0f, (window.x - size.x) / 2.0f));
    if (miniaturePosition.x >= -edgeZone) {
        miniatureDock = MiniatureDock::Right;
        miniaturePosition.x = -inset;
    } else if (miniaturePosition.x <= minX + edgeZone) {
        miniatureDock = MiniatureDock::Left;
        miniaturePosition.x = minX + inset;
    } else {
        miniatureDock = MiniatureDock::Free;
    }
    const Vector2f target = window + miniaturePosition;
    tweenPosition->setFromTo(getPosition(), target, 0.18f);
    tweenPosition->play(TweenDirection::Forward, true);
}

void Player::updateMiniatureControls() {
    const Vector2f size = getSize();
    const float inset = 18.0f * main->getScaling().y;
    const float outside = 26.0f * main->getScaling().y;
    // The arrows sit beyond the four thumbnail edges; the corner glyphs form
    // a viewfinder frame around the image instead of a maximize button over it.
    const Vector2f arrowPositions[] = {
        {size.x / 2.0f, -outside},
        {size.x + outside, size.y / 2.0f},
        {size.x / 2.0f, size.y + outside},
        {-outside, size.y / 2.0f}
    };
    const Vector2f cornerPositions[] = {
        {inset, inset}, {size.x - inset, inset},
        {inset, size.y - inset}, {size.x - inset, size.y - inset}
    };
    const bool shown = miniatureSelected && !fullscreen && isVisible() && !mpv->isStopped();
    for (size_t i = 0; i < 4; ++i) {
        miniatureMoveArrows[i]->setPosition(arrowPositions[i].x, arrowPositions[i].y);
        miniatureMoveArrows[i]->setVisibility(shown ? Visibility::Visible : Visibility::Hidden, false);
        miniatureCorners[i]->setPosition(cornerPositions[i].x, cornerPositions[i].y);
        miniatureCorners[i]->setVisibility(shown ? Visibility::Visible : Visibility::Hidden, false);
    }
}

void Player::alignMiniatureWithPanel(bool detailsFocused) {
    if (fullscreen) return;
    const Vector2f window = main->getSize();
    const Vector2f size = getSize() * 0.25f;
    const float minX = std::min(0.0f, size.x - window.x);
    const float inset = std::min(12.0f * main->getScaling().x,
                                 std::max(0.0f, (window.x - size.x) / 2.0f));
    const float leftX = minX + inset;

    // The Details panel covers the right side of the list. Move every miniature
    // to the left while it is open, including a freely positioned one, and keep
    // the user's complete position/dock mode for the reverse tween.
    pplay::MiniaturePanelDock::update(detailsFocused, leftX,
        miniaturePosition.x, miniaturePosition.y, miniatureDock,
        miniaturePanelPositionSaved,
        miniaturePanelSavedPosition.x, miniaturePanelSavedPosition.y,
        miniaturePanelSavedDock);

    const Vector2f target = window + miniaturePosition;
    tweenPosition->setFromTo(getPosition(), target, 0.28f);
    tweenPosition->play(TweenDirection::Forward, true);
}

void Player::setFullscreen(bool fs, bool hide) {

    if (fs == fullscreen) {
        if (hide) {
            setVisibility(Visibility::Hidden, true);
        }
        return;
    }

    fullscreen = fs;

    if (!fullscreen) {
        miniatureSelected = false;
        miniatureSnapPending = false;
        if (hide) {
            setVisibility(Visibility::Hidden, true);
        } else {
            tweenScale->play(TweenDirection::Backward);
            tweenPosition->setFromTo(getPosition(), main->getSize() + miniaturePosition, 0.5f);
            tweenPosition->play(TweenDirection::Forward, true);
        }
        osd->hide();
        hideMenus();
        main->getFiler()->setVisibility(Visibility::Visible, true);
        main->getStatusBar()->setVisibility(Visibility::Visible, true);
    } else {
        miniatureSelected = false;
        miniatureSnapPending = false;
        main->getFiler()->setVisibility(Visibility::Hidden, true);
        main->getStatusBar()->setVisibility(Visibility::Visible, true);
        setVisibility(Visibility::Visible, true);
        tweenScale->play(TweenDirection::Forward);
        // The player frame and video stay inside Main's horizontal safe viewport.
        tweenPosition->setFromTo(getPosition(), main->getSize(), 0.5f);
        tweenPosition->play(TweenDirection::Forward, true);
        osd->peek();
    }
}

const std::string &Player::getTitle() const {
    if (isPlaylistFile()) {
        displayTitle = mpv->getPlaylistCurrentTitle();
        if (displayTitle.empty()) {
            displayTitle = file.name;
        }
        displayTitle = "#" + std::to_string(mpv->getPlaylistPos() + 1) + ". " + displayTitle;
    } else {
        displayTitle = file.name;
    }
    return displayTitle;
}

bool Player::syncsProgress() const {
    auto *io = pplay::Io::get();
    return io != nullptr && io->syncProgressEnabled(file.path);
}

bool Player::keepsProgress(long position, long duration) const {
    PPLAYConfig *config = main->getConfig();
    long minLength = (long) config->getOption(OPT_PROGRESS_MIN_LENGTH)->getInteger() * 60;
    return position > 0 && duration > 0 && duration >= minLength && !progressForgotten;
}

bool Player::hasVideo() const {
    return !file.mediaInfo.videos.empty();
}

bool Player::isPlaylistFile() const {
    return file.name.size() >= 4
           && (file.name.compare(file.name.size() - 4, 4, ".m3u") == 0
               || file.name.compare(file.name.size() - 5, 5, ".m3u8") == 0);
}

const std::vector<MediaFile> &Player::getPlaybackQueue() const {
    return playbackQueue;
}

Mpv *Player::getMpv() {
    return mpv;
}

void Player::applyUiScale() {
    const Vector2f sc = main->getScaling();
    frame->setOutlineThickness(std::max(1.0f, static_cast<float>(std::round(sc.x * 4 / 3))));

    info_text->setCharacterSize(main->getFontSize(Main::FontSize::Medium));
    info_text->setLineSpacingModifier((int) (4 * sc.y));
    info_text->setPosition(20 * sc.x, 60 * sc.y);
    const unsigned int arrowSize = static_cast<unsigned int>(std::round(40 * sc.y));
    const unsigned int cornerSize = static_cast<unsigned int>(std::round(72 * sc.y));
    for (size_t i = 0; i < 4; ++i) {
        if (miniatureMoveArrows[i] != nullptr) {
            miniatureMoveArrows[i]->setCharacterSize(arrowSize);
            miniatureMoveArrows[i]->setOutlineThickness(std::max(1.0f, static_cast<float>(std::round(4 * sc.y))));
        }
        if (miniatureCorners[i] != nullptr) {
            miniatureCorners[i]->setCharacterSize(cornerSize);
            miniatureCorners[i]->setOutlineThickness(std::max(1.0f, static_cast<float>(std::round(3 * sc.y))));
        }
    }
}

void Player::applyOsdScale() {
    PlayerOSD *old = osd;
    auto *replacement = new PlayerOSD(main);
    replacement->copyStateFrom(*old);
    delete old;
    osd = replacement;
    Player::add(osd);
}

void Player::applyConfig() {
    pplay::Utility::setWatchedTolerance(main->getConfig()->getOption(OPT_WATCHED_TOLERANCE)->getInteger());
    applyLanguages();
    applyAudioFilter();
    PPLAYConfig *config = main->getConfig();
    // Pixel-based subtitle position and its OSD overlap are owned by PlayerOSD::onUpdate().
    mpv->setSubFontSize(config->getOption(OPT_SUB_FONT_SIZE)->getInteger());
    mpv->setSubColor(config->getOption(OPT_SUB_COLOR)->getString());
    mpv->setSubOutlineColor(config->getOption(OPT_SUB_OUTLINE_COLOR)->getString());
    mpv_set_property_string(mpv->getHandle(), "sub-ass-override",
                            main->getConfig()->getOption(OPT_SUB_ASS_PLAIN)->getInteger() != 0 ? "force" : "scale");
    // on change only (the audio output opened again)
    static const char *channels[] = {"stereo", "auto-safe", "5.1", "7.1"};
    static int appliedLayout = -1;
    int layout = std::max(0, std::min(3, main->getConfig()->getOption(OPT_AUDIO_CHANNELS)->getInteger()));
    if (layout != appliedLayout) {
        appliedLayout = layout;
        mpv_set_property_string(mpv->getHandle(), "audio-channels", channels[layout]);
    }
    int dither = main->getConfig()->getOption(OPT_DITHER)->getInteger();
    mpv_set_property_string(mpv->getHandle(), "dither", dither == 0 ? "no" : dither == 1 ? "ordered" : "fruit");
    mpv_set_property_string(mpv->getHandle(), "dither-depth", dither == 0 ? "no" : "auto");
    // takes effect from the next file
    // the accent color, the setting
    updateAudioScreen();
}
