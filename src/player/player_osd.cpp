//
// Created by cpasjuste on 12/12/18.
//

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "skin.h"
#include "main.h"
#include "utility.h"
#include "player_osd.h"
#include "subtitle_position.h"
#include "audio_view.h"
#include "round_rect.h"
#include "clip_rect.h"
#include "encodings.h"
#include "i18n.h"
#include "input_map.h"
#include "pointer_transform.h"
#include "pplay_config.h"
#include "format_rate.h"

using namespace c2d;

// seconds without a key: full (the setting) -> short look -> hidden (video)
#define OSD_FULL_TIME 4.0f
#define OSD_PEEK_TIME 3.0f

namespace {
    // hours: always (a long file, the same width all along)
    std::string clockText(double seconds, bool hours = false) {
        int s = std::max(0, (int) seconds);
        char text[32];
        if (s >= 3600 || hours) {
            snprintf(text, sizeof(text), "%d:%02d:%02d", s / 3600, s / 60 % 60, s % 60);
        } else {
            snprintf(text, sizeof(text), "%d:%02d", s / 60, s % 60);
        }
        return text;
    }

    std::string channels(long count) {
        switch (count) {
            case 1:
                return "mono";
            case 2:
                return "stereo";
            case 6:
                return "5.1";
            case 8:
                return "7.1";
            default:
                return count > 0 ? std::to_string(count) + "ch" : "";
        }
    }

    Color faded(const Color &color, float fade) {
        return {color.r, color.g, color.b, (uint8_t) std::lround(color.a * std::min(1.0f, std::max(0.0f, fade)))};
    }

    void fadeText(Text *text, const Color &color, float fade) {
        text->setFillColor(faded(color, fade));
        text->setOutlineColor(faded(Color(0, 0, 0, 120), fade));
    }

    const Color TEXT_DIM(160, 168, 178, 255);
    const char *const playbackModeIcons[] = {
            "pl_pause.png", "pl_next.png", "pl_loop_file.png", "pl_loop_directory.png", "pl_shuffle.png"};
    const char *const playbackModeNames[] = {
            "Pause at end", "Sequential", "Loop file", "Loop queue", "Shuffle"};
}

PlayerOSD::PlayerOSD(Main *m) : Rectangle(m->getSize()), main(m) {
    const Vector2f size = main->getSize();
    const float sc = main->getOsdScaling().y;

    scrim = new GradientRectangle({0, size.y - 260 * sc, size.x, 260 * sc});
    PlayerOSD::add(scrim);

    panel = new Rectangle(size);
    PlayerOSD::add(panel);

    // the title scrolls when too long
    titleClip = new pplay::ClipRect({0, 0, 10, static_cast<float>(std::round(40 * sc))});
    panel->add(titleClip);
    title = new Text("", main->getOsdFontSize(Main::FontSize::Bigger), main->getFont());
    title->setOutlineThickness(1);
    title->setOrigin(Origin::Left);
    titleClip->add(title);

    meta = new Text("", main->getOsdFontSize(Main::FontSize::Small), main->getFont());
    meta->setOutlineThickness(1);
    panel->add(meta);

    float line = std::max(2.0f, static_cast<float>(std::round(4 * sc)));
    track = new RectangleShape({10, line});
    panel->add(track);
    buffered = new RectangleShape({0, line});
    track->add(buffered);
    played = new RectangleShape({0, line});
    track->add(played);
    float knobSize = std::round(13 * sc);
    knob = new RoundRect({knobSize, knobSize});
    knob->setOrigin(Origin::Center);
    track->add(knob);

    elapsed = new Text("0:00", main->getOsdFontSize(Main::FontSize::Small), main->getFont());
    elapsed->setOrigin(Origin::Right);
    panel->add(elapsed);
    remaining = new Text("-0:00", main->getOsdFontSize(Main::FontSize::Small), main->getFont());
    remaining->setOrigin(Origin::Left);
    panel->add(remaining);

    for (int i = 0; i < 6; i++) {
        Chip chip{new RoundRect({10, static_cast<float>(std::round(22 * sc))}),
                  new Text("", main->getOsdFontSize(Main::FontSize::XS), main->getFont())};
        chip.text->setOrigin(Origin::Center);
        chip.back->add(chip.text);
        chip.back->setVisibility(Visibility::Hidden);
        panel->add(chip.back);
        chips.push_back(chip);
    }

    float focusSize = std::round(44 * sc);
    focus = new RoundRect({focusSize, focusSize});
    focus->setOrigin(Origin::Center);
    panel->add(focus);

    // the icons in the focus circle, made at their size (sharp); play / pause bigger
    auto addButton = [this, sc](const char *file, float size = 40.0f) {
        auto *button = new pplay::IconSprite();
        button->setIcon(file, std::round(size * sc));
        button->setOrigin(Origin::Center);
        panel->add(button);
        return button;
    };
    btn_pause = addButton("btn_pause.png", 48.0f);
    btn_play = addButton("btn_play.png", 48.0f);
    btn_play->setVisibility(Visibility::Hidden);
    buttons = {addButton("btn_prev.png"), addButton("btn_seek_backward.png"), btn_pause,
               addButton("btn_seek_forward.png"), addButton("btn_next.png"), addButton("btn_stop.png"),
               addButton("btn_frame_step.png"), addButton("pl_pause.png"), addButton("btn_playlist.png"),
               addButton("btn_settings.png")};

    next = new Text("", main->getOsdFontSize(Main::FontSize::Small), main->getFont());
    next->setOutlineThickness(1);
    panel->add(next);

    edge = new RectangleShape({0, size.y - std::max(2.0f, static_cast<float>(std::round(3 * sc))), 0, std::max(2.0f, static_cast<float>(std::round(3 * sc)))});
    PlayerOSD::add(edge);

    layout(false);
    applyFade();
}

