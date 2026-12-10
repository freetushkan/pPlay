//
// Player keys and the information overlay.
//

#include <algorithm>
#include <cmath>
#include <sstream>

#include "main.h"
#include "platform.h"
#include "player.h"
#include "player_osd.h"
#include "video_texture.h"
#include "encodings.h"
#include "input_map.h"
#include "i18n.h"

using namespace c2d;

bool Player::onInput(c2d::Input::Player *players) {
    unsigned int keys = players[0].buttons;
    pplay::Utility::log(pplay::Utility::LogLevel::Debug, "Player::onInput keys=" + pplay::Utility::getKeysString(keys));

    // A full OSD owns pointer input so its buttons and seek bar get first refusal.
    if (osd->isExpanded() && isFullscreen()) {
        if (keys & (Input::Touch | pplay::InputMap::PointerUp)) {
            return C2DObject::onInput(players);
        }
    } else if (keys & Input::Touch) {
        // A minimized player does not own pointer gestures. The filer routes the
        // complete press/move/release sequence so taps and drags cannot race.
        if (!isFullscreen()) return false;
        if (!pointerDown) {
            pointerDown = true;
            pointerDragging = false;
            pointerStart = players[0].touch;
        }
        return true;
    } else if (keys & pplay::InputMap::PointerUp) {
        const Vector2f released = players[0].touch;
        const bool wasDown = pointerDown;
        const bool dragged = pointerDragging;
        pointerDown = pointerDragging = false;
        if (wasDown && isFullscreen()) {
            const float dy = released.y - pointerStart.y;
            if (pointerStart.y <= main->getSize().y * 0.4f && dy >= 80 * main->getScaling().y) {
                setFullscreen(false);
            } else {
                osd->expand();
            }
            return true;
        }
    }

    if (reloadPending && mpv->isStopped() && (keys & Input::B)) {
        pplay::Utility::log(pplay::Utility::LogLevel::Info, "Player: reload cancelled");
        stop();
        texture->clearFrame();
        setFullscreen(false, true);
        return true;
    }

    // the bumpers and triggers: 0 normal, 1 swapped, 2 off
    int shoulders = shoulderMode();
    bool swap = shoulders == 1;
    int btnSpeedReset = shoulders == 2 ? 0 : swap ? c2d::Input::LT : c2d::Input::LB;
    int btnSpeedUp = shoulders == 2 ? 0 : swap ? c2d::Input::RT : c2d::Input::RB;
    int btnSeekBack = shoulders == 2 ? 0 : swap ? c2d::Input::LB : c2d::Input::LT;
    int btnSeekForward = shoulders == 2 ? 0 : swap ? c2d::Input::RB : c2d::Input::RT;

    // the menus (tracks, settings...): seeking still works (to listen again while choosing)
    bool menu = isMenuVisible();
    bool mainMenu = main->getMenuMain()->isMenuVisible();
    if (((menu && isFullscreen()) || mainMenu) && !mpv->isStopped() && (keys & (btnSeekBack | btnSeekForward))) {
        scrub((keys & btnSeekBack) ? -1 : 1);
        return true;
    }

    // loading: Back minimizes
    if (isFullscreen() && isLoading() && !menu && !mainMenu && !main->getFiler()->isVisible()
        && (keys & Input::B) && !osd->isExpanded()) {
        setFullscreen(false);
        return true;
    }

    // minimized: the OSD keeps nothing
    if (mpv->isStopped() || main->getFiler()->isVisible() || menu || mainMenu) {
        return isFullscreen() && !mainMenu && C2DObject::onInput(players);
    }

    if (btnSpeedReset && (keys & btnSpeedReset)) {
        if (mpv->getSpeed() != 1.00) {
            setSpeed(1);
        } else {
            getMpv()->seek(-1.00f);
        }
    } else if (btnSpeedUp && (keys & btnSpeedUp)) {
        double new_speed = mpv->getSpeed() + 0.05;
        if (new_speed <= 3) {
            setSpeed(new_speed);
        }
    } else if (keys & (btnSeekBack | btnSeekForward)) {
        scrub((keys & btnSeekBack) ? -1 : 1);
        return true;
    } else if (keys & Input::Start) {
        setInfoVisible(!isInfoVisible());
    } else if (keys & (Input::Up | Input::Down)) {
        int delta = (keys & Input::Up) ? 1 : -1;
        if (keys & Input::Y) {
            // the screen backlight if any (Switch handheld), else the picture
            if (!changeBacklight(delta)) {
                changeBrightness(delta);
            }
        } else if (!osd->isExpanded()) {
            // the first press shows the panel only
            osd->expand();
            return true;
        } else {
            changeVolume(delta);
        }
    }

    if (osd->isExpanded()) {
        return C2DObject::onInput(players);
    }

    // left / right: the seek (the OSD keeps them for its buttons)
    if (keys & (Input::Left | Input::Right)) {
        scrub((keys & Input::Left) ? -1 : 1);
        return true;
    }

    if (keys & Input::B) {
        setFullscreen(false);
        return true;
    } else if (keys & Input::X) {
        main->getMenuVideo()->setVisibility(Visibility::Visible, true);
        return true;
    } else if (keys & Input::A) {
        togglePause();
    }

    if (keys && !osd->isExpanded()) {
        osd->expand();
    }

    return true;
}

