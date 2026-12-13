//
// Created by cpasjuste on 03/12/18.
//

#include <cmath>
#include <cstdio>

#include "cross2d/c2d.h"
#include "main.h"
#include "filer_item.h"
#include "playlists.h"
#include "folder_marks.h"
#include "utility.h"
#include "torrserve.h"
#include "encodings.h"
#include "i18n.h"
#include "filer.h"
#include "clip_rect.h"
#include "round_rect.h"
#include "skin.h"
#include "external_tracks.h"
#include "saved.h"
#ifdef PPLAY_ENABLE_P2PLAY
#include "p2play.h"
#endif

using namespace c2d;

std::string FilerItem::iconOf(const MediaFile &file) {
    // opened as directories
    if (pplay::Playlists::isPlaylist(file.path)) {
        return "playlist.png";
    }
#ifdef PPLAY_ENABLE_P2PLAY
    if (file.type == Io::Type::Directory) {
        const std::string serviceIcon = pplay::P2Play::directoryIcon(file.path);
        if (!serviceIcon.empty()) return serviceIcon;
    }
    if (pplay::P2Play::isServiceEntry(file.path)) {
        const std::string serviceIcon = pplay::P2Play::directoryIcon(file.path);
        return serviceIcon.empty() ? "p2play_lists.png" : serviceIcon;
    }
#endif
    if (file.type == Io::Type::Directory) {
        return "file_folder.png";
    }
    if (pplay::ExternalTracks::isAudio(file.name)) {
        return "file_audio.png";
    }
    if (pplay::ExternalTracks::isSubtitle(file.name)) {
        return "subtitles.png";
    }
    if (Utility::endsWith(file.name, ".m3u", false) || Utility::endsWith(file.name, ".m3u8", false)) {
        return "playlist.png";
    }
    return pplay::Utility::isMedia(file) ? "file_video.png" : "file_other.png";
}