void PlayerOSD::layout(bool audio) {
    const Vector2f size = main->getSize();
    const float sc = main->getOsdScaling().y;
    audioLayout = audio;
    laidOut = true;

    float buttonsY;
    float audioBottom = 0.0f;
    if (audio) {
        // Under the cover / visualizer zone, centered. The optional interface-size
        // multiplier must not push the controls and "Up next" below the screen.
        FloatRect zone = AudioView::zone();
        audioBottom = (zone.top + zone.height) * size.y;
        const float available = std::max(1.0f, size.y - audioBottom - 3 * sc);
        const float availableUnits = available / std::max(0.001f, sc);
        // Keep the actual controls and fonts at the requested UI scale. Only compress
        // their vertical spacing when the "Up next" row would otherwise leave the screen.
        // 0: compact layout; 1: the original, roomier audio layout.
        layoutScale = std::max(0.0f, std::min(1.0f, (availableUnits - 132.0f) / 105.0f));
        auto offset = [this](float compact, float roomy) {
            return (compact + (roomy - compact) * layoutScale) * main->getOsdScaling().y;
        };
        titleY = audioBottom + offset(20.0f, 38.0f);
        trackW = size.x * 0.47f;
        trackX = (size.x - trackW) / 2;
        trackY = audioBottom + offset(68.0f, 104.0f);
        buttonsY = audioBottom + offset(94.0f, 188.0f);
        titleMax = size.x * 0.8f;
        meta->setOrigin(Origin::Center);
        meta->setPosition(size.x / 2, audioBottom + offset(48.0f, 66.0f));
        peekOffset = 0;
        elapsed->setOrigin(Origin::Right);
        remaining->setOrigin(Origin::Left);
    } else {
        layoutScale = 1.0f;
        float margin = 54 * sc;
        buttonsY = size.y - 40 * sc;
        trackY = buttonsY - 38 * sc;
        // the title alone on its line, the media info under it, the chips right of that
        metaY = trackY - 26 * sc;
        titleY = metaY - 30 * sc;
        trackX = margin;
        trackW = size.x - 2 * margin;
        titleMax = size.x - 2 * margin;
        meta->setOrigin(Origin::Left);
        meta->setPosition(margin, metaY);
        peekOffset = 50 * sc;
        // the times at the panel edges (the title, the buttons)
        elapsed->setOrigin(Origin::Left);
        remaining->setOrigin(Origin::Right);
    }
    timePattern.clear();
    placeTrack();

    // transport, playback mode, playlist and settings
    float step = 52 * sc;
    std::vector<float> xs(buttons.size());
    // audio: no frame step
    buttons[(size_t) ButtonID::FrameStep]->setVisibility(audio ? Visibility::Hidden : Visibility::Visible);
    if (audio) {
        float width = step * (float) (buttons.size() - 2) + 24 * sc;
        float x = (size.x - width) / 2;
        for (size_t i = 0, n = 0; i < buttons.size(); i++) {
            xs[i] = x + step * (float) n + (i >= (size_t) ButtonID::PlaybackMode ? 24 * sc : 0);
            n += i == (size_t) ButtonID::FrameStep ? 0 : 1;
        }
    } else {
        float left = 54 * sc + 22 * sc, right = size.x - 54 * sc - 22 * sc;
        for (size_t i = 0; i < (size_t) ButtonID::PlaybackMode; i++) {
            xs[i] = left + step * (float) i;
        }
        xs[(size_t) ButtonID::PlaybackMode] = right - 2 * step;
        xs[(size_t) ButtonID::Playlist] = right - step;
        xs[(size_t) ButtonID::Settings] = right;
    }
    for (size_t i = 0; i < buttons.size(); i++) {
        buttons[i]->setPosition(std::round(xs[i]), std::round(buttonsY));
    }
    btn_play->setPosition(std::round(xs[(size_t) ButtonID::Pause]), std::round(buttonsY));
    // video: before the playlist; audio: under the buttons
    if (audio) {
        next->setOrigin(Origin::Center);
        next->setPosition(size.x / 2, audioBottom + (124.0f + 104.0f * layoutScale) * sc);
        next->setSizeMax(size.x * 0.6f, 0);
    } else {
        next->setOrigin(Origin::Right);
        next->setPosition(xs[(size_t) ButtonID::PlaybackMode] - 44 * sc, buttonsY);
        next->setSizeMax(xs[(size_t) ButtonID::PlaybackMode] - xs[(size_t) ButtonID::FrameStep] - 100 * sc, 0);
    }
    if (audio && index == (int) ButtonID::FrameStep) {
        index = (int) ButtonID::Stop;
    }
    focus->setPosition(focusX = xs[(size_t) index], buttonsY);
    textKey.clear();
}