int Player::shoulderMode() {
#if defined(__ANDROID__) || defined(__LINUX__)
    // no setting there: the default
    return 0;
#else
    return main->getConfig()->getOption(OPT_SWAP_CONTROLS)->getInteger();
#endif
}

void Player::scrub(int direction) {
    double duration = (double) mpv->getDuration();
    double time = mpv->getTime();
    // a new one: another direction, or a pause since the last key (taps in a row: one seek
    // going on, its seek sent between them or not)
    float since = scrubLast.getElapsedTime().asSeconds();
    bool fresh = direction != scrubDirection || since > 0.6f;
    if (!scrubbing) {
        // from where the last seek went while mpv is not there yet (its time the old one)
        float sinceSeek = scrubSeek.getElapsedTime().asSeconds();
        bool lagging = scrubSent >= 0 && sinceSeek < 3.0f
                       && (mpv->isSeeking() || std::fabs(time - scrubSent) > sinceSeek + 1.0);
        scrubTarget = std::max(0.0, lagging ? scrubSent : time);
    }
    if (fresh || !scrubbing) {
        scrubbing = true;
        scrubDirection = direction;
        scrubHeld.restart();
        // no preview: paused till the seek (no sound running away meanwhile)
        if (!scrubPaused && !seekPreview() && !mpv->isPaused()) {
            mpv->pause();
            scrubPaused = true;
        }
    }
    // a tap: about 0.5 % of the file (5..15 s); held: a speed (seconds of the file a second)
    // from twice a tap, growing evenly over 4 s of holding to the whole file in 20 s (4 times
    // the start at least: short files too), slower where little is left
    double base = duration > 0 ? std::max(5.0, std::min(15.0, duration * 0.005)) : 10.0;
    double step = base;
    if (!fresh) {
        float held = std::min(1.0f, scrubHeld.getElapsedTime().asSeconds() / 4);
        double top = duration > 0 ? duration / 20 : 120.0;
        double speed = std::max(base * 2, top * (0.05 + 0.95 * held * held));
        double left = direction > 0 ? (duration > 0 ? duration - scrubTarget : 600.0) : scrubTarget;
        speed = std::min(speed, std::max(base * 2, left));
        step = speed * std::min(0.5f, since);
    }
    scrubTarget += direction * step;
    scrubTarget = std::max(0.0, duration > 0 ? std::min(scrubTarget, duration - 1) : scrubTarget);
    scrubPending = true;
    scrubLast.restart();
    osd->peek();
    main->getStatus()->show("Info", pplay::Utility::formatTime(scrubTarget) + " / " + pplay::Utility::formatTime(duration));
}

bool Player::seekPreview() {
    // (the visualizer: its last frame kept meanwhile, see VideoTexture)
    int mode = main->getConfig()->getOption(OPT_SEEK_PREVIEW)->getInteger();
    // local: the saved copies too
    return mode == 2 || (mode == 1 && ((pplay::Io *) main->getIo())->getDeviceType(file.path)
                                              == pplay::Io::DeviceType::Local);
}