FilerItem::FilerItem(Main *m, const c2d::FloatRect &rect, const MediaFile &f) : Rectangle(rect) {

    main = m;
    file = f;

    textTitle = new Text(file.name.empty() ? "AjIilp" : file.name, main->getFontSize(Main::FontSize::Bigger),
                         main->getFont());
    textTitle->setOrigin(Origin::Left);

    iconSize = std::round(FilerItem::getSize().y * 0.7f);
    icon = new pplay::IconSprite();
    icon->setOrigin(Origin::Left);
    icon->setPosition(std::round(16 * main->getScaling().x), std::round(FilerItem::getSize().y / 2));
    icon->setVisibility(Visibility::Hidden);
    FilerItem::add(icon);

#ifdef PPLAY_ENABLE_P2PLAY
    // A small active-session dot sits partly over the folder's upper-right corner.
    const float activeDotSize = std::max(5.0f, static_cast<float>(std::round(7.0f * main->getScaling().y)));
    activeDot = new RoundRect({activeDotSize, activeDotSize});
    activeDot->setOrigin(Origin::Center);
    activeDot->setFillColor(Color(40, 184, 108, 255));
    activeDot->setOutlineThickness(0);
    activeDot->setOutlineColor(Color::Transparent);
    activeDot->setVisibility(Visibility::Hidden);
    activeDot->setPosition(
            std::round(16 * main->getScaling().x + iconSize - activeDotSize * 0.22f),
            std::round(FilerItem::getSize().y / 2 - iconSize / 2 + activeDotSize * 0.22f));
    FilerItem::add(activeDot);
#endif

    savedMark = new pplay::IconSprite();
    savedMark->setOrigin(Origin::Right);
    savedMark->setVisibility(Visibility::Hidden);
    FilerItem::add(savedMark);

    // clipped on pixels (not characters), the end faded
    textX = 16 * main->getScaling().x + iconSize + 12 * main->getScaling().x;
    // the scrollbar on the right
    textWidth = FilerItem::getSize().x - textX - 24 * main->getScaling().x;
    info = new Text("", main->getFontSize(Main::FontSize::Small), main->getFont());
    info->setOrigin(Origin::Right);
    info->setPosition(textX + textWidth, FilerItem::getSize().y / 2);
    info->setFillColor(Color(140, 148, 158, 255));
    FilerItem::add(info);
    sizeInfo = new Text("", main->getFontSize(Main::FontSize::Small), main->getFont());
    sizeInfo->setOrigin(Origin::Right);
    sizeInfo->setPosition(textX + textWidth, FilerItem::getSize().y / 2);
    sizeInfo->setFillColor(Color(140, 148, 158, 255));
    FilerItem::add(sizeInfo);
    check = new Text("", main->getFontSize(Main::FontSize::Small), main->getFont());
    check->setOrigin(Origin::Right);
    // both kept: a second mark overlapping, as in the messengers
    check2 = new Text("✓", main->getFontSize(Main::FontSize::Small), main->getFont());
    check2->setOrigin(Origin::Right);
    FilerItem::add(check2);
    FilerItem::add(check);
    clip = new pplay::ClipRect({textX, 0, textWidth, FilerItem::getSize().y});
    textTitle->setPosition(0, FilerItem::getSize().y / 2);
    clip->add(textTitle);
    FilerItem::add(clip);
    // The gradient covers one extra pixel beyond the text clip so its opaque
    // tail cannot leave the final glyph pixel visible at a fractional edge.
    const float fadeBleed = 1.0f;
    float fadeWidth = 48 * main->getScaling().x;
    fade = new pplay::FadeEdge({textX + textWidth - fadeWidth, 0,
                                fadeWidth + fadeBleed, FilerItem::getSize().y});
    fade->setBackground(COLOR_SURFACE);
    fade->setVisibility(Visibility::Hidden);
    FilerItem::add(fade);

    float line = std::max(2.0f, static_cast<float>(std::round(3 * main->getScaling().y)));
    // right under the name, as long as the row up to the time; inside the row (its highlight)
    float lineY = std::round(FilerItem::getSize().y / 2 + (float) textTitle->getCharacterSize() * 0.55f);
    lineY = std::min(lineY, static_cast<float>(std::floor(FilerItem::getSize().y - line)));
    // the watched part only (no track under it)
    watchedWidth = textWidth;
    watchedTrack = new RectangleShape({textX, lineY, textWidth, line});
    watchedTrack->setVisibility(Visibility::Hidden);
    FilerItem::add(watchedTrack);
}

void FilerItem::setIcon(const std::string &name) {
    if (name.empty()) {
        icon->setVisibility(Visibility::Hidden);
        return;
    }
    if (!icon->setIcon(name, iconSize)) {
        icon->setVisibility(Visibility::Hidden);
        return;
    }
    icon->setVisibility(Visibility::Visible);
}

void FilerItem::setColor(const c2d::Color &color) {
    uint8_t alpha = textTitle->getAlpha();
    textTitle->setFillColor(color);
    textTitle->setAlpha(alpha);
    // the icons quieter than the names, the accent for the playing file only
    bool playing = isPlaying();
    Color iconColor = playing ? COLOR_ACCENT : color == COLOR_FONT ? Color(140, 148, 158, 255) : color;
    icon->setFillColor(iconColor);
    icon->setAlpha(alpha);
}