// the bar between the times, their room from the duration (its digits): the same all along
void PlayerOSD::placeTrack() {
    const float sc = main->getOsdScaling().y;
    const float gap = std::round(14 * sc);
    auto widthOf = [this](const std::string &text) {
        std::string kept = elapsed->getString();
        elapsed->setString(text);
        float width = std::ceil(elapsed->getLocalBounds().width);
        elapsed->setString(kept);
        return width;
    };
    float left = widthOf(timePattern.empty() ? "0:00" : timePattern);
    float right = widthOf("-" + (timePattern.empty() ? "0:00" : timePattern));
    float x = trackX, w = trackW;
    if (audioLayout) {
        // the whole line centered: the bar moved by the difference of the times
        x = std::round(trackX + (left - right) / 2);
        elapsed->setPosition(x - gap, trackY);
        remaining->setPosition(x + w + gap, trackY);
    } else {
        x = trackX + left + gap;
        w = trackX + trackW - right - gap - x;
        elapsed->setPosition(trackX, trackY);
        remaining->setPosition(trackX + trackW, trackY);
    }
    track->setPosition(x, std::round(trackY - track->getSize().y / 2));
    track->setSize(std::round(w), track->getSize().y);
}

void PlayerOSD::copyStateFrom(const PlayerOSD &other) {
    state = other.state;
    index = other.index;
    shown = other.shown;
    full = other.full;
    lineShown = other.lineShown;
    volumeShown = other.volumeShown;
    audioLayout = other.audioLayout;
    layoutScale = other.layoutScale;
    focusX = other.focusX;
    laidOut = false;
    textKey.clear();
    clock.restart();
    frameClock.restart();
}

void PlayerOSD::expand(bool keepFocus) {
    if (state != State::Full && !keepFocus) {
        index = (int) ButtonID::Pause;
    }
    state = State::Full;
    textKey.clear();
    if (laidOut) updateChips();
    clock.restart();
}

void PlayerOSD::peek() {
    if (state != State::Full) {
        state = State::Peek;
    }
    textKey.clear();
    if (laidOut) updateChips();
    clock.restart();
}

void PlayerOSD::hide() {
    state = State::Hidden;
    clock.restart();
}

bool PlayerOSD::isShown() const {
    return state != State::Hidden;
}

void PlayerOSD::refreshNetworkStats() {
    if (state != State::Hidden && laidOut) updateChips();
}

void PlayerOSD::showVolume() {
    volumeShown = true;
    volumeClock.restart();
    updateChips();
}

void PlayerOSD::setPaused(bool paused) {
    const bool replay = main->getPlayer()->getMpv()->isAtEnd();
    const std::string icon = replay ? "btn_replay.png" : "btn_play.png";
    if (btn_play->getIcon() != icon) btn_play->setIcon(icon, std::round(48 * main->getOsdScaling().y));
    paused = paused || replay;
    btn_play->setVisibility(paused ? Visibility::Visible : Visibility::Hidden);
    btn_pause->setVisibility(paused ? Visibility::Hidden : Visibility::Visible);
}