void Player::updateScrub() {
    if (!scrubbing || mpv->isStopped()) {
        scrubbing = false;
        scrubPaused = false;
        return;
    }
    // one seek at a time (each shows its frame); a slow one (a stream) given up for the newer
    // target; the last one exact
    bool done = scrubLast.getElapsedTime().asSeconds() > 0.4f;
    // no preview: none while held, one at the end
    if (!done && !seekPreview()) {
        return;
    }
    if (mpv->isSeeking() && scrubSeek.getElapsedTime().asSeconds() < 1.0f) {
        return;
    }
    // audio: exact at once (no keyframe to show first, each seek restarts the sound)
    bool exact = done || !mpv->hasMovingVideo();
    bool sent = scrubExact && scrubSent == scrubTarget;
    // resumed before the seek (paused, a seek steps a frame and stays paused)
    if (done && scrubPaused) {
        scrubPaused = false;
        mpv->resume();
    }
    if (scrubPending || (done && !sent)) {
        mpv->seekTo(scrubTarget, exact);
        scrubExact = exact;
        scrubSent = scrubTarget;
        scrubPending = false;
        scrubSeek.restart();
    }
    if (done) {
        scrubbing = false;
    }
}

void Player::onMediaKeys(unsigned int keys) {
    if (mpv->isStopped()) {
        return;
    }

    if (keys & pplay::InputMap::PlayPause) {
        togglePause();
    } else if (keys & pplay::InputMap::Stop) {
        main->getStatus()->show("Info", "Stopping playback");
        stop();
    } else if (keys & (pplay::InputMap::FastForward | pplay::InputMap::Rewind)) {
        scrub((keys & pplay::InputMap::Rewind) ? -1 : 1);
    } else if (keys & (pplay::InputMap::Next | pplay::InputMap::Previous)) {
        osd->peek();
        playSibling((keys & pplay::InputMap::Previous) ? -1 : 1);
    } else if (keys & (pplay::InputMap::VolumeUp | pplay::InputMap::VolumeDown)) {
        changeVolume((keys & pplay::InputMap::VolumeUp) ? 1 : -1);
    }
}

void Player::setSpeed(double speed) {
    main->getStatus()->show("Info", pplay::tr("Speed") + ": " + mpv->setSpeed(speed));
}

bool Player::changeBacklight(int direction) {
    float light = pplay::Platform::backlight();
    if (light < 0) {
        return false;
    }
    light = std::max(0.0f, std::min(1.0f, std::round(light * 20 + (float) direction) / 20));
    pplay::Platform::setBacklight(light);
    main->getStatus()->show("Info", pplay::tr("Screen brightness") + ": " + std::to_string((int) std::lround(light * 100)) + "%");
    return true;
}

void Player::changeBrightness(double delta) {
    main->getStatus()->show("Info", pplay::tr("Brightness") + ": " + mpv->changeBrightness(delta));
}