void FilerItem::setFile(const MediaFile &f) {

    this->file = f;
#ifdef PPLAY_ENABLE_P2PLAY
    auto *networkIo = pplay::Io::get();
    const bool p2playLibraryFile = file.type == Io::Type::File && networkIo != nullptr &&
        networkIo->getDeviceType(file.path) == pplay::Io::DeviceType::P2Play &&
        pplay::P2Play::isLibraryFilePath(file.path);
    streamUrl = file.type == Io::Type::File
        ? (p2playLibraryFile ? networkIo->streamUrl(file.path) : pplay::TorrServe::toStreamUrl(file.path))
        : std::string();
    p2playProgressAvailable = p2playProgressViewed = false;
    p2playProgressPosition = p2playProgressDuration = 0;
    if (p2playLibraryFile) {
        pplay::P2Play::requestTorrentFileProgress(file.path, networkIo->networkTimeout(file.path));
        p2playProgressGeneration = pplay::P2Play::torrentFileProgressGeneration();
        pplay::P2Play::PlaybackProgress progress;
        if (pplay::P2Play::cachedTorrentFileProgress(file.path, &progress)) {
            p2playProgressAvailable = true; p2playProgressViewed = progress.viewed;
            p2playProgressPosition = progress.position; p2playProgressDuration = progress.duration;
        }
    } else {
        p2playProgressGeneration = pplay::P2Play::torrentFileProgressGeneration();
    }
    p2playProgressClock.restart();
#else
    streamUrl = file.type == Io::Type::File ? pplay::TorrServe::toStreamUrl(file.path) : std::string();
#endif
    playKey = file.type == Io::Type::File && !file.path.empty() ? Player::keyOf(file.path) : std::string();
    viewedGeneration = pplay::TorrServe::viewedGeneration();
    savedGeneration = pplay::Saved::generation();
#ifdef PPLAY_ENABLE_P2PLAY
    activeCheckClock.restart();
    activeLibraryGeneration = pplay::P2Play::libraryActivityGeneration(file.path);
    activeDot->setVisibility(file.type == Io::Type::Directory && file.name != ".." &&
                             pplay::P2Play::isActiveLibraryTorrentDirectory(file.path)
                                     ? Visibility::Visible : Visibility::Hidden);
#endif
    pplay::Utility::log(pplay::Utility::LogLevel::Debug, "FilerItem::setFile name=" + file.name + " path=" + file.path
                                                                 + " type=" + std::to_string((int) file.type));

    if (Filer::isPlaceholder(file)) {
        savedMark->setVisibility(Visibility::Hidden);
        textTitle->setString(pplay::tr("<Empty>"));
        info->setString("");
        sizeInfo->setString("");
        check->setString("");
        check2->setVisibility(Visibility::Hidden);
        fade->setVisibility(Visibility::Hidden);
        watchedTrack->setVisibility(Visibility::Hidden);
        setIcon("");
        setColor(COLOR_GRAY);
        return;
    }
    if (file.name == "..") {
        textTitle->setString(pplay::tr("BACK"));
        setIcon("file_back.png");
    } else {
        const bool playing = isPlaying();
        textTitle->setString(encoding::fix(file.label.empty() ? file.name : file.label));
        // the playing one: its pause too
        shownPaused = playing && main->getPlayer()->getMpv()->isPaused();
        setIcon(!playing ? iconOf(file) : shownPaused ? "file_paused.png" : "file_playing.png");
    }
    setColor(color());
    // the duration on the right, the name up to it
    long duration = file.type == Io::Type::File ? file.mediaInfo.duration : 0;
    char text[32] = "";
    if (duration >= 3600) {
        snprintf(text, sizeof(text), "%ld:%02ld:%02ld", duration / 3600, duration / 60 % 60, duration % 60);
    } else if (duration > 0) {
        snprintf(text, sizeof(text), "%ld:%02ld", duration / 60, duration % 60);
    }
    const bool directory = file.type == Io::Type::Directory && file.name != "..";
    info->setString(directory ? "›" : text);
    info->setFillColor(Color(140, 148, 158, 255));

    // Network listing entries already carry their size when the protocol exposes it.
    // Never walk a directory tree or issue one request per row just to calculate a size.
    const bool networkItem = networkIo != nullptr &&
        networkIo->getDeviceType(file.path) != pplay::Io::DeviceType::Local;
    uint64_t displayedSize = networkItem && file.size > 0 ? file.size : 0;
    const bool torrServeItem = networkIo != nullptr &&
        networkIo->getDeviceType(file.path) == pplay::Io::DeviceType::TorrServe;
    if (torrServeItem && directory) {
        // TorrServer's root and [all files] totals come from its in-memory torrent
        // listing cache; nested folders are deliberately not traversed.
        pplay::TorrServe::Info torrentInfo;
        if (pplay::TorrServe::getInfo(file.path, torrentInfo)) {
            if (pplay::TorrServe::isAllFiles(file.path)) {
                displayedSize = static_cast<uint64_t>(std::max<int64_t>(0, torrentInfo.filesSize));
            } else if (file.name == torrentInfo.title) {
                displayedSize = static_cast<uint64_t>(std::max<int64_t>(0, torrentInfo.torrentSize));
            }
        }
    }
    sizeInfo->setString(displayedSize > 0 ? pplay::Utility::formatSize(displayedSize) : "");
    c2d::Color sizeColor = COLOR_ACCENT;
    sizeColor.a = 185;
    sizeInfo->setFillColor(sizeColor);
    std::string marks;
    bool both = false;
    if (file.type == Io::Type::File) {
        bool local = pplay::Utility::isWatchLaterExist(streamUrl);
        bool server = pplay::TorrServe::isFileViewed(file.path);
#ifdef PPLAY_ENABLE_P2PLAY
        server = p2playLibraryFile ? p2playProgressViewed : server;
#endif
        marks = local || server ? "✓" : "";
        both = local && server;
    }
    // a directory: all watched (the accent), or some started (gray)
    bool partial = false;
    bool includeFolderMarks = true;
#ifdef PPLAY_ENABLE_P2PLAY
    includeFolderMarks = networkIo == nullptr ||
        networkIo->getDeviceType(file.path) != pplay::Io::DeviceType::P2Play ||
        pplay::P2Play::isLibraryDirectoryPath(file.path);
#endif
    if (file.type == Io::Type::Directory && file.name != ".." && !Filer::isPlaceholder(file) &&
        includeFolderMarks) {
        pplay::FolderMarks::State state = pplay::FolderMarks::cached(file);
        // some watched or started: gray
        if (state.ready && state.files > 0 && (state.unwatched < state.files || state.marked > 0)) {
            marks = "✓";
            partial = state.unwatched > 0;
        }
    }
    check->setString(marks);
    check->setFillColor(partial ? Color(140, 148, 158, 255) : COLOR_ACCENT);
    // Keep the directory arrow to the right of its size; files keep size to the right
    // of duration. Viewed marks and the save icon remain to the left of both.
    const float sizeGap = 12 * main->getScaling().x;
    const float infoGap = 16 * main->getScaling().x;
    float x = textX + textWidth;
    if (directory) {
        info->setPosition(x, getSize().y / 2);
        x -= info->getString().empty() ? 0 : info->getLocalBounds().width + infoGap;
        sizeInfo->setPosition(x, getSize().y / 2);
        x -= sizeInfo->getString().empty() ? 0 : sizeInfo->getLocalBounds().width + sizeGap;
    } else {
        sizeInfo->setPosition(x, getSize().y / 2);
        x -= sizeInfo->getString().empty() ? 0 : sizeInfo->getLocalBounds().width + sizeGap;
        info->setPosition(x, getSize().y / 2);
        x -= info->getString().empty() ? 0 : info->getLocalBounds().width + infoGap;
    }
    check->setPosition(x, getSize().y / 2);
    // two: narrowed to the width of one
    float narrow = both ? 1 / 1.45f : 1;
    check->setScale(narrow, 1);
    check2->setScale(narrow, 1);
    check2->setVisibility(both ? Visibility::Visible : Visibility::Hidden);
    check2->setFillColor(COLOR_ACCENT);
    check2->setPosition(x - check->getLocalBounds().width * narrow * 0.45f, getSize().y / 2);
    x -= marks.empty() ? 0 : check->getLocalBounds().width + 10 * main->getScaling().x;
    x -= updateSavedMark(x);
    float width = x - textX;
    if (width != clip->getSize().x) {
        clip->setSize(width, clip->getSize().y);
        const float fadeBleed = 1.0f;
        fade->setPosition(textX + width - fade->getSize().x + fadeBleed,
                          fade->getPosition().y);
    }
    fade->setVisibility(textTitle->getLocalBounds().width > clip->getSize().x ? Visibility::Visible
                                                                              : Visibility::Hidden);
    updateWatched();
}