void PlayerOSD::updateTexts() {
    Player *player = main->getPlayer();
    Mpv *mpv = player->getMpv();
    std::vector<std::string> parts;
    std::string name;

    if (audioLayout) {
        // "Artist — Title", else the player title (file name)
        std::string artist = encoding::fix(c2d::Utility::trim(mpv->getString("metadata/by-key/artist")));
        name = encoding::fix(c2d::Utility::trim(mpv->getString("metadata/by-key/title")));
        if (name.empty()) {
            name = encoding::fix(player->getTitle());
        }
        name = artist.empty() ? name : artist + " — " + name;
        std::string codec = c2d::Utility::toUpper(mpv->getString("audio-codec-name"));
        long rate = mpv->getInt("audio-params/samplerate", 0);
        long bitrate = mpv->getInt("audio-bitrate", 0);
        char text[32];
        if (!codec.empty()) {
            parts.push_back(codec);
        }
        if (rate > 0) {
            snprintf(text, sizeof(text), "%g kHz", (double) rate / 1000);
            parts.emplace_back(text);
        }
        if (!channels(mpv->getInt("audio-params/channel-count", 0)).empty()) {
            parts.push_back(channels(mpv->getInt("audio-params/channel-count", 0)));
        }
        if (bitrate > 0) {
            parts.push_back(std::to_string(bitrate / 1000) + " kb/s");
        }
    } else {
        // the title tag (not a blank one), else the player title (file name, playlist entry)
        name = encoding::fix(c2d::Utility::trim(mpv->getString("metadata/by-key/title")));
        if (name.empty()) {
            name = encoding::fix(player->getTitle());
        }
        long height = mpv->getInt("video-params/h", 0);
        // (mpv has no "video-codec-name")
        std::string codec = c2d::Utility::toUpper(mpv->getString("current-tracks/video/codec"));
        if (!codec.empty()) {
            parts.push_back(codec);
        }
        if (height > 0) {
            parts.push_back(std::to_string(height) + "p");
        }
        std::string audio = c2d::Utility::toUpper(mpv->getString("audio-codec-name"));
        std::string layout = channels(mpv->getInt("audio-params/channel-count", 0));
        if (!audio.empty()) {
            parts.push_back(audio + (layout.empty() ? "" : " " + layout));
        }
    }
    long duration = mpv->getDuration();
    if (duration > 0) {
        parts.push_back(clockText((double) duration));
    }
    std::string line;
    for (auto &part: parts) {
        line += (line.empty() ? "" : " · ") + part;
    }
    if (name != titleShown) {
        titleShown = name;
        title->setString(name);
        titleClock.restart();
    }
    meta->setString(line);
    std::string following = player->nextTitle();
    next->setString(following.empty() ? "" : pplay::tr("Up next") + ": " + encoding::fix(following));
    placeTitle();
}

void PlayerOSD::placeTitle() {
    const float sc = main->getOsdScaling().y;
    FloatRect bounds = title->getLocalBounds();
    float width = std::min(bounds.width, titleMax);
    // Keep equal room for the text outline and glyph antialiasing on both sides.
    float padding = std::ceil(2.0f * sc);
    float clipWidth = width + 2 * padding;
    if (titleClip->getSize().x != clipWidth) {
        titleClip->setSize(clipWidth, titleClip->getSize().y);
    }
    float x = 54 * sc - padding;
    if (audioLayout) {
        FloatRect zone = AudioView::zone();
        float center = (zone.left + zone.width / 2) * main->getSize().x;
        x = center - clipWidth / 2;
    }
    titleClip->setPosition(std::round(x), std::round(titleY - titleClip->getSize().y / 2));
}

void PlayerOSD::scrollTitle() {
    // too long: a pause, to the end, a pause, back to the start
    const float sc = main->getOsdScaling().y;
    FloatRect bounds = title->getLocalBounds();
    float padding = std::ceil(2.0f * sc);
    float contentWidth = titleClip->getSize().x - 2 * padding;
    float overflow = bounds.width - contentWidth;
    float offset = 0;
    if (overflow > 0) {
        float speed = 60 * sc, wait = 2;
        float moved = (titleClock.getElapsedTime().asSeconds() - wait) * speed;
        if (moved > overflow + wait * speed) {
            titleClock.restart();
            moved = 0;
        }
        offset = std::min(overflow, std::max(0.0f, moved));
    }
    // Text::Origin::Left includes a negative outline origin; compensate it and the glyph bearing.
    float inset = padding - title->getOutlineThickness() - bounds.left;
    title->setPosition(inset - std::round(offset), titleClip->getSize().y / 2);
}

