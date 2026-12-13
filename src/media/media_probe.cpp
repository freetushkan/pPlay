//
// Media information without playing (see media_probe.h).
//

#include <chrono>
#include <cstring>
#include <thread>
#include <vector>

#include "av_open.h"
#include "cover.h"
#include "io.h"
#include "media_probe.h"
#include "offline.h"
#include "utility.h"

#define SETTLE_MS 400
#define PROBE_TRIES 3

namespace {
    std::string tag(AVDictionary *metadata, const char *key) {
        AVDictionaryEntry *entry = av_dict_get(metadata, key, nullptr, 0);
        return entry != nullptr ? entry->value : "";
    }

    // the file tag, else an audio stream one (ogg / opus: Vorbis comments)
    std::string fileTag(AVFormatContext *ctx, const char *key) {
        std::string value = tag(ctx->metadata, key);
        for (unsigned int i = 0; value.empty() && i < ctx->nb_streams; i++) {
            if (ctx->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_AUDIO) {
                value = tag(ctx->streams[i]->metadata, key);
            }
        }
        return value;
    }

    // mpv names: "mkv", "mp4"...
    std::string formatName(const char *name) {
        std::string format = name != nullptr ? name : "";
        format = format.substr(0, format.find(','));
        return format == "matroska" ? "mkv" : format == "mov" ? "mp4" : format;
    }

    std::string channelLayout(const AVCodecParameters *par, int *channels) {
        char text[64] = {};
#if LIBAVUTIL_VERSION_INT >= AV_VERSION_INT(57, 28, 100)
        *channels = par->ch_layout.nb_channels;
        av_channel_layout_describe(&par->ch_layout, text, sizeof(text));
#else
        *channels = par->channels;
        av_get_channel_layout_string(text, sizeof(text), par->channels, par->channel_layout);
#endif
        return text;
    }

    MediaInfo read(AVFormatContext *ctx) {
        MediaInfo info;
        info.known = true;
        info.duration = ctx->duration > 0 ? (long) (ctx->duration / AV_TIME_BASE) : 0;
        info.format = formatName(ctx->iformat != nullptr ? ctx->iformat->name : nullptr);
        info.title = fileTag(ctx, "title");
        info.artist = fileTag(ctx, "artist");
        info.album = fileTag(ctx, "album");
        info.date = fileTag(ctx, "date");
        if (info.date.empty()) {
            info.date = fileTag(ctx, "year");
        }
        info.genre = fileTag(ctx, "genre");
        int ids[3] = {0, 0, 0};
        for (unsigned int i = 0; i < ctx->nb_streams; i++) {
            AVStream *st = ctx->streams[i];
            AVCodecParameters *par = st->codecpar;
            MediaInfo::Track t;
            t.title = tag(st->metadata, "title");
            t.language = tag(st->metadata, "language");
            t.codec = avcodec_get_name(par->codec_id);
            t.isDefault = (st->disposition & AV_DISPOSITION_DEFAULT) != 0;
            t.forced = (st->disposition & AV_DISPOSITION_FORCED) != 0;
            t.bit_rate = (long) par->bit_rate;
            if (t.bit_rate <= 0) {
                // mkv statistics tags ("BPS", "BPS-eng")
                AVDictionaryEntry *bps = av_dict_get(st->metadata, "BPS", nullptr, AV_DICT_IGNORE_SUFFIX);
                t.bit_rate = bps != nullptr ? std::atol(bps->value) : 0;
            }
            bool imageAttachment =
                    par->codec_type == AVMEDIA_TYPE_ATTACHMENT && tag(st->metadata, "mimetype").rfind("image/", 0) == 0;
            if (par->codec_type == AVMEDIA_TYPE_VIDEO || imageAttachment) {
                t.type = "video";
                t.id = ++ids[0];
                t.width = par->width;
                t.height = par->height;
                AVRational rate = st->avg_frame_rate.num > 0 ? st->avg_frame_rate : st->r_frame_rate;
                t.albumart = imageAttachment || (st->disposition & AV_DISPOSITION_ATTACHED_PIC) != 0;
                t.fps = rate.num > 0 && rate.den > 0 && !t.albumart ? av_q2d(rate) : 0;
                if (t.albumart) {
                    t.title = t.title.empty() ? tag(st->metadata, "filename") : t.title;
                    t.bit_rate = 0;
                }
                info.videos.push_back(t);
            } else if (par->codec_type == AVMEDIA_TYPE_AUDIO) {
                t.type = "audio";
                t.id = ++ids[1];
                t.sample_rate = par->sample_rate;
                t.layout = channelLayout(par, &t.channels);
                info.audios.push_back(t);
            } else if (par->codec_type == AVMEDIA_TYPE_SUBTITLE) {
                t.type = "sub";
                t.id = ++ids[2];
                t.bit_rate = 0;
                info.subtitles.push_back(t);
            }
        }
        return info;
    }
}

MediaProbe::~MediaProbe() {
    if (thread != nullptr) {
        thread->join();
        delete (thread);
    }
}

// offline, no local copy: not asked at all
static bool unreachable(const std::string &path) {
    auto *io = pplay::Io::get();
    return pplay::Offline::isOffline(path) && (io == nullptr || io->localCopy(path).empty());
}