float FilerItem::updateSavedMark(float right) {
    pplay::Saved::State state;
    bool network = file.name != ".." && pplay::Saved::canSave(file);
    if (network) {
        state = pplay::Saved::stateOf(file.path);
    }
    float size = std::round(getSize().y * 0.45f);
    std::string name;
    if (state.pending > 0) {
        char ring[32];
        snprintf(ring, sizeof(ring), "save_ring%d.png", 1 + std::min(7, (int) (state.progress * 8)));
        name = ring;
    } else if (state.saved > 0) {
        name = "saved.png";
    }
    if (name.empty() || !savedMark->setIcon(name, size)) {
        savedMark->setVisibility(Visibility::Hidden);
        return 0;
    }
    savedMark->setPosition(std::round(right), std::round(getSize().y / 2));
    // quiet, as the icons; the accent while saving
    savedMark->setFillColor(state.pending > 0 ? COLOR_ACCENT : Color(140, 148, 158, 255));
    savedMark->setVisibility(Visibility::Visible);
    return size + 10 * main->getScaling().x;
}

void FilerItem::updateWatched() {
    float part = 0;
    if (file.type == Io::Type::File) {
        double position = 0, duration = file.mediaInfo.duration;
        bool viewed = false;
#ifdef PPLAY_ENABLE_P2PLAY
        if (pplay::P2Play::isLibraryFilePath(file.path)) {
            const double local = pplay::Utility::watchLaterPosition(streamUrl);
            const int mode = main->getConfig()->getOption(OPT_TS_PROGRESS)->getInteger();
            if (mode == 0) position = local;
            else if (mode == 2) position = p2playProgressAvailable && p2playProgressPosition > 0
                ? p2playProgressPosition : local;
            else position = local > 0 ? local : p2playProgressPosition;
            if (duration <= 0 && p2playProgressAvailable) duration = p2playProgressDuration;
            viewed = p2playProgressViewed;
        } else
#endif
        {
            position = pplay::TorrServe::keptPosition(file.path,
                main->getConfig()->getOption(OPT_TS_PROGRESS)->getInteger());
        }
        if (duration > 0) {
            part = viewed || pplay::Utility::isNearEnd(position, duration)
                ? 1.0f : (float) std::min(1.0, position / duration);
        }
    }
    if (part < 0.01f) {
        watchedTrack->setVisibility(Visibility::Hidden);
        return;
    }
    watchedTrack->setSize(std::max(1.0f, static_cast<float>(std::round(watchedWidth * part))), watchedTrack->getSize().y);
    watchedTrack->setFillColor(COLOR_ACCENT);
    watchedTrack->setVisibility(Visibility::Visible);
}