void PlayerOSD::updateChips() {
    Player *player = main->getPlayer();
    Mpv *mpv = player->getMpv();
    PPLAYConfig *config = main->getConfig();
    // by priority: the normalization only if there is room left
    std::vector<std::string> labels;
    if (player->isSavedCopy()) {
        labels.push_back(pplay::tr("Saved copy"));
    }
    if (player->hasNetworkPlaybackStats()) {
        const pplay::PlaybackStats stats = player->getNetworkPlaybackStats();
        const std::string seeds = stats.connectedSeeders >= 0
            ? std::to_string(stats.connectedSeeders) : "—";
        const std::string download = stats.downloadBytesPerSecond >= 0
            ? pplay::RateFormat::bytesPerSecond(stats.downloadBytesPerSecond) : "—";
        labels.push_back(pplay::tr("Seeds") + " " + seeds + " · ↓ " + download);
#ifdef PPLAY_ENABLE_P2PLAY
        if (!player->isP2PlayPlayback() && stats.cacheFilledBytes >= 0 && stats.cacheCapacityBytes > 0) {
#else
        if (stats.cacheFilledBytes >= 0 && stats.cacheCapacityBytes > 0) {
#endif
            const int percent = std::max(0, std::min(100, static_cast<int>(
                std::lround(100.0 * static_cast<double>(stats.cacheFilledBytes) /
                            static_cast<double>(stats.cacheCapacityBytes)))));
            labels.push_back(pplay::tr("Cache") + " " + std::to_string(percent) + "%");
        }
    }
    double speed = mpv->getSpeed();
    if (speed > 0 && std::fabs(speed - 1.0) > 0.001) {
        char text[16];
        snprintf(text, sizeof(text), "%.2fx", speed);
        labels.emplace_back(text);
    }
    long volume = mpv->getInt("volume", 100);
    volumeShown &= volumeClock.getElapsedTime().asSeconds() < OSD_FULL_TIME;
    if (volume != 100 || volumeShown) {
        labels.push_back(pplay::tr("Volume") + " " + std::to_string(volume) + "%");
    }
    int mode = config->getOption(OPT_PLAYBACK_MODE)->getInteger();
    if (mode >= 2 && mode <= 4) {
        labels.push_back(pplay::tr(mode == 2 ? "Loop file" : mode == 3 ? "Loop queue" : "Shuffle"));
    }
    int normalize = config->getOption(OPT_AUDIO_NORMALIZE)->getInteger();
    if (normalize == 1 || normalize == 2) {
        labels.push_back(pplay::tr(normalize == 1 ? "Normalize" : "Night mode"));
    }

    const Vector2f size = main->getSize();
    const float sc = main->getOsdScaling().y;
    float pad = 12 * sc, gap = 8 * sc;
    // video: right of the media info; audio: the bar width
    float room = audioLayout ? track->getSize().x
                             : size.x - 54 * sc - (meta->getPosition().x + meta->getLocalBounds().width + 32 * sc);
    std::vector<size_t> used;
    float width = 0;
    for (size_t i = 0; i < labels.size() && used.size() < chips.size(); i++) {
        Chip &chip = chips[used.size()];
        chip.text->setString(labels[i]);
        float w = std::round(chip.text->getLocalBounds().width + 2 * pad);
        float needed = width + (used.empty() ? 0 : gap) + w;
        if (needed > room) {
            continue;
        }
        chip.back->setSize(w, chip.back->getSize().y);
        chip.text->setPosition(w / 2, chip.back->getSize().y / 2);
        width = needed;
        used.push_back(i);
    }
    float x = audioLayout ? (size.x - width) / 2 : size.x - 54 * sc - width;
    float y = audioLayout ? track->getPosition().y + (12.0f + 20.0f * layoutScale) * sc : metaY;
    // The chips are optional metadata. Hide them when the compact layout has no
    // vertical lane between the progress line and the enlarged transport buttons.
    const bool showAudioChips = !audioLayout || layoutScale >= 0.45f;
    for (size_t i = 0; i < chips.size(); i++) {
        bool shown = i < used.size() && showAudioChips;
        chips[i].back->setVisibility(shown ? Visibility::Visible : Visibility::Hidden);
        if (shown) {
            chips[i].back->setOrigin(Origin::Left);
            chips[i].back->setPosition(x, y);
            x += chips[i].back->getSize().x + gap;
        }
    }
}

void PlayerOSD::updatePlaybackMode() {
    int mode = std::max(0, std::min(4, main->getConfig()->getOption(OPT_PLAYBACK_MODE)->getInteger()));
    if (mode == playbackModeShown) {
        return;
    }
    buttons[(size_t) ButtonID::PlaybackMode]->setIcon(playbackModeIcons[mode],
                                                       std::round(40 * main->getOsdScaling().y));
    playbackModeShown = mode;
}

void PlayerOSD::updateProgress() {
    Player *player = main->getPlayer();
    Mpv *mpv = player->getMpv();
    // seeking: where it goes (the stream may lag behind)
    double position = player->isScrubbing() ? player->getScrubTarget() : std::max(0.0, mpv->getTime());
    double duration = (double) mpv->getDuration();
    // the times room: from the duration digits
    bool hours = duration >= 3600;
    std::string pattern = clockText(duration > 0 ? duration : 0, hours);
    for (auto &c: pattern) {
        c = c >= '0' && c <= '9' ? '0' : c;
    }
    if (pattern != timePattern) {
        timePattern = pattern;
        placeTrack();
    }
    float width = track->getSize().x;
    float done = duration > 0 ? (float) std::min(1.0, position / duration) : 0;
    // the read ahead end: asked a few times a second (its own time, not the position plus a
    // length: the two changed apart, the line shook)
    if (cacheClock.getElapsedTime().asSeconds() >= 0.25f) {
        cacheClock.restart();
        double end = 0;
        bool eof = false;
        cacheEnd = mpv->getCacheEnd(&end, &eof) ? (eof ? duration : end) : -1;
    }
    float cache = 0;
    if (duration > 0 && cacheEnd > 0) {
        cache = (float) std::min(1.0, std::max(position, cacheEnd) / duration);
    }
    played->setSize(std::round(done * width), played->getSize().y);
    buffered->setSize(std::round(cache * width), buffered->getSize().y);
    knob->setPosition(std::round(done * width), track->getSize().y / 2);
    elapsed->setString(clockText(position, hours));
    double speed = std::max(0.01, mpv->getSpeed());
    remaining->setString("-" + clockText(std::max(0.0, (duration - position) / speed), hours));
    // full screen: 3 px; minimized (a quarter): taller here, 2 px on the screen
    float sc = main->getOsdScaling().y;
    float minimized = std::max(0.0f, std::min(1.0f, (1 - main->getPlayer()->getScale().x) / 0.75f));
    float height = std::max(2.0f, static_cast<float>(std::round(3 * sc + minimized * 5 * sc)));
    edge->setPosition(0, getSize().y - height);
    edge->setSize(std::round(done * main->getSize().x), height);
}

void PlayerOSD::applyFade() {
    float base = shown, extra = shown * full;
    float sc = main->getOsdScaling().y;
    panel->setPosition(0, (1 - full) * peekOffset + (1 - shown) * 12 * sc);

    scrim->setVisibility(audioLayout || base <= 0 ? Visibility::Hidden : Visibility::Visible);
    // Up: the first color at the bottom
    scrim->setColor(faded(Color(5, 7, 10, 245), base * (0.7f + 0.3f * full)), Color(5, 7, 10, 0), GradientRectangle::Up);

    fadeText(title, COLOR_FONT, base);
    fadeText(meta, TEXT_DIM, base);
    fadeText(elapsed, TEXT_DIM, base);
    fadeText(remaining, TEXT_DIM, base);
    track->setFillColor(faded(Color(255, 255, 255, 40), base));
    buffered->setFillColor(faded(Color(255, 255, 255, 50), base));
    played->setFillColor(faded(COLOR_ACCENT, base));
    knob->setFillColor(faded(COLOR_WHITE, base));

    Color chipColor = COLOR_ACCENT;
    chipColor.a = 90;
    for (auto &chip: chips) {
        chip.back->setFillColor(faded(chipColor, extra));
        chip.text->setFillColor(faded(COLOR_FONT, extra));
    }
    focus->setFillColor(faded(COLOR_WHITE, extra));
    fadeText(next, TEXT_DIM, extra);
    for (size_t i = 0; i < buttons.size(); i++) {
        bool focused = (int) i == index;
        buttons[i]->setFillColor(faded(focused ? Color(16, 18, 22, 255) : COLOR_FONT, extra));
    }
    btn_play->setFillColor(faded(index == (int) ButtonID::Pause ? Color(16, 18, 22, 255) : COLOR_FONT, extra));

    // hidden video: a thin progress line left
    edge->setFillColor(faded(COLOR_ACCENT, audioLayout || !lineShown ? 0 : (1 - shown) * 0.8f));
}

void PlayerOSD::onUpdate() {
    Player *player = main->getPlayer();
    Mpv *mpv = player->getMpv();
    float dt = std::min(0.1f, frameClock.restart().asSeconds());

    bool loading = player->isLoading();
    bool audio = player->getAudioScreen() != Player::AudioScreen::None || (loading && player->guessesAudio());
    // shown from the file opening (its kind by the extension until it plays)
    bool ready = !mpv->isStopped() && (audio || loading || player->isPlaybackStarted());
    bool active = player->isFullscreen() && ready;
    lineShown = ready && main->getConfig()->getOption(OPT_PROGRESS_LINE)->getInteger() != 0;
    if (!laidOut || audio != audioLayout) {
        layout(audio);
    }
    updatePlaybackMode();

    // 0: hidden by Back only
    int fullTime = main->getConfig()->getOption(OPT_OSD_HIDE_TIME)->getInteger();
    if (!ready || loading) {
        // (re)loading: keep the state, its timer counted from the file start
        clock.restart();
    } else if (!mpv->isPaused()) {
        float elapsedTime = clock.getElapsedTime().asSeconds();
        if (state == State::Full && fullTime > 0 && elapsedTime >= (float) fullTime) {
            state = State::Peek;
            clock.restart();
        } else if (state == State::Peek && !audio && elapsedTime >= OSD_PEEK_TIME) {
            state = State::Hidden;
        }
    }
    if (audio && state == State::Hidden) {
        state = State::Peek;
    }

    float shownTarget = active && state != State::Hidden ? 1.0f : 0.0f;
    float fullTarget = state == State::Full ? 1.0f : 0.0f;
    float k = std::min(1.0f, dt * 10);
    shown += (shownTarget - shown) * k;
    full += (fullTarget - full) * k;
    if (std::fabs(shown - shownTarget) < 0.01f) shown = shownTarget;
    if (std::fabs(full - fullTarget) < 0.01f) full = fullTarget;
    // ASS subtitles keep their script-defined position. Plain subtitles use a
    // pixel offset from the bottom; the OSD adds only the portion that overlaps them.
    if (mpv->isAssSubtitle()) {
        mpv->setSubPos(100.0);
    } else {
        const float screenHeight = main->getSize().y;
        const float offsetFromBottom =
            static_cast<float>(main->getConfig()->getOption(OPT_SUB_POSITION)->getInteger());
        float osdTop = screenHeight;
        float osdVisibility = 0.0f;
        if (!audioLayout && player->isFullscreen() && shown > 0.0f) {
            const float sc = main->getOsdScaling().y;
            osdTop = titleY - titleClip->getSize().y / 2.0f +
                     (1.0f - full) * peekOffset + (1.0f - shown) * 12.0f * sc;
            osdVisibility = shown;
        }
        mpv->setSubPos(pplay::SubtitlePosition::fromBottomPixels(
            offsetFromBottom, osdTop, osdVisibility, screenHeight));
    }
    focusX += (buttons[(size_t) index]->getPosition().x - focusX) * std::min(1.0f, dt * 16);
    focus->setPosition(focusX, buttons[(size_t) index]->getPosition().y);

    // the status bar with the full panel
    if (player->isFullscreen()) {
        bool bar = active && state == State::Full;
        if (main->getStatusBar()->isVisible() != bar) {
            main->getStatusBar()->setVisibility(bar ? Visibility::Visible : Visibility::Hidden, true);
        }
    }

    if (active) {
        if (player->getTitle() != textKey || textClock.getElapsedTime().asSeconds() >= 1) {
            textKey = player->getTitle();
            textClock.restart();
            updateTexts();
            updateChips();
        }
        scrollTitle();
    }
    // the line on the minimized player too
    if (ready) {
        updateProgress();
        // paused elsewhere (a restored session, a frame step, a menu)
        bool paused = mpv->isPaused();
        if ((paused || mpv->isAtEnd()) != btn_play->isVisible()
            || (btn_play->getIcon() == "btn_replay.png") != mpv->isAtEnd()) {
            setPaused(paused);
        }
    }
    applyFade();
    Rectangle::onUpdate();
}

bool PlayerOSD::onInput(c2d::Input::Player *players) {
    Player *player = main->getPlayer();
    Mpv *mpv = player->getMpv();
    // Main routes all visible menus before the player. A hidden menu therefore never
    // prevents the OSD from receiving input, and no manually maintained menu list is needed.
    if (state != State::Full) {
        return false;
    }

    unsigned int keys = players[0].buttons;
    const auto osdPointer = pplay::PointerTransform::fromParent(players[0].touch)
                                    .child(*player).child(*this);
    pplay::Utility::log(pplay::Utility::LogLevel::Debug,
                        "PlayerOSD::onInput keys=" + pplay::Utility::getKeysString(keys));
    if (keys & Input::Touch) {
        Vector2f position = players[0].touch;
        if (!pointerDown) {
            pointerDown = true;
            pointerStart = position;
            pointerLongPress = false;
            pointerHoldClock.restart();
            pointerSeekClock.restart();
            auto trackPointer = track != nullptr ? osdPointer.child(*track) : osdPointer;
            FloatRect trackBounds = track != nullptr ? track->getLocalBounds() : FloatRect();
            float touchPad = 20 * main->getOsdScaling().y;
            trackBounds.top -= touchPad;
            trackBounds.height += touchPad * 2;
            pointerSeeking = track != nullptr && trackPointer.contains(trackBounds);
        } else if (!pointerSeeking) {
            float dx = position.x - pointerStart.x;
            float dy = position.y - pointerStart.y;
            const float threshold = 28 * main->getOsdScaling().x;
            if (std::fabs(dx) < threshold && std::fabs(dy) < threshold
                && !pplay::PointerTransform::fromParent(pointerStart).child(*player).child(*this).child(*scrim).contains(*scrim)
                && pointerHoldClock.getElapsedTime().asSeconds() >= 0.45f
                && (pointerStart.x < main->getSize().x / 3
                    || pointerStart.x > main->getSize().x * 2 / 3)) {
                // Hold on the left or right side: start seeking; repeated calls accelerate
                // through Player::scrub() using its existing hold-time curve.
                int direction = pointerStart.x < main->getSize().x / 2 ? -1 : 1;
                if (!pointerLongPress || pointerSeekClock.getElapsedTime().asSeconds() >= 0.18f) {
                    player->scrub(direction);
                    pointerSeekClock.restart();
                }
                pointerLongPress = true;
            }
        }
        return true;
    }

    if (keys & pplay::InputMap::PointerUp) {
        Vector2f position = players[0].touch;
        const bool wasDown = pointerDown;
        const bool wasSeeking = pointerSeeking;
        const bool wasLongPress = pointerLongPress;
        pointerDown = false;
        pointerSeeking = false;
        pointerLongPress = false;
        if (!wasDown) {
            return true;
        }
        auto trackPointer = track != nullptr ? osdPointer.child(*track) : osdPointer;
        Vector2f trackLocal = trackPointer.localPosition();
        FloatRect bounds = track != nullptr ? track->getLocalBounds() : FloatRect();
        float touchPad = 20 * main->getOsdScaling().y;
        bounds.top -= touchPad;
        bounds.height += touchPad * 2;
        if (wasSeeking && track != nullptr && trackPointer.contains(bounds)) {
            if (track->getSize().x > 0) {
                double duration = (double) mpv->getDuration();
                float part = std::max(0.0f, std::min(1.0f, trackLocal.x / track->getSize().x));
                if (duration > 0) {
                    mpv->seekTo(part * duration, true);
                    clock.restart();
                }
            }
            return true;
        }

        if (wasLongPress) {
            return true;
        }

        // A downward swipe minimizes the player. The reverse gesture from a left edge
        // opens the app menu; a horizontal swipe elsewhere goes to the previous/next file.
        if (pointerStart.y <= main->getSize().y * 0.4f
            && position.y - pointerStart.y >= 80 * main->getOsdScaling().y) {
            player->setFullscreen(false);
            return true;
        }
        float dx = position.x - pointerStart.x;
        float dy = position.y - pointerStart.y;
        if (std::fabs(dx) >= 100 * main->getOsdScaling().x && std::fabs(dy) < 70 * main->getOsdScaling().y) {
            player->playSibling(dx < 0 ? 1 : -1);
            return true;
        }

        // The visible play/pause glyph differs from the permanent button entry.
        if (btn_play->isVisible() && osdPointer.child(*btn_play).contains(*btn_play)) {
            index = (int) ButtonID::Pause;
            keys = Input::A;
        } else {
            int hit = -1;
            for (size_t i = 0; i < buttons.size(); i++) {
                if ((int) i == (int) ButtonID::Pause && btn_play->isVisible()) {
                    continue;
                }
                if (buttons[i]->isVisible() && osdPointer.child(*buttons[i]).contains(*buttons[i])) {
                    hit = (int) i;
                    break;
                }
            }
            if (hit < 0) {
                // A tap on the video while the OSD is open pauses/resumes. Taps on the
                // OSD's lower scrim are intentionally inert.
                if (!osdPointer.child(*scrim).contains(*scrim)) {
                    player->togglePause();
                    clock.restart();
                }
                return true;
            }
            index = hit;
            keys = Input::A;
        }
    }

    if (!keys) {
        return true;
    }

    if (keys & Input::B) {
        hide();
    } else if (keys & Input::X) {
        hide();
        main->getMenuVideo()->setVisibility(Visibility::Visible, true);
    } else if (keys & (Input::Left | Input::Right)) {
        int dir = (keys & Input::Right) ? 1 : -1;
        int count = (int) buttons.size();
        // held: up to the last button
        int to = index + dir;
        if (audioLayout && to == (int) ButtonID::FrameStep) {
            to += dir;
        }
        if (!pplay::InputMap::isRepeat() || (to >= 0 && to < count)) {
            index = (to + count) % count;
        }
        clock.restart();
    } else if (keys & Input::A) {
        switch ((ButtonID) index) {
            case ButtonID::Pause: {
                bool pause = !mpv->isPaused() && !mpv->isAtEnd();
                setPaused(pause);
                main->getStatus()->show("Info", pause ? "Pausing playback" : "Resuming playback");
                pause ? player->pause() : player->resume();
                break;
            }
            case ButtonID::FrameStep:
                // one frame on, paused there
                mpv_command_string(mpv->getHandle(), "frame-step");
                mpv->refresh();
                setPaused(true);
                break;
            case ButtonID::SeekForward:
            case ButtonID::SeekBackward:
                // held: faster
                player->scrub((ButtonID) index == ButtonID::SeekForward ? 1 : -1);
                break;
            case ButtonID::Previous:
            case ButtonID::Next:
                peek();
                player->playSibling((ButtonID) index == ButtonID::Next ? 1 : -1);
                break;
            case ButtonID::Playlist:
                // the current playlist at once
                if (player->getMenuPlaylist() != nullptr) {
                    hide();
                    player->getMenuPlaylist()->fromOsd = true;
                    player->getMenuPlaylist()->setVisibility(Visibility::Visible, true);
                } else {
                    main->getStatus()->show("Info", "Playlist is empty");
                }
                break;
            case ButtonID::PlaybackMode: {
                auto *option = main->getConfig()->getOption(OPT_PLAYBACK_MODE);
                option->setType(c2d::config::Option::Type::Integer);
                int mode = std::max(0, std::min(4, option->getInteger()));
                mode = (mode + 1) % 5;
                option->setInteger(mode);
                main->getConfig()->save();
                main->getStatus()->show("Info", pplay::tr(playbackModeNames[mode]));
                updatePlaybackMode();
                break;
            }
            case ButtonID::Settings:
                hide();
                main->getMenuVideo()->setVisibility(Visibility::Visible, true);
                break;
            case ButtonID::Stop:
                hide();
                main->getStatus()->show("Info", "Stopping playback");
                player->stop();
                break;
        }
        clock.restart();
    }

    return true;
}

void PlayerOSD::reset() {
    // the buttons shown: the focus kept (files switched from them)
    if (state != State::Full) {
        index = (int) ButtonID::Pause;
    }
    setPaused(false);
    clock.restart();
}