void MediaProbe::request(const MediaFile &file) {
    auto *io = pplay::Io::get();
    // P2Play owns all media probing on its server, including embedded MediaMesh.
    // The local MediaProbe remains available for TorrServer and other transports.
    if (io != nullptr && io->getDeviceType(file.path) == pplay::Io::DeviceType::P2Play) {
        pending = false;
        return;
    }
    if (!pplay::Utility::isMedia(file) || file.mediaInfo.duration > 0
        || c2d::Utility::endsWith(file.name, ".m3u", false) || c2d::Utility::endsWith(file.name, ".m3u8", false)
        || tried.count(file.path) > 0 || unreachable(file.path)) {
        pending = false;
        return;
    }
    if (!pending || wanted.path != file.path) {
        wanted = file;
        pending = true;
        requestClock.restart();
    }
}

void MediaProbe::requestDuration(const MediaFile &file) {
    if (!pplay::Utility::isMedia(file) || file.mediaInfo.duration > 0) return;
    if ((thread != nullptr && job.path == file.path) || (pending && wanted.path == file.path)) return;
    tried.erase(file.path);
    failures.erase(file.path);
    request(file);
}

void MediaProbe::requestBackground(const MediaFile &file) {
    auto *io = pplay::Io::get();
    if ((io != nullptr && io->getDeviceType(file.path) == pplay::Io::DeviceType::P2Play)
        || !pplay::Utility::isMedia(file) || file.mediaInfo.duration > 0
        || c2d::Utility::endsWith(file.name, ".m3u", false) || c2d::Utility::endsWith(file.name, ".m3u8", false)
        || tried.count(file.path) > 0 || unreachable(file.path)) {
        return;
    }
    background.push_back(file);
}

void MediaProbe::clearBackground() {
    background.clear();
}

std::string MediaProbe::takeError() {
    std::string out;
    out.swap(failure);
    return out;
}

void MediaProbe::reset() {
    tried.clear();
    failures.clear();
}

bool MediaProbe::poll(MediaFile *file) {
    bool finished = false;
    if (thread != nullptr && probed && !delivered) {
        delivered = true;
        *file = job;
        finished = true;
    }
    if (thread != nullptr && done) {
        thread->join();
        delete (thread);
        thread = nullptr;
        *file = job;
        finished = true;
        int count = failed ? ++failures[job.path] : 0;
        if (count == 1) {
            failure = job.name + ": " + (error.empty() ? "error" : error);
        }
        if (failed && count < PROBE_TRIES) {
            tried.erase(job.path);
        }
    }
    if (thread == nullptr && pending && requestClock.getElapsedTime().asMilliseconds() > SETTLE_MS) {
        pending = false;
        tried.insert(wanted.path);
        job = wanted;
        probed = done = delivered = failed = false;
        thread = new pplay::Worker(run, this, true, pplay::Worker::Stack::Large);
    } else if (thread == nullptr && !pending) {
        // the selection first: its delay not taken by these
        while (!background.empty() && tried.count(background.front().path) > 0) {
            background.pop_front();
        }
        if (!background.empty()) {
            job = background.front();
            background.pop_front();
            tried.insert(job.path);
            probed = done = delivered = failed = false;
            thread = new pplay::Worker(run, this, true, pplay::Worker::Stack::Large);
        }
    }
    return finished;
}

int MediaProbe::run(void *data) {
    auto *self = (MediaProbe *) data;
    auto *io = pplay::Io::get();
    // Defensive guard: even a stale queued job must never open a P2Play stream locally.
    if (io != nullptr &&
        io->getDeviceType(io->originalPath(self->job.path)) == pplay::Io::DeviceType::P2Play) {
        self->failed = true;
        self->error = "P2Play media probing is server-owned";
        self->probed = true;
        self->done = true;
        return 0;
    }
    const bool restoreTransientState = io != nullptr && io->prepareMediaProbe(self->job.path);
    const std::string url = io != nullptr ? io->mediaProbeUrl(self->job.path) : self->job.path;
    std::string error;
    MediaInfo info;
    bool failed = true;
    pplay::Utility::log(pplay::Utility::LogLevel::Info, "MediaProbe: start " + url);
    {
        // TorrServer and other non-P2Play transports retain the original local FFmpeg path.
        pplay::Utility::NetworkLock lock;
        AVFormatContext *ctx = pplay::AvOpen::open(url, &error);
        if (ctx != nullptr) {
            pplay::Utility::log(pplay::Utility::LogLevel::Debug, "MediaProbe: opened");
            std::vector<AVDictionary *> options(ctx->nb_streams, nullptr);
            for (auto &option: options) av_dict_set(&option, "threads", "1", 0);
            int res = avformat_find_stream_info(ctx, options.empty() ? nullptr : options.data());
            for (auto &option: options) av_dict_free(&option);
            pplay::Utility::log(pplay::Utility::LogLevel::Debug, "MediaProbe: stream info read");
            info = read(ctx);
            failed = res < 0 || (info.videos.empty() && info.audios.empty());
            if (failed && error.empty()) error = res < 0 ? "no stream info" : "no streams";
            if (info.hasCover()) {
                std::string coverError;
                pplay::Cover::save(ctx, url, &coverError);
            }
            pplay::AvOpen::close(&ctx);
        }
    }
    // errors (network...) not cached: tried again
    info.known = !failed;
    if (!failed) info.save(self->job);
    self->failed = failed;
    self->error = error;
    self->job.mediaInfo = info;
    pplay::Utility::log(pplay::Utility::LogLevel::Info, "MediaProbe: " + url + (error.empty() ? "" : ": " + error)
                                                                + " (" + std::to_string(info.videos.size()) + "v "
                                                                + std::to_string(info.audios.size()) + "a "
                                                                + std::to_string(info.subtitles.size()) + "s)");
    self->probed = true;
    if (io != nullptr) io->finishMediaProbe(self->job.path, restoreTransientState);
    self->done = true;
    return 0;
}