bool FilerItem::isPlaying() const {
    return !playKey.empty() && main->getPlayer() != nullptr && main->getPlayer()->isPlayingKey(playKey);
}

c2d::Color FilerItem::color() {
    if (file.type == Io::Type::Directory) {
        return COLOR_FONT;
    }
    if (file.type == Io::Type::File) {
        bool serverViewed = pplay::TorrServe::isFileViewed(file.path);
#ifdef PPLAY_ENABLE_P2PLAY
        if (pplay::P2Play::isLibraryFilePath(file.path)) serverViewed = p2playProgressViewed;
#endif
        bool watched = pplay::Utility::isWatchLaterExist(streamUrl) || serverViewed;
        return watched ? COLOR_VIEWED : COLOR_FONT;
    }
    return COLOR_FONT;
}

void FilerItem::onDraw(Transform &transform, bool draw) {
    // what is behind the fade: the list, the selection highlight over the part it covers now;
    // here: the highlight (drawn before the rows) has moved for this frame already
    if (draw && fade->isVisible()) {
        float x = (fade->getPosition().x + fade->getSize().x / 2) / std::max(1.0f, getSize().x);
        float rowTop = getPosition().y, height = getSize().y;
        float lightTop = highlight != nullptr && highlight->isVisible() ? highlight->getPosition().y : -1e9f;
        float from = std::max(rowTop, lightTop), to = std::min(rowTop + height, lightTop + height);
        if (to - from < 0.5f) {
            fade->setBackground(COLOR_SURFACE);
        } else {
            Color lit = highlight->seenThrough(COLOR_SURFACE, x);
            if (from <= rowTop + 0.5f) {
                fade->setBackgrounds(lit, COLOR_SURFACE, (to - rowTop) / height);
            } else {
                fade->setBackgrounds(COLOR_SURFACE, lit, (from - rowTop) / height);
            }
        }
    }
    Rectangle::onDraw(transform, draw);
}

