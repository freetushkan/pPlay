//
// Details panel texts.
//

#include <cctype>
#include <ctime>

#include "cross2d/c2d.h"
#include "encodings.h"
#include "filer.h"
#include "history.h"
#include "i18n.h"
#include "player.h"
#include "details_info.h"
#include "text_wrap.h"
#include "torrserve.h"
#ifdef __P2PLAY__
#include "p2play.h"
#endif
#include "dlna.h"
#include "saved.h"
#include "playlists.h"
#include "utility.h"

using pplay::TextWrap::noBreak;

namespace {
    std::string resolutionName(int width, int height) {
        if (width >= 3800) {
            return "2160p";
        }
        if (width >= 1900) {
            return "1080p";
        }
        if (width >= 1260) {
            return "720p";
        }
        return std::to_string(height) + "p";
    }

    std::string line(const std::string &name, const std::string &value) {
        return pplay::tr(name) + ": " + value + "\n";
    }

    // a line, or a title and a line per track
    std::string trackLines(const char *name, const std::vector<MediaInfo::Track> &tracks) {
        if (tracks.empty()) {
            return "";
        }
        if (tracks.size() == 1) {
            return line(name, encoding::fix(MediaInfo::describe(tracks[0])));
        }
        std::string out = pplay::tr(name) + " (" + std::to_string(tracks.size()) + "):\n";
        for (auto &track: tracks) {
            out += noBreak("   ") + encoding::fix(MediaInfo::describe(track)) + "\n";
        }
        return out;
    }

    // the sections separated by an empty line
    std::string mediaLines(const MediaInfo &mi, uint64_t size) {
        std::string general;
        if (mi.duration > 0) {
            general += line("Duration", pplay::Utility::formatTime((double) mi.duration));
        }
        if (size > 0) {
            general += line("Size", noBreak(pplay::Utility::formatSize(size)));
            if (mi.duration > 0) {
                general += line("Bitrate", noBreak(MediaInfo::formatBitrate((long) (size * 8 / mi.duration))));
            }
        }
        if (!mi.format.empty()) {
            general += line("Format", mi.format);
        }
        // the cover is shown, not listed
        std::vector<MediaInfo::Track> videos;
        for (auto &v: mi.videos) {
            if (!v.albumart) {
                videos.push_back(v);
            }
        }
        std::string video;
        if (videos.size() == 1) {
            const auto &v = videos[0];
            std::string name = v.width > 0 && v.height > 0 ? resolutionName(v.width, v.height) + ", " : "";
            video = line("Video", name + encoding::fix(MediaInfo::describe(v)));
        } else {
            video = trackLines("Video", videos);
        }
        std::string out;
        for (auto &section: {general, video, trackLines("Audio", mi.audios), trackLines("Subtitles", mi.subtitles)}) {
            if (!section.empty()) {
                out += (out.empty() ? "" : "\n") + section;
            }
        }
        return out;
    }

    // a tag as shown, "" for an empty one (spaces, control characters)
    std::string tagText(const std::string &value) {
        std::string text = encoding::fix(value);
        size_t start = 0, end = text.size();
        while (start < end && (unsigned char) text[start] <= ' ') {
            start++;
        }
        while (end > start && (unsigned char) text[end - 1] <= ' ') {
            end--;
        }
        return text.substr(start, end - start);
    }

    // the tags, a line each (the album with its year), "" without any
    std::string tagLines(const MediaInfo &mi) {
        std::string date = tagText(mi.date);
        std::string year = date.size() >= 4 && std::isdigit((unsigned char) date[0]) ? date.substr(0, 4) : "";
        std::string title = tagText(mi.title), artist = tagText(mi.artist), album = tagText(mi.album);
        std::string genre = tagText(mi.genre);
        std::string out;
        if (!title.empty()) {
            out += line("Title", title);
        }
        if (!artist.empty()) {
            out += line("Artist", artist);
        }
        if (!album.empty()) {
            out += line("Album", album + (year.empty() ? "" : " (" + year + ")"));
        } else if (!year.empty()) {
            out += line("Year", year);
        }
        if (!genre.empty()) {
            out += line("Genre", genre);
        }
        return out;
    }

    std::string coverOf(const MediaFile &file) {
        std::string url = pplay::Saved::openUrl(file.path);
        if (!file.mediaInfo.hasCover()) {
            return "";
        }
        return "embedded:" + url;
    }