void Player::updateInfo() {
    infoClock.restart();
    std::ostringstream out;
    out.setf(std::ios::fixed);
    auto bitrate = [](double bps) {
        std::ostringstream b;
        b.setf(std::ios::fixed);
        if (bps >= 1000000) {
            b.precision(1);
            b << bps / 1000000 << " Mb/s";
        } else {
            b.precision(0);
            b << bps / 1000 << " kb/s";
        }
        return b.str();
    };

    out << encoding::fix(file.name) << "\n";
    out << pplay::tr("State") << ": " << stateText() << "\n";
    if (isSavedCopy()) {
        out << pplay::tr("Source") << ": " << pplay::tr("Saved copy") << "\n";
    }
    std::string vcodec = mpv->getString("current-tracks/video/codec");
    if (!vcodec.empty() && hasVideo()) {
        out.precision(3);
        out << pplay::tr("Video") << ": " << vcodec << " " << mpv->getInt("video-params/w", 0) << "x"
            << mpv->getInt("video-params/h", 0);
        double fps = mpv->getDouble("container-fps", 0);
        if (fps > 0) {
            out << " " << fps << " fps";
        }
        std::string hwdec = mpv->getString("hwdec-current");
        out << ", hwdec: " << (hwdec.empty() ? "no" : hwdec);
        double vbit = mpv->getDouble("video-bitrate", 0);
        if (vbit > 0) {
            out << ", " << bitrate(vbit);
        }
        out << "\n    " << pplay::tr("Dropped frames") << ": " << mpv->getInt("frame-drop-count", 0) << " / "
            << mpv->getInt("decoder-frame-drop-count", 0) << ", " << pplay::tr("Render") << ": " << mpv->getOsdWidth()
            << "x" << mpv->getOsdHeight() << "\n";
        static const char *qualities[] = {"Best", "Balanced", "Fast"};
        // the current file's one (the setting: its start)
        out << "    " << pplay::tr("Video quality") << ": "
            << (isQualityAuto() ? pplay::tr("Auto") + " · " : "") << pplay::tr(qualities[getVideoQuality()]) << "\n";
    }
    std::string acodec = mpv->getString("current-tracks/audio/codec");
    if (!acodec.empty()) {
        out.precision(0);
        out << pplay::tr("Audio") << ": " << acodec << " " << mpv->getString("audio-params/channels") << " "
            << mpv->getInt("audio-params/samplerate", 0) / 1000.0 << " kHz -> "
            << mpv->getString("audio-out-params/channels");
        double abit = mpv->getDouble("audio-bitrate", 0);
        if (abit > 0) {
            out << ", " << bitrate(abit);
        }
        static const char *modes[] = {"Off", "Normalize", "Night mode"};
        int mode = std::max(0, std::min(2, main->getConfig()->getOption(OPT_AUDIO_NORMALIZE)->getInteger()));
        out << "\n    " << pplay::tr("Track") << ": " << trackInfo("audio") << "\n    " << pplay::tr("Volume") << ": "
            << (int) mpv->getDouble("volume", 0) << "%, " << pplay::tr("Normalization") << ": "
            << pplay::tr(modes[mode]) << "\n";
    }
    out << pplay::tr("Subtitles") << ": " << trackInfo("sub") << "\n";

    if (isP2PlayPlayback()) {
        const pplay::PlaybackStats stats = getNetworkPlaybackStats();
        if (stats.cacheDetailsAvailable) {
            auto formatBytes = [](int64_t value) {
                if (value < 0) return std::string("—");
                double amount = static_cast<double>(value);
                const char *units[] = {"B", "KiB", "MiB", "GiB", "TiB"};
                size_t unit = 0;
                while (amount >= 1024.0 && unit + 1 < sizeof(units) / sizeof(units[0])) {
                    amount /= 1024.0;
                    ++unit;
                }
                std::ostringstream formatted;
                formatted.precision(unit == 0 ? 0 : 1);
                formatted << amount << " " << units[unit];
                return formatted.str();
            };

            out << "\n" << pplay::tr("P2Play cache") << ": "
                << (stats.cacheActive ? pplay::tr("active") : pplay::tr("inactive"));
            if (!stats.cacheStorage.empty()) {
                out << ", " << (stats.cacheStorage == "ram" ? "RAM" :
                                stats.cacheStorage == "disk" ? pplay::tr("disk") : stats.cacheStorage);
            }
            out << "\n  " << pplay::tr("Filled") << ": "
                << formatBytes(stats.cacheFilledBytes) << " / "
                << formatBytes(stats.cacheCapacityBytes);
            if (stats.cacheCapacityBytes > 0 && stats.cacheFilledBytes >= 0) {
                out.precision(1);
                out << " (" << (100.0 * static_cast<double>(stats.cacheFilledBytes) /
                                static_cast<double>(stats.cacheCapacityBytes)) << "%)";
            }

            if (stats.cachePieceLength >= 0 || stats.cachePieceCount >= 0) {
                out << "\n  " << pplay::tr("Torrent pieces") << ": "
                    << (stats.cachePieceCount >= 0 ? std::to_string(stats.cachePieceCount) : "—")
                    << " × " << formatBytes(stats.cachePieceLength);
            }
            if (stats.globalCacheStatsAvailable) {
                out << "\n  " << pplay::tr("Global RAM cache") << ": "
                    << formatBytes(stats.globalCacheBytes) << " / "
                    << formatBytes(stats.globalCacheCapacityBytes)
                    << ", " << pplay::tr("pieces") << ": "
                    << (stats.globalCachePieces >= 0 ? std::to_string(stats.globalCachePieces) : "—")
                    << ", " << pplay::tr("evicted") << ": "
                    << (stats.globalCacheEvicted >= 0 ? std::to_string(stats.globalCacheEvicted) : "—");
            }
            out << "\n  " << pplay::tr("Stream readers") << ": " << stats.cacheReaders.size();
            for (const auto &reader : stats.cacheReaders) {
                out << "\n    ";
                if (!reader.id.empty()) out << reader.id << " ";
                if (reader.start >= 0 || reader.end >= 0) {
                    out << "[pieces " << (reader.start >= 0 ? std::to_string(reader.start) : "—")
                        << "–" << (reader.end >= 0 ? std::to_string(reader.end) : "—") << "]";
                } else {
                    out << "—";
                }
            }
        }
    }

    out.precision(1);
    // A failed/temporarily unavailable property read is not an empty cache.
    const double cacheDuration = mpv->getDouble("demuxer-cache-duration", -1);
    out << pplay::tr("Cache") << ": ";
    if (std::isfinite(cacheDuration) && cacheDuration >= 0.0) {
        out << cacheDuration << " s";
    } else {
        out << "—";
    }
    out << ", " << mpv->getCacheSpeed() / 1048576.0 << " MB/s, " << pplay::tr("Speed") << ": ";
    out.precision(2);
    out << mpv->getSpeed();
    info_text->setString(out.str());
}