void FilerItem::onUpdate() {
    const bool isFullscreen = main->getPlayer() && main->getPlayer()->isFullscreen();
    // the playing one paused or resumed: its icon
    if (!isFullscreen && isPlaying() && main->getPlayer()->getMpv()->isPaused() != shownPaused) {
        shownPaused = !shownPaused;
        setIcon(shownPaused ? "file_paused.png" : "file_playing.png");
    }
    const bool fullscreenExited = lastFullscreen && !isFullscreen;
    lastFullscreen = isFullscreen;
#ifdef PPLAY_ENABLE_P2PLAY
    bool activeLibraryChanged = false;
    if (file.type == Io::Type::Directory && !isFullscreen &&
        activeCheckClock.getElapsedTime().asSeconds() >= 2.0f) {
        activeCheckClock.restart();
        activeLibraryChanged = pplay::P2Play::libraryActivityGeneration(file.path) != activeLibraryGeneration;
    }
    if (file.type == Io::Type::File && !isFullscreen && pplay::P2Play::isLibraryFilePath(file.path) &&
        p2playProgressClock.getElapsedTime().asSeconds() >= 10.0f) {
        p2playProgressClock.restart();
        auto *io = pplay::Io::get();
        if (io != nullptr) pplay::P2Play::requestTorrentFileProgress(file.path, io->networkTimeout(file.path));
    }
    const bool p2playProgressChanged = file.type == Io::Type::File && !isFullscreen &&
        pplay::P2Play::isLibraryFilePath(file.path) &&
        pplay::P2Play::torrentFileProgressGeneration() != p2playProgressGeneration;
#endif
    if (
#ifdef PPLAY_ENABLE_P2PLAY
        p2playProgressChanged ||
#endif
        (file.type == Io::Type::File && !isFullscreen && pplay::TorrServe::viewedGeneration() != viewedGeneration)) {
        setFile(file);
    } else if (!isFullscreen && pplay::Saved::generation() != savedGeneration) {
        setFile(file);
    } else if (file.type == Io::Type::Directory && !isFullscreen
               && (pplay::FolderMarks::rowsGeneration() != folderGeneration
#ifdef PPLAY_ENABLE_P2PLAY
                   || activeLibraryChanged
#endif
                   || folderClock.getElapsedTime().asSeconds() > 30.0f)) {
        folderGeneration = pplay::FolderMarks::rowsGeneration();
        folderClock.restart();
        setFile(file);
    }
    // watched state (may change elsewhere) and accent color
    bool accentChanged = COLOR_ACCENT.r != lastAccent.r || COLOR_ACCENT.g != lastAccent.g || COLOR_ACCENT.b != lastAccent.b;
    if (accentChanged || (!isFullscreen && (updateClock.getElapsedTime().asSeconds() > 30.0f || fullscreenExited))) {
        lastAccent = COLOR_ACCENT;
        setColor(color());
        if (file.type == Io::Type::File) {
            updateWatched();
        }
        updateClock.restart();
    }
    // the filer fade in sets all the alphas: the line follows the text
    uint8_t alpha = textTitle->getAlpha();
    watchedTrack->setFillColor(Color(COLOR_ACCENT.r, COLOR_ACCENT.g, COLOR_ACCENT.b, alpha));
#ifdef PPLAY_ENABLE_P2PLAY
    activeDot->setAlpha(alpha);
#endif
    Rectangle::onUpdate();
}