    std::string lastPlayed(const MediaFile &file) {
        time_t last = pplay::History::lastPlayed(Player::keyOf(file.path));
        if (last <= 0) {
            return "";
        }
        struct tm tm {};
        localtime_r(&last, &tm);
        char date[32];
        strftime(date, sizeof(date), "%d.%m.%Y %H:%M", &tm);
        return line("Last played", date);
    }
}

pplay::DetailsInfo pplay::DetailsInfo::of(const MediaFile &file) {
    DetailsInfo info;
    if (Filer::isPlaceholder(file)) {
        return info;
    }
    if (file.name == "..") {
        info.title = tr("BACK");
        info.details = tr("Parent directory");
        return info;
    }

    if (Playlists::isPlaylist(file.path)) {
        info.title = encoding::fix(file.name);
        info.details = tr("Playlist") + "\n" + tr("Files") + ": " + std::to_string(Playlists::entries(file.path).size());
        return info;
    }

    const std::string sourcePath = Saved::originalOf(file.path);
    std::string text;
    if (file.type == c2d::Io::Type::Directory) {
        auto directoryType = TorrServe::directoryDetails(sourcePath);
#ifdef __P2PLAY__
        if (directoryType == DetailsDirectoryType::Kind::Unrelated) {
            directoryType = P2Play::directoryDetails(sourcePath);
        }
#endif
        if (directoryType == DetailsDirectoryType::Kind::Torrent) {
            text += tr("Torrent") + "\n";
        } else if (directoryType == DetailsDirectoryType::Kind::Directory ||
                   directoryType == DetailsDirectoryType::Kind::Unrelated) {
            // Ordinary and DLNA directories retain their existing label.
            text += tr("Directory") + "\n";
        }
        // Service folders (including TorrServer's [all files]) have no type label.
    }
    TorrServe::Info ts;
    // a saved copy: the torrent as it was listed (no network)
    std::string savedPoster;
    bool saved = Saved::isInside(file.path) && Saved::getInfo(file.path, ts, &savedPoster);
    if (saved || TorrServe::getInfo(file.path, ts)) {
        info.title = encoding::fix(ts.title);
        info.poster = saved ? savedPoster : ts.poster;
        std::string files = tr("Files") + ": " + std::to_string(ts.fileCount);
        if (ts.filesSize > 0) {
            files += " (" + Utility::formatSize((uint64_t) ts.filesSize) + ")";
        }
        if (!ts.category.empty()) {
            text += line("Category", encoding::fix(ts.category));
        }
        text += noBreak(files) + "\n";
        if (ts.fileIndex >= 0) {
            // and its directory inside the torrent
            std::string dir = TorrServe::dirOf(sourcePath);
            std::string name = ts.fileName + (dir.empty() ? "" : " (" + dir + ")");
            text += "\n" + pplay::TextWrap::flat(encoding::fix(name)) + "\n\n";
            std::string tags = tagLines(file.mediaInfo);
            text += tags.empty() ? "" : tags + "\n";
            text += mediaLines(file.mediaInfo, ts.fileSize > 0 ? (uint64_t) ts.fileSize : 0);
        }
    } else {
        info.title = encoding::fix(file.name);
        // a media server picture (a saved copy: as listed)
        info.poster = Dlna::posterOf(sourcePath);
        if (file.type != c2d::Io::Type::Directory) {
            std::string tags = tagLines(file.mediaInfo);
            text += tags.empty() ? "" : tags + "\n";
            text += mediaLines(file.mediaInfo, file.size);
        }
    }
    if (file.type == c2d::Io::Type::File) {
#ifdef __P2PLAY__
        info.cover = !file.mediaInfo.coverUrl.empty() ? file.mediaInfo.coverUrl : coverOf(file);
#else
        info.cover = coverOf(file);
#endif
        std::string last = lastPlayed(file);
        if (!last.empty()) {
            text += (text.empty() ? "" : "\n") + last;
        }
    }
    if (file.type == c2d::Io::Type::Directory) {
#ifdef __P2PLAY__
        const std::string description = P2Play::cachedCatalogListDescription(file.path);
        if (!description.empty()) {
            text += (text.empty() ? "" : "\n\n") + encoding::fix(description);
        }
#endif
    }
    while (!text.empty() && text.back() == '\n') {
        text.pop_back();
    }
    info.details = text;
    return info;
}