std::string Player::stateText() {
    auto yes = [this](const char *name) { return mpv->getString(name) == "yes"; };
    if (mpv->isStopped() || yes("idle-active")) {
        return pplay::tr("Idle");
    }
    if (yes("eof-reached")) {
        return pplay::tr("Ended");
    }
    if (yes("seeking")) {
        return pplay::tr("Seeking");
    }
    if (yes("paused-for-cache")) {
        long percent = mpv->getInt("cache-buffering-state", -1);
        return pplay::tr("Buffering") + (percent >= 0 ? " " + std::to_string(percent) + "%" : "");
    }
    if (yes("pause")) {
        return pplay::tr("Paused");
    }
    // not paused, nothing played yet: opening, waiting for data
    if (yes("core-idle")) {
        return pplay::tr("Loading");
    }
    return pplay::tr("Playing");
}

std::string Player::trackInfo(const std::string &type) {
    const std::string prefix = "current-tracks/" + type + "/";
    long id = mpv->getInt((prefix + "id").c_str(), -1);
    if (id < 0) {
        return pplay::tr("Off");
    }
    std::string out = "#" + std::to_string(id);
    std::string lang = mpv->getString((prefix + "lang").c_str());
    std::string title = mpv->getString((prefix + "title").c_str());
    if (!lang.empty()) {
        out += " " + lang;
    }
    if (!title.empty()) {
        out += " \u00AB" + encoding::fix(title) + "\u00BB";
    }
    if (mpv->getString((prefix + "external").c_str()) == "yes") {
        out += " (" + pplay::tr("external") + ")";
    }
    return out;
}

bool Player::isInfoVisible() {
    return info_text->isVisible();
}

void Player::setInfoVisible(bool visible) {
    if (visible) updateInfo();
    info_text->setVisibility(visible ? Visibility::Visible : Visibility::Hidden);
}

void Player::resetBrightness() {
    double brightness = mpv->getDouble("brightness", 0);
    if (brightness != 0) {
        changeBrightness(-brightness);
    }
}

void Player::togglePause() {
    // MPV's automatic cache pause is buffering, not a user pause.
    bool paused = userPaused || (mpv->isPaused() && !mpv->isPausedForCache()) || mpv->isAtEnd();
    main->getStatus()->show("Info", paused ? "Resuming playback" : "Pausing playback");
    paused ? resume() : pause();
    osd->setPaused(!paused);
}
