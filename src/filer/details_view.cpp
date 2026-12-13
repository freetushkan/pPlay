//
// Filer details panel.
//

#include <algorithm>
#include <cmath>
#include <cstdio>
#ifdef __P2PLAY__
#include <iomanip>
#include <ctime>
#include <sstream>
#include <atomic>
#endif

#include "main.h"
#include "worker.h"
#include "io.h"
#ifdef __P2PLAY__
#include "p2play.h"
#include "p2play_identifier_tag.h"
#include "p2play_list_ui.h"
#endif
#include "encodings.h"
#include "clip_rect.h"
#include "filer.h"
#include "input_map.h"
#include "key_hints.h"
#include "player.h"
#include "poster_loader.h"
#include "poster_cache.h"
#include "offline.h"
#include "details_info.h"
#include "details_poster_order.h"
#include "details_view.h"
#ifdef __P2PLAY__
#include "details_service_help.h"
#endif
#include "folder_marks.h"
#include "text_wrap.h"
#include "utility.h"
#include "torrserve.h"
#include "saved.h"
#include "playlists.h"
#include "media_info.h"
#include "format_rate.h"
#include "pointer_transform.h"

using namespace c2d;

#ifdef __P2PLAY__
struct CatalogDetailsJob {
    std::string path, hash;
    int timeout = 15;
    unsigned int generation = 0;
    pplay::P2Play::CatalogDetails details;
    std::string error, refreshError;
    bool tagsOnly = false;
    bool refreshMetadata = false;
    bool setTorrentPoster = false;
    bool torrentPosterSet = false;
    bool deleteTorrentPoster = false;
    bool torrentPosterDeleted = false;
    bool detailsLoaded = false;
    bool providerRefresh = false;
    pplay::P2Play::FileMediaInfo fileMedia;
    std::string fileMediaError;
    bool fileMediaLoaded = false;
    bool ok = false;
    std::atomic<bool> done{false};
};

namespace {
    int loadCatalogDetails(void *data) {
        auto *job = static_cast<CatalogDetailsJob *>(data);
        if (job->deleteTorrentPoster) {
            job->torrentPosterDeleted = pplay::P2Play::deleteTorrentPoster(
                job->path, job->hash, job->timeout, &job->error);
            job->ok = job->torrentPosterDeleted;
            if (job->torrentPosterDeleted) {
                job->detailsLoaded = pplay::P2Play::getLibraryTorrentDetails(
                    job->path, job->hash, job->timeout, &job->details, &job->refreshError);
            }
        } else if (job->setTorrentPoster) {
            job->torrentPosterSet = pplay::P2Play::setFileAsTorrentPoster(job->path, job->timeout, &job->error);
            job->ok = job->torrentPosterSet;
            if (job->torrentPosterSet) {
                job->detailsLoaded = pplay::P2Play::getLibraryTorrentDetails(
                    job->path, job->hash, job->timeout, &job->details, &job->refreshError);
            }
        } else if (job->tagsOnly) {
            job->ok = pplay::P2Play::getLibraryTorrentDetails(job->path, job->hash, job->timeout,
                                                              &job->details, &job->error);
            job->detailsLoaded = job->ok;
            // P2Play probes the selected file on the server. One GET reads its cache
            // and starts the server-side probe itself on a cache miss.
            if (pplay::P2Play::isLibraryFilePath(job->path)) {
                job->fileMediaLoaded = pplay::P2Play::getFileMediaInfo(
                    job->path, job->timeout, &job->fileMedia, &job->fileMediaError);
            }
        } else {
            job->ok = pplay::P2Play::getCatalogDetails(job->path, job->hash, job->timeout,
                                                       &job->details, &job->error);
            job->detailsLoaded = job->ok;
        }
        if (job->ok && job->refreshMetadata && job->tagsOnly) {
            bool hasProviderId = false;
            for (const auto &tag : job->details.tags) {
                pplay::P2PlayIdentifierTag::Identifier identifier;
                if (pplay::P2PlayIdentifierTag::parseIdentifierTag(tag, &identifier) &&
                    (identifier.provider == "imdb" || identifier.provider == "kinopoisk")) {
                    hasProviderId = true;
                    break;
                }
            }
            const bool metadataRefreshQueued = pplay::P2Play::requestMetadataRefresh(
                job->path, job->timeout, &job->refreshError);
            job->providerRefresh = hasProviderId && metadataRefreshQueued;
            if (metadataRefreshQueued) {
                pplay::P2Play::CatalogDetails refreshed;
                std::string refreshDetailsError;
                if (pplay::P2Play::getLibraryTorrentDetails(job->path, job->hash, job->timeout,
                                                            &refreshed, &refreshDetailsError)) {
                    job->details = std::move(refreshed);
                    job->detailsLoaded = true;
                } else {
                    if (!job->refreshError.empty()) job->refreshError += "; ";
                    job->refreshError += refreshDetailsError.empty()
                        ? "updated torrent details could not be reloaded" : refreshDetailsError;
                }
            }
        }
        job->done.store(true, std::memory_order_release);
        return 0;
    }

    std::string catalogDate(int64_t timestamp) {
        if (timestamp <= 0) return {};
        const std::time_t value = static_cast<std::time_t>(timestamp);
        std::tm tm{};
        if (!gmtime_r(&value, &tm)) return {};
        char out[24]{};
        if (std::strftime(out, sizeof(out), "%Y-%m-%d", &tm) == 0) return {};
        return out;
    }
}
#endif

#define MARGIN 24
// details right of the poster up to this part of the panel width
#define POSTER_SIDE 0.4f
// not focused poster height, of the panel width (a 2:3 poster is on the side)
#define POSTER_HEIGHT 0.45f

DetailsView::DetailsView(Main *m, const c2d::FloatRect &rect) : Rectangle(rect), main(m) {
    float margin = MARGIN * main->getScaling().x;
    float bar = std::max(2.0f, 3 * main->getScaling().x);

    loader = new PosterLoader(main);
    // the poster sprite never points to a deleted texture
    placeholder = new C2DTexture(Vector2i{4, 4});

    view = new pplay::ClipRect({0, 0, rect.width, 1});
    DetailsView::add(view);
    content = new Rectangle(FloatRect{0, 0, rect.width, 1});
    view->add(content);

    title = new C2DText("", main->getFontSize(Main::FontSize::Big), main->getFont());
    title->setFillColor(COLOR_FONT);
    content->add(title);

    posterFrame = new RectangleShape(Vector2f{1, 1});
    posterFrame->setFillColor(Color::Transparent);
    posterFrame->setOutlineThickness(2);
    posterFrame->setVisibility(Visibility::Hidden);
    content->add(posterFrame);

    poster = new Sprite();
    poster->setVisibility(Visibility::Hidden);
    poster->add(new TweenAlpha(0, 255, 0.3f));
    content->add(poster);

#ifdef __P2PLAY__
    posterPlaceholder = new RectangleShape(Vector2f{1, 1});
    posterPlaceholder->setFillColor(Color(38, 42, 50));
    posterPlaceholder->setOutlineThickness(2);
    posterPlaceholder->setVisibility(Visibility::Hidden);
    content->add(posterPlaceholder);

    posterPlaceholderText = new C2DText("", main->getFontSize(Main::FontSize::Small), main->getFont());
    posterPlaceholderText->setFillColor(COLOR_FONT);
    posterPlaceholderText->setVisibility(Visibility::Hidden);
    content->add(posterPlaceholderText);
#endif

#ifdef __P2PLAY__
    catalogRatingsText = new C2DText("", main->getFontSize(Main::FontSize::Small), main->getFont());
    catalogRatingsText->setFillColor(COLOR_ACCENT);
    catalogRatingsText->setVisibility(Visibility::Hidden);
    content->add(catalogRatingsText);
#endif

    detailsText = new C2DText("", main->getFontSize(Main::FontSize::Small), main->getFont());
    detailsText->setFillColor(COLOR_FONT);
    content->add(detailsText);

    scrollBar = new RectangleShape(Vector2f{bar, 1});
    scrollBar->setVisibility(Visibility::Hidden);
    DetailsView::add(scrollBar);


    // KeyHints is retained as the internal source of context actions only.
    hints = new KeyHints(main, rect.width - margin * 2);
    DetailsView::add(hints);
    hints->setVisibility(Visibility::Hidden, false);
}

DetailsView::~DetailsView() {
#ifdef __P2PLAY__
    delete (catalogWorker); // joins the outstanding HTTP request
    catalogWorker = nullptr;
    delete (catalogJob);
    catalogJob = nullptr;
#endif
    delete (loader);
    loader = nullptr;
    if (poster != nullptr && placeholder != nullptr) {
        poster->setTexture(placeholder, true);
    }
    Texture *ownedPoster = posterTexture;
    posterTexture = nullptr;
    if (ownedPoster != nullptr) delete ownedPoster;
    delete (placeholder);
    placeholder = nullptr;
}

bool DetailsView::isResettable(const MediaFile &file) {
    if (file.type != Io::Type::File || Filer::isPlaceholder(file)) return false;
    std::string url = pplay::TorrServe::toStreamUrl(file.path);
    bool serverViewed = pplay::TorrServe::isFileViewed(file.path);
#ifdef __P2PLAY__
    auto *io = pplay::Io::get();
    if (io != nullptr && io->getDeviceType(file.path) == pplay::Io::DeviceType::P2Play &&
        pplay::P2Play::isLibraryFilePath(file.path)) {
        url = io->streamUrl(file.path);
        pplay::P2Play::PlaybackProgress progress;
        serverViewed = pplay::P2Play::cachedTorrentFileProgress(file.path, &progress) &&
                       (progress.position > 0 || progress.viewed);
    }
#endif
    return pplay::Utility::isWatchLaterExist(url) || serverViewed;
}

bool DetailsView::isWatched(const MediaFile &file, double position) {
    std::string url = pplay::TorrServe::toStreamUrl(file.path);
    long duration = file.mediaInfo.duration;
#ifdef __P2PLAY__
    auto *io = pplay::Io::get();
    if (io != nullptr && io->getDeviceType(file.path) == pplay::Io::DeviceType::P2Play &&
        pplay::P2Play::isLibraryFilePath(file.path)) {
        url = io->streamUrl(file.path);
        pplay::P2Play::PlaybackProgress progress;
        if (pplay::P2Play::cachedTorrentFileProgress(file.path, &progress) && progress.viewed) return true;
    }
#endif
    if (pplay::Utility::isWatchLaterExist(url)) {
        return pplay::Utility::isWatchLaterWatched(url)
               || pplay::Utility::isWatchLaterNearEnd(url, (double) duration)
               || pplay::Utility::isNearEnd(position, (double) duration);
    }
    // the server one only: at its end (the player then starts over)
    return duration > 0 && (position >= (double) duration - 30 || pplay::Utility::isNearEnd(position, (double) duration));
}

void DetailsView::setFile(const MediaFile &f) {
    const bool changed = f.path != file.path || f.name != file.name || f.type != file.type;
    const pplay::DetailsInfo info = pplay::DetailsInfo::of(f);
    const bool displayInfoChanged = changed || info.title != fileInfoTitle || info.details != fileInfoDetails;
    const bool artworkChanged = changed || info.cover != posterFileCover ||
                                info.poster != posterInfoUrl || folderCover != posterFolderCover;
#ifdef __P2PLAY__
    std::shared_ptr<pplay::P2Play::CatalogDetails> cachedCatalogDetails;
#endif
    if (changed) {
        scrollState.setOffset(0.0f);
        scrollShown = 0.0f;
        posterError.clear();
#ifdef __P2PLAY__
        catalogRatings.clear();
        if (catalogRatingsText != nullptr) catalogRatingsText->setString("");
        ++catalogGeneration;
        catalogPending = false;
        catalogRequestPath.clear();
        catalogRequestHash.clear();
        catalogRequestTagsOnly = false;
        catalogSetTorrentPosterRequested = false;
        catalogDeleteTorrentPosterRequested = false;
        catalogCanDeleteTorrentPoster = false;
#endif
        // looked at: kept by the cleanups
        if (f.type == Io::Type::File) {
            MediaInfo::touch(f);
            pplay::Saved::touch(f.path);
        }
#ifdef __P2PLAY__
        catalogRequestHash = pplay::P2Play::catalogRecordHashForDetails(f.path);
        if (!catalogRequestHash.empty()) {
            catalogRequestPath = f.path;
            catalogRequestTagsOnly = !pplay::P2Play::isSearchResultPath(f.path);
            auto *io = pplay::Io::get();
            catalogRequestTimeout = io != nullptr ? io->networkTimeout(f.path) : 15;
            const std::string baseCacheKey =
                pplay::P2Play::catalogDetailsCacheKey(f.path, catalogRequestHash);
            const std::string cacheKey = baseCacheKey +
                (catalogRequestTagsOnly ? "\n:library" : "\n:catalog");
            const bool cachedDetailsFound = !baseCacheKey.empty() &&
                !catalogMetadataRefreshRequested && !catalogMetadataRefreshPending &&
                catalogDetailsCache.get(cacheKey, &cachedCatalogDetails);
            const bool cachedPosterAvailable = !cachedCatalogDetails ||
                cachedCatalogDetails->posterCacheKey.empty() ||
                !pplay::PosterCache::find(cachedCatalogDetails->posterCacheKey).empty();
            const bool needsServerFileMedia = f.type == Io::Type::File &&
                pplay::P2Play::isLibraryFilePath(f.path) && !f.mediaInfo.p2playProbeDone &&
                pplay::Utility::isMedia(f);
            if (!cachedDetailsFound || !cachedPosterAvailable || needsServerFileMedia) {
                cachedCatalogDetails.reset();
                catalogPending = true;
                catalogRequestClock.restart();
            }
        }
#endif
    }

    file = f;
    if (displayInfoChanged) {
        heading = info.title;
        details = info.details;
        fileInfoTitle = info.title;
        fileInfoDetails = info.details;
    }

    if (artworkChanged) {
        posterUrls.clear();
#ifdef __P2PLAY__
        filePosterCount = 0;
#endif
        const bool offline = pplay::Offline::isOffline(file.path);
#ifdef __P2PLAY__
        const bool catalogResult = pplay::P2Play::isSearchResultPath(file.path);
        const std::string p2playFileCover = catalogResult || file.type != Io::Type::File ||
            !file.mediaInfo.p2playHasCover
            ? std::string() : pplay::P2Play::fileCoverPath(file.path);
        const std::string p2playCover = catalogResult ? std::string() : pplay::P2Play::coverPath(file.path);
#endif
        std::set<std::string> uniquePosters;
        auto addPoster = [&](const std::string &url, bool fileSpecific) {
            const bool local = c2d::Utility::startWith(url, "dir:") && url.find("://") == std::string::npos;
            if (!url.empty() && uniquePosters.insert(url).second &&
                (!offline || local || !pplay::PosterCache::find(url).empty())) {
                posterUrls.push_back(url);
#ifdef __P2PLAY__
                if (fileSpecific) ++filePosterCount;
#else
                (void) fileSpecific;
#endif
            }
        };
#ifdef __P2PLAY__
        if (pplay::P2Play::isLibraryFilePath(file.path)) {
            // P2Play has already applied the torrent-wide source order on the server:
            // in-torrent images, embedded artwork in every video, or audio-only files,
            // then a frame from the main video as the final fallback.
            // That canonical result must precede the selected-file artwork fallback.
            addPoster(p2playCover, true);
            addPoster(p2playFileCover, true);
            addPoster(info.cover, true);
            addPoster(file.type == Io::Type::File ? folderCover : "", false);
            addPoster(catalogResult ? std::string() : info.poster, false);
        } else {
            // TorrServer and every other transport keep their original local poster order.
            addPoster(info.cover, true);
            addPoster(p2playFileCover, true);
            addPoster(p2playCover, false);
            addPoster(file.type == Io::Type::File ? folderCover : "", false);
            addPoster(catalogResult ? std::string() : info.poster, false);
        }
#else
        addPoster(info.cover, true);
        addPoster(file.type == Io::Type::File ? folderCover : "", false);
        addPoster(info.poster, false);
#endif

#ifdef __P2PLAY__
        if (changed && cachedCatalogDetails) {
            applyCatalogDetails(*cachedCatalogDetails, true);
        } else if (!catalogRequestHash.empty() &&
               !catalogMetadataRefreshRequested && !catalogMetadataRefreshPending) {
            const std::string baseCacheKey =
                pplay::P2Play::catalogDetailsCacheKey(file.path, catalogRequestHash);
            const std::string cacheKey = baseCacheKey +
                (catalogRequestTagsOnly ? "\n:library" : "\n:catalog");
            if (!baseCacheKey.empty() &&
                catalogDetailsCache.get(cacheKey, &cachedCatalogDetails) && cachedCatalogDetails) {
                applyCatalogDetails(*cachedCatalogDetails, true);
            }
        }
#endif

        const std::string wanted = nextPoster();
        if (wanted != shownPoster) hidePoster();
        posterUrl = wanted;
        loader->request(posterUrl == shownPoster ? "" : posterUrl, file.path);
        posterFileCover = info.cover;
        posterFolderCover = folderCover;
        posterInfoUrl = info.poster;
#ifdef __P2PLAY__
    } else if (!catalogRequestHash.empty() &&
               !catalogMetadataRefreshRequested && !catalogMetadataRefreshPending) {
        // setSelection() feeds the same file back after input actions and media-probe updates.
        // Refresh catalog text, but do not reset poster candidates, hide the Sprite, or free
        // the GL texture while the visible artwork identity is unchanged.
        const std::string baseCacheKey =
            pplay::P2Play::catalogDetailsCacheKey(file.path, catalogRequestHash);
        const std::string cacheKey = baseCacheKey +
            (catalogRequestTagsOnly ? "\n:library" : "\n:catalog");
        if (!baseCacheKey.empty() &&
            catalogDetailsCache.get(cacheKey, &cachedCatalogDetails) && cachedCatalogDetails) {
            applyCatalogDetails(*cachedCatalogDetails, false);
        }
    }
#else
    }
#endif

    updateHints();
    layout();
}

std::string DetailsView::nextPoster() const {
    for (auto &url: posterUrls) {
        if (failedPosters.count(url) == 0) {
            return url;
        }
    }
    return "";
}

#ifdef __P2PLAY__
void DetailsView::startCatalogDetails() {
    if (catalogWorker != nullptr || !catalogPending || catalogRequestPath.empty() ||
        catalogRequestHash.empty()) return;
    catalogJob = new CatalogDetailsJob();
    catalogJob->path = catalogRequestPath;
    catalogJob->hash = catalogRequestHash;
    catalogJob->timeout = catalogRequestTimeout;
    catalogJob->generation = catalogGeneration;
    catalogJob->tagsOnly = catalogRequestTagsOnly;
    catalogJob->refreshMetadata = catalogMetadataRefreshRequested;
    catalogJob->setTorrentPoster = catalogSetTorrentPosterRequested;
    catalogJob->deleteTorrentPoster = catalogDeleteTorrentPosterRequested;
    catalogMetadataRefreshRequested = false;
    catalogSetTorrentPosterRequested = false;
    catalogDeleteTorrentPosterRequested = false;
    catalogPending = false;
    catalogWorker = new pplay::Worker(loadCatalogDetails, catalogJob);
}

void DetailsView::pollCatalogDetails() {
    if (catalogWorker != nullptr && catalogJob != nullptr &&
        catalogJob->done.load(std::memory_order_acquire)) {
        catalogWorker->join();
        delete catalogWorker;
        catalogWorker = nullptr;
        const bool current = catalogJob->generation == catalogGeneration &&
                             pplay::P2Play::catalogRecordHashForDetails(file.path) == catalogJob->hash;
        if (current && (catalogJob->ok || catalogJob->fileMediaLoaded)) {
            if (catalogJob->ok) {
                if (catalogJob->providerRefresh) catalogProviderRefreshQueued = true;
                const bool awaitingProviderRefresh = catalogMetadataRefreshPending && catalogProviderRefreshQueued &&
                    catalogJob->details.metadataUpdated <= catalogMetadataRefreshBaseline &&
                    catalogMetadataRefreshClock.getElapsedTime().asMilliseconds() < 90000;
                if (!awaitingProviderRefresh) {
                    const std::string baseCacheKey =
                        pplay::P2Play::catalogDetailsCacheKey(catalogJob->path, catalogJob->hash);
                    const std::string cacheKey = baseCacheKey +
                        (catalogJob->tagsOnly ? "\n:library" : "\n:catalog");
                    if (catalogJob->torrentPosterDeleted) {
                        if (!shownPoster.empty()) failedPosters.insert(shownPoster);
                        catalogCanDeleteTorrentPoster = false;
                    }
                    if (catalogJob->detailsLoaded) {
                        if (!baseCacheKey.empty()) {
                            auto cached = std::make_shared<pplay::P2Play::CatalogDetails>(catalogJob->details);
                            // Images live in the global disk cache; avoid retaining up to 2 MiB per result in RAM.
                            cached->posterBytes.clear();
                            catalogDetailsCache.put(cacheKey, std::move(cached));
                        }
                        applyCatalogDetails(catalogJob->details);
                    }
                    catalogMetadataRefreshPending = false;
                    catalogProviderRefreshQueued = false;
                    if (!catalogJob->refreshError.empty()) {
                        pplay::Utility::log(pplay::Utility::LogLevel::Info,
                                            "P2Play metadata/action refresh: " + catalogJob->refreshError);
                    }
                    if (catalogJob->deleteTorrentPoster && catalogJob->torrentPosterDeleted) {
                        main->getStatus()->show("Info", pplay::tr("Torrent poster deleted; automatic lookup restored"));
                    } else if (catalogJob->setTorrentPoster && catalogJob->torrentPosterSet) {
                        main->getStatus()->show("Info", pplay::tr("Torrent poster updated"));
                    } else if (catalogJob->refreshMetadata) {
                        main->getStatus()->show(catalogJob->refreshError.empty() ? "Info" : "Error",
                            pplay::tr(catalogJob->refreshError.empty()
                                          ? "Metadata updated" : "Metadata update incomplete"));
                    }
                }
            }
            if (catalogJob->fileMediaLoaded && catalogJob->path == file.path) {
                const auto &remote = catalogJob->fileMedia;
                MediaInfo media;
                media.known = remote.known;
                media.p2playProbeDone = true;
                media.p2playHasCover = remote.hasCover;
                media.p2playCanSetTorrentPoster = remote.canSetTorrentPoster;
                media.duration = remote.duration;
                media.format = remote.format;
                media.title = remote.title;
                media.artist = remote.artist;
                media.album = remote.album;
                media.date = remote.date;
                media.genre = remote.genre;
                media.coverUrl = remote.hasCover
                    ? pplay::P2Play::fileCoverPath(catalogJob->path) : std::string();
                auto copyTracks = [](const std::vector<pplay::P2Play::MediaTrack> &source,
                                     std::vector<MediaInfo::Track> *target) {
                    for (const auto &item : source) {
                        MediaInfo::Track track;
                        track.id = item.id;
                        track.type = item.type;
                        track.title = item.title;
                        track.language = item.language;
                        track.codec = item.codec;
                        track.channels = item.channels;
                        track.layout = item.layout;
                        track.sample_rate = item.sampleRate;
                        track.width = item.width;
                        track.height = item.height;
                        track.fps = item.fps;
                        track.bit_rate = item.bitRate;
                        track.isDefault = item.isDefault;
                        track.forced = item.forced;
                        track.albumart = item.albumArt;
                        target->push_back(std::move(track));
                    }
                };
                copyTracks(remote.videos, &media.videos);
                copyTracks(remote.audios, &media.audios);
                copyTracks(remote.subtitles, &media.subtitles);
                file.mediaInfo = std::move(media);
                // Rebuild Details from the server response. The torrent-level poster
                // remains first; this file cover is only the selected-file fallback.
                setFile(file);
            } else if (!catalogJob->fileMediaError.empty()) {
                pplay::Utility::log(pplay::Utility::LogLevel::Debug,
                                    "P2Play selected-file media: " + catalogJob->fileMediaError);
            }
        } else if (current && !catalogJob->error.empty()) {
            pplay::Utility::log(pplay::Utility::LogLevel::Info,
                                "P2Play catalog details: " + catalogJob->error);
            catalogMetadataRefreshPending = false;
            if (catalogJob->refreshMetadata) {
                main->getStatus()->show("Error", pplay::tr("Metadata update failed"));
            }
            if (catalogJob->setTorrentPoster) {
                main->getStatus()->show("Error", pplay::tr("Could not set torrent poster"));
            }
        }
        delete catalogJob;
        catalogJob = nullptr;
    }
    if (catalogMetadataRefreshRequested && catalogWorker == nullptr && !catalogPending) {
        catalogPending = true;
        catalogRequestClock.restart();
    }
    if (catalogMetadataRefreshPending && catalogWorker == nullptr && !catalogPending) {
        const int64_t elapsed = catalogMetadataRefreshClock.getElapsedTime().asMilliseconds();
        if (elapsed >= 90000) {
            catalogMetadataRefreshPending = false;
            pplay::Utility::log(pplay::Utility::LogLevel::Info, "P2Play provider metadata refresh timed out");
            main->getStatus()->show("Error", pplay::tr("Metadata update timed out"));
        } else if (elapsed >= 1500) {
            catalogPending = true;
            catalogRequestClock.restart();
        }
    }
    // Debounce fast navigation through a search result list before issuing HTTP requests.
    if (catalogWorker == nullptr && catalogPending &&
        catalogRequestClock.getElapsedTime().asMilliseconds() >= 250) {
        startCatalogDetails();
    }
}

void DetailsView::applyCatalogDetails(const pplay::P2Play::CatalogDetails &catalog, bool updatePoster) {
    catalogCanDeleteTorrentPoster = catalog.canDeleteTorrentPoster;
    const bool searchResult = pplay::P2Play::isSearchResultPath(file.path);
    const bool libraryTorrent = !pplay::P2Play::removeTorrentAction(file.path).empty();
    const bool catalogEntry = searchResult || libraryTorrent;
    if (catalogEntry && !catalog.title.empty()) heading = encoding::fix(catalog.title);

    std::vector<std::string> categories;
    std::vector<pplay::P2PlayIdentifierTag::Identifier> identifiers;
    for (const auto &tag : catalog.tags) {
        pplay::P2PlayIdentifierTag::Identifier identifier;
        if (pplay::P2PlayIdentifierTag::parseIdentifierTag(tag, &identifier)) {
            identifiers.push_back(std::move(identifier));
        } else {
            std::string category;
            if (pplay::P2PlayCategoryTag::parseCategoryTag(tag, &category)) {
                categories.push_back(std::move(category));
            }
        }
    }

    std::ostringstream out;
    if (libraryTorrent) {
        double downloadSpeed = 0.0;
        if (pplay::P2Play::libraryDownloadSpeed(file.path, &downloadSpeed)) {
            const std::string formatted = pplay::RateFormat::bytesPerSecond(downloadSpeed);
            if (!formatted.empty()) out << pplay::tr("Download speed") << ": " << formatted << "\n";
        }
        double uploadSpeed = 0.0;
        if (pplay::P2Play::libraryUploadSpeed(file.path, &uploadSpeed)) {
            const std::string formatted = pplay::RateFormat::bytesPerSecond(uploadSpeed);
            if (!formatted.empty()) out << pplay::tr("Upload speed") << ": " << formatted << "\n";
        }
    }
    if (catalogEntry) {
        const std::string date = catalogDate(catalog.date);
        if (!date.empty()) out << pplay::tr("Published") << ": " << date << "\n";
        if (catalog.size > 0) out << pplay::tr("Size") << ": "
                                  << pplay::Utility::formatSize(static_cast<uint64_t>(catalog.size)) << "\n";
        if (catalog.files > 0) out << pplay::tr("Files") << ": " << catalog.files << "\n";
        if (!catalog.provenance.empty()) out << pplay::tr("Catalog sources") << ": "
                                             << encoding::fix(catalog.provenance) << "\n";
    }
    std::ostringstream ratings;
    if (catalog.imdbRating > 0.0) {
        ratings << "IMDb: " << std::fixed << std::setprecision(1) << catalog.imdbRating;
    }
    if (catalog.kinopoiskRating > 0.0) {
        if (!ratings.str().empty()) ratings << "\n";
        ratings << pplay::tr("Kinopoisk") << ": " << std::fixed << std::setprecision(2)
                << catalog.kinopoiskRating;
    }
    catalogRatings = ratings.str();
    for (const auto &identifier : identifiers) {
        std::string label = identifier.provider == "imdb" ? pplay::tr("IMDb") :
                            identifier.provider == "kinopoisk" ? pplay::tr("Kinopoisk") :
                            identifier.provider;
        if (identifier.provider != "imdb" && identifier.provider != "kinopoisk") {
            std::transform(label.begin(), label.end(), label.begin(), [](unsigned char ch) {
                return static_cast<char>(std::toupper(ch));
            });
        }
        out << label << ": " << encoding::fix(identifier.value) << "\n";
    }
    if (!categories.empty()) {
        out << pplay::tr("Categories") << ": ";
        for (size_t i = 0; i < categories.size(); ++i) {
            if (i) out << ", ";
            out << encoding::fix(pplay::tr(pplay::P2PlayListUi::catalogTagTranslationKey(categories[i])));
        }
        out << "\n";
    }
    if (libraryTorrent) {
        const std::string hash = pplay::P2Play::catalogRecordHashForDetails(file.path);
        if (!hash.empty()) out << pplay::tr("Infohash") << ": " << hash << "\n";
    }
    const std::string metadata = out.str();
    if (catalogEntry) {
        if (!catalog.description.empty()) {
            details = metadata + (metadata.empty() ? "" : "\n") + encoding::fix(catalog.description);
        } else {
            details = metadata;
        }
    } else if (!metadata.empty()) {
        const std::string &base = fileInfoDetails;
        size_t insertion = 0;
        size_t lineStart = 0;
        const std::vector<std::string> basicLabels = {
            pplay::tr("Duration") + ":", pplay::tr("Size") + ":",
            pplay::tr("Bitrate") + ":", pplay::tr("Format") + ":"
        };
        while (lineStart < base.size()) {
            const size_t lineEnd = base.find('\n', lineStart);
            const size_t end = lineEnd == std::string::npos ? base.size() : lineEnd;
            const std::string currentLine = base.substr(lineStart, end - lineStart);
            if (std::any_of(basicLabels.begin(), basicLabels.end(), [&](const std::string &label) {
                    return currentLine.compare(0, label.size(), label) == 0;
                })) insertion = lineEnd == std::string::npos ? end : lineEnd + 1;
            if (lineEnd == std::string::npos) break;
            lineStart = lineEnd + 1;
        }
        details = base.substr(0, insertion);
        if (!details.empty() && details.back() != '\n') details += "\n";
        details += metadata;
        if (insertion < base.size()) details += "\n";
        details += base.substr(insertion);
    }

    if (updatePoster) {
        auto insertCatalogPoster = [&](const std::string &key) {
            auto existing = std::find(posterUrls.begin(), posterUrls.end(), key);
            if (existing != posterUrls.end()) {
                const size_t existingIndex = static_cast<size_t>(std::distance(posterUrls.begin(), existing));
                if (existingIndex < filePosterCount) return; // already present as file-attached artwork
                posterUrls.erase(existing);
            }
            const bool serverSelectedArtwork = catalog.posterSource == "client" ||
                catalog.posterSource == "probe" ||
                c2d::Utility::startWith(catalog.posterSource, "torrent:") ||
                c2d::Utility::startWith(catalog.posterSource, "embedded:");
            const size_t index = serverSelectedArtwork ? 0 :
                pplay::DetailsPosterOrder::catalogPosterInsertIndex(
                    libraryTorrent, filePosterCount, posterUrls.size());
            posterUrls.insert(posterUrls.begin() + static_cast<std::vector<std::string>::difference_type>(index), key);
        };
    
        if (!catalog.posterBytes.empty() && !catalog.posterCacheKey.empty()) {
            std::string cacheError;
            if (pplay::PosterCache::store(catalog.posterCacheKey, catalog.posterBytes, &cacheError)) {
                failedPosters.erase(catalog.posterCacheKey);
                insertCatalogPoster(catalog.posterCacheKey);
            } else {
                posterError = cacheError;
            }
        } else if (!catalog.posterCacheKey.empty() &&
                   (catalog.posterCacheKey.rfind("https://", 0) == 0 ||
                    !pplay::PosterCache::find(catalog.posterCacheKey).empty())) {
            // Cached metadata retains only the image key; the bytes remain on disk.
            // A provider URL is HTTPS-only and PosterLoader stores its image on disk.
            failedPosters.erase(catalog.posterCacheKey);
            insertCatalogPoster(catalog.posterCacheKey);
        } else if (!catalog.posterError.empty()) {
            posterError = catalog.posterError;
        }
    
        const std::string wanted = nextPoster();
        if (wanted != shownPoster) hidePoster();
        posterUrl = wanted;
        loader->request(posterUrl == shownPoster ? "" : posterUrl, file.path);
    }

    layout();
}

#endif

void DetailsView::onPointerDown(const Vector2f &position) {
    pointerDown = true;
    pointerDragging = false;
    pointerStart = pointerLast = position;
}

void DetailsView::onPointerMove(const Vector2f &position) {
    if (!pointerDown) return;
    float dy = position.y - pointerLast.y;
    pointerDragging = pointerDragging || std::fabs(position.y - pointerStart.y) > 12 * main->getScaling().y;
    if (pointerDragging) scrollBy(-dy);
    pointerLast = position;
}

void DetailsView::cancelPointer() {
    pointerDown = pointerDragging = false;
}

DetailsView::Action DetailsView::onPointerUp(const Vector2f &) {
    if (!pointerDown) return Action::None;
    const bool dragged = pointerDragging;
    pointerDown = pointerDragging = false;
    if (dragged) return Action::None;

    // A tap on the details pane focuses it; actions are available from the
    // selected file's context menu rather than a permanent shortcut strip.
    if (!focused) return Action::Panel;
    button = -1;
    hints->setFocus(-1);
    return Action::None;
}

void DetailsView::setPanelRect(const FloatRect &rect, bool reflow) {
    setPosition(rect.left, rect.top);
    setSize(rect.width, rect.height);
    // Keep the clipping viewport in sync while the panel moves, but defer text
    // wrapping and glyph-geometry rebuilds until the tween has finished.
    if (reflow) {
        layout();
    } else {
        updateViewport();
    }
}

void DetailsView::setFocused(bool value) {
    if (focused == value) {
        return;
    }
    focused = value;
    main->getFiler()->setDetailsPanelFocus(value);
    // Temporarily move every miniature left for the expanded panel and restore its previous position.
    main->getPlayer()->alignMiniatureWithPanel(focused);
    // marks changed meanwhile: listed again
    bool requestFolderMarks = true;
#ifdef __P2PLAY__
    requestFolderMarks = pplay::Io::get()->getDeviceType(file.path) != pplay::Io::DeviceType::P2Play ||
                         pplay::P2Play::isLibraryDirectoryPath(file.path);
#endif
    if (focused && file.type == Io::Type::Directory && !Filer::isPlaceholder(file) &&
        file.name != ".." && requestFolderMarks) {
        pplay::FolderMarks::request(file, true);
    }
    button = -1;
    scrollState.setOffset(0.0f);
    scrollShown = 0.0f;
    hints->setButtons(false);
    hints->setVisibility(Visibility::Hidden, false);
    updateHints();
    layout();
}

void DetailsView::updateHints() {
    bool empty = Filer::isPlaceholder(file);
#ifdef __P2PLAY__
    const bool untrackedP2Play = pplay::Io::get() != nullptr &&
        pplay::Io::get()->getDeviceType(file.path) == pplay::Io::DeviceType::P2Play &&
        !pplay::P2Play::isLibraryFilePath(file.path);
#endif
    std::string open = file.type == Io::Type::Directory ? "Open" : "Play";
    bool resume = false, watched = false;
    // a kept position: where it goes on
    if (file.type == Io::Type::File && !empty
#ifdef __P2PLAY__
        && !untrackedP2Play
#endif
    ) {
        double position = pplay::TorrServe::keptPosition(file.path,
            main->getConfig()->getOption(OPT_TS_PROGRESS)->getInteger());
#ifdef __P2PLAY__
        auto *io = pplay::Io::get();
        if (io != nullptr && io->getDeviceType(file.path) == pplay::Io::DeviceType::P2Play &&
            pplay::P2Play::isLibraryFilePath(file.path)) {
            pplay::P2Play::PlaybackProgress progress;
            const bool available = pplay::P2Play::cachedTorrentFileProgress(file.path, &progress);
            const double local = pplay::Utility::watchLaterPosition(io->streamUrl(file.path));
            const int mode = main->getConfig()->getOption(OPT_TS_PROGRESS)->getInteger();
            if (mode == 0) position = local;
            else if (mode == 2) position = available && progress.position > 0 ? progress.position : local;
            else position = local > 0 ? local : (available ? progress.position : 0);
        }
#endif
        watched = isWatched(file, position);
        if (position >= 10 && !watched) {
            resume = true;
            int t = (int) position;
            char time[32];
            if (t >= 3600) {
                snprintf(time, sizeof(time), "%d:%02d:%02d", t / 3600, t / 60 % 60, t % 60);
            } else {
                snprintf(time, sizeof(time), "%d:%02d", t / 60, t % 60);
            }
            open = pplay::tr("Continue from") + " " + time;
        }
    }
    bool resettable = isResettable(file);
#ifdef __P2PLAY__
    resettable = resettable && !untrackedP2Play;
#endif
#ifdef __P2PLAY__
    const bool removableP2PlayTorrent = !pplay::P2Play::removeTorrentAction(file.path).empty();
    const bool refreshableP2PlayTorrent = removableP2PlayTorrent;
#endif

    std::vector<KeyHints::Hint> list;
    auto add = [&list](unsigned int keys, const std::string &action, Action id, bool off = false) {
        list.push_back({keys, action, (int) id, off});
    };
    // the action first, the navigation, the reset last
    if (focused) {
        if (!empty) {
            add(Input::A, open, Action::Open);
        }
#ifdef __P2PLAY__
        if (removableP2PlayTorrent) {
            add(0, "Search poster…", Action::SearchP2PlayPoster);
            if (catalogCanDeleteTorrentPoster) {
                add(0, "Delete poster", Action::DeleteP2PlayPoster);
            }
            add(0, "Set tag…", Action::SetP2PlayMark);
            add(0, "Edit title…", Action::EditP2PlayTitle);
            add(0, "Edit tag…", Action::EditP2PlayMark);
            add(0, "Remove from library…", Action::RemoveP2PlayTorrent);
        }
        if (refreshableP2PlayTorrent) {
            add(0, "Update metadata", Action::RefreshMetadata);
        }
        if (file.type == Io::Type::File && pplay::P2Play::isLibraryFilePath(file.path) &&
            file.mediaInfo.p2playHasCover && file.mediaInfo.p2playCanSetTorrentPoster) {
            add(0, "Set as torrent poster", Action::SetTorrentPoster);
        }
#endif
        // buttons only (no key)
        if (resume) {
            add(0, "Start over", Action::StartOver);
        }
        if (playing) {
            add(Input::X, "Player", Action::Player);
            add(0, "Move miniature", Action::MoveMiniature);
        }
        add(Input::B, "Back", Action::Files);
        if (resettable) {
            add(Input::Y, "Reset progress", Action::Reset);
        }
        if (file.type == Io::Type::File && !empty
#ifdef __P2PLAY__
            && !untrackedP2Play
#endif
            && !watched && pplay::Utility::isMedia(file)) {
            add(resettable ? 0u : static_cast<unsigned int>(Input::Y), "Mark watched", Action::Watched);
        }
        // a directory: its files listed in a thread, the buttons once known
        bool requestFolderMarks = true;
#ifdef __P2PLAY__
        requestFolderMarks = pplay::Io::get()->getDeviceType(file.path) != pplay::Io::DeviceType::P2Play ||
                             pplay::P2Play::isLibraryDirectoryPath(file.path);
#endif
        if (file.type == Io::Type::Directory && !empty && file.name != ".." && requestFolderMarks) {
            pplay::FolderMarks::request(file);
            pplay::FolderMarks::State folder = pplay::FolderMarks::stateOf(file.path);
            if (folder.marked > 0) {
                add(0, "Reset folder progress", Action::ResetFolder);
            }
            if (folder.unwatched > 0) {
                add(0, "Mark folder watched", Action::WatchedFolder);
            }
        }
        // a copy: saved, its part (of all the files of a directory), stopped, removed
        bool network = pplay::Saved::canSave(file);
        if (!empty && file.name != ".." && (network || pplay::Saved::isInside(file.path))) {
            pplay::Saved::State state = pplay::Saved::stateOf(file.path);
            if (network) {
                std::vector<c2d::Io::File> files;
                bool listed = file.type != Io::Type::Directory || pplay::FolderMarks::allFiles(file.path, &files);
                if (file.type != Io::Type::Directory) {
                    files.push_back(file);
                }
                int64_t done = 0, total = 0;
                bool all = state.complete || (listed && pplay::Saved::progressOf(files, &done, &total));
                std::string label = state.pending > 0 ? pplay::tr("Saving")
                                                      : pplay::tr(file.type == Io::Type::Directory ? "Save folder" : "Save");
                if (all && state.pending == 0) {
                    add(0, "Saved fully", Action::None, true);
                } else {
                    if (total > 0 && (done > 0 || state.pending > 0)) {
                        char percent[16];
                        snprintf(percent, sizeof(percent), " %d%%", (int) std::min<int64_t>(99, done * 100 / total));
                        label += percent;
                    }
                    add(0, label, Action::Save);
                }
            }
            if (state.pending > 0) {
                add(0, "Cancel saving", Action::CancelSaving);
            } else if (state.saved > 0 || state.failed) {
                add(0, "Delete saved", Action::Unsave);
            }
        }
        // playlists: the list ones, their entries, the rest
        if (!empty && file.name != "..") {
            if (pplay::Playlists::isPlaylist(file.path)) {
                add(0, "Rename", Action::RenamePlaylist);
                add(0, "Delete", Action::DeletePlaylist);
            } else {
                add(0, "Add to playlist", Action::AddToPlaylist);
                if (pplay::Playlists::isPlaylist(main->getFiler()->getPath())) {
                    add(0, "Remove from playlist", Action::RemoveFromPlaylist);
                }
            }
        }
    } else if (picking) {
        add(Input::Up | Input::Down, "Select", Action::None);
        if (!empty) {
            add(Input::A, file.type == Io::Type::Directory ? "Open" : "Attach", Action::Open);
        }
        add(Input::B, "Back", Action::Parent);
        add(Input::X, "cancel", Action::None);
    } else {
        if (!empty) {
            add(Input::A, open, Action::Open);
        }
        // Torrent management actions live in the Details panel, not the file list.
        add(Input::Right, "Details", Action::Panel);
        add(Input::Up | Input::Down, "Select", Action::None);
        add(Input::B, "Back", Action::Parent);
        add(Input::Left, "Menu", Action::Menu);
        if (playing) {
            add(Input::X, "Player", Action::Player);
            add(0, "Move miniature", Action::MoveMiniature);
        }
        if (resettable) {
            add(Input::Y, "Reset progress", Action::Reset);
        } else if (file.type == Io::Type::File && !Filer::isPlaceholder(file) && pplay::Utility::isMedia(file)) {
            add(Input::Y, "Mark watched", Action::Watched);
        }
    }
    hints->setHints(list);
    if (button >= hints->count()) {
        button = hints->count() - 1;
    }
    // the focused one turned off: the next, else the previous
    if (hints->isOff(button)) {
        int next = hints->usable(button, 1);
        button = next >= 0 ? next : hints->usable(button, -1);
    }
    hints->setFocus(button);
}

std::vector<DetailsView::ContextAction> DetailsView::getContextActions() {
    const bool wasFocused = focused;
    const int previousButton = button;
    focused = true;
    updateHints();
    const std::vector<KeyHints::Hint> available = hints->getHints();

    focused = wasFocused;
    button = previousButton;
    updateHints();

    std::vector<ContextAction> result;
    result.reserve(available.size());
    for (const auto &hint : available) {
        const Action action = static_cast<Action>(hint.id);
        if (action == Action::None || action == Action::Files ||
            action == Action::Parent || action == Action::Menu ||
            action == Action::Panel || hint.action == "Back") {
            continue;
        }
        result.push_back({action, hints->glyphsAreVisible() ? hint.keys : 0u,
                          pplay::tr(hint.action), !hint.off});
    }
    return result;
}

bool DetailsView::glyphsAreVisible() const {
    return hints != nullptr && hints->glyphsAreVisible();
}

#ifdef __P2PLAY__
bool DetailsView::requestSetTorrentPoster() {
    if (file.type != Io::Type::File || !pplay::P2Play::isLibraryFilePath(file.path) ||
        !file.mediaInfo.p2playHasCover || !file.mediaInfo.p2playCanSetTorrentPoster) return false;
    const std::string hash = pplay::P2Play::catalogRecordHashForDetails(file.path);
    if (hash.empty()) return false;
    catalogRequestPath = file.path;
    catalogRequestHash = hash;
    catalogRequestTagsOnly = true;
    auto *io = pplay::Io::get();
    catalogRequestTimeout = io != nullptr ? io->networkTimeout(file.path) : 15;
    catalogSetTorrentPosterRequested = true;
    catalogPending = true;
    catalogRequestClock.restart();
    return true;
}

bool DetailsView::requestDeleteTorrentPoster() {
    if (!catalogCanDeleteTorrentPoster || pplay::P2Play::removeTorrentAction(file.path).empty()) return false;
    const std::string hash = pplay::P2Play::catalogRecordHashForDetails(file.path);
    if (hash.empty()) return false;
    catalogRequestPath = file.path;
    catalogRequestHash = hash;
    catalogRequestTagsOnly = true;
    auto *io = pplay::Io::get();
    catalogRequestTimeout = io != nullptr ? io->networkTimeout(file.path) : 15;
    catalogDeleteTorrentPosterRequested = true;
    catalogPending = true;
    catalogRequestClock.restart();
    return true;
}

bool DetailsView::requestCatalogMetadataRefresh() {
    if (pplay::P2Play::catalogRecordHashForDetails(file.path).empty()) return false;
    catalogMetadataRefreshPending = true;
    catalogMetadataRefreshRequested = true;
    catalogProviderRefreshQueued = false;
    const std::string baseCacheKey =
        pplay::P2Play::catalogDetailsCacheKey(file.path, catalogRequestHash);
    const std::string cacheKey = baseCacheKey +
        (catalogRequestTagsOnly ? "\n:library" : "\n:catalog");
    std::shared_ptr<pplay::P2Play::CatalogDetails> cachedDetails;
    catalogMetadataRefreshBaseline = 0;
    if (!baseCacheKey.empty() && catalogDetailsCache.get(cacheKey, &cachedDetails) &&
        cachedDetails) {
        catalogMetadataRefreshBaseline = cachedDetails->metadataUpdated;
    }
    // A forced provider refresh must not let a stale details snapshot reappear
    // from the LRU when this torrent is opened again.
    catalogDetailsCache.erase(cacheKey);
    catalogMetadataRefreshClock.restart();
    if (catalogWorker == nullptr && !catalogPending) {
        catalogPending = true;
        catalogRequestClock.restart();
    }
    return true;
}

#endif

void DetailsView::showPoster(c2d::Texture *texture) {
    if (texture == nullptr) return;
    if (texture == posterTexture) return;
    poster->setTexture(placeholder, true);
    Texture *oldPoster = posterTexture;
    posterTexture = nullptr;
    if (oldPoster != nullptr) delete oldPoster;
    posterTexture = texture;
    poster->setTexture(posterTexture, true);
    poster->setVisibility(Visibility::Visible, true);
#ifdef __P2PLAY__
    posterPlaceholder->setVisibility(Visibility::Hidden);
    posterPlaceholderText->setVisibility(Visibility::Hidden);
#endif
    posterFrame->setVisibility(Visibility::Visible);
    shownPoster = posterUrl;
    posterError.clear();
    layout();
}

void DetailsView::hidePoster() {
    poster->setVisibility(Visibility::Hidden);
    if (posterTexture != nullptr) {
        // Sprite keeps a non-owning pointer. Detach it before releasing the texture.
        poster->setTexture(placeholder, true);
        Texture *ownedPoster = posterTexture;
        posterTexture = nullptr;
        delete ownedPoster;
    }
    shownPoster.clear();
    layout();
}

void DetailsView::updateViewport() {
    const Vector2f scaling = main->getScaling();
    const float margin = MARGIN * scaling.x;
    const float top = MARGIN * scaling.y;

    // The viewport and its clipping bounds are cheap to update every frame;
    // the text layout itself is deliberately not part of this operation.
    const float limit = main->getSize().y - margin - getPosition().y;
    const float viewHeight = std::max(1.0f, limit - top);
    contentTop = top;
    view->setPosition(0, 0);
    view->setSize(getSize().x, viewHeight + top);
    content->setSize(getSize().x, contentHeight);
    updateScroll();
}

void DetailsView::layout() {
    const float margin = MARGIN * main->getScaling().x;
    const float width = getSize().x - margin * 2;
    const float gap = margin / 2;
    updateViewport();

    // title, the poster with the details right of it (narrow) or below
    float y = 0;
    title->setString(pplay::TextWrap::wrap(main->getFont(), title->getCharacterSize(), heading, width, false));
    title->setPosition(margin, y);
    if (!heading.empty()) {
        y += title->getLocalBounds().top + title->getLocalBounds().height + gap;
    }
    float x = margin, detailsWidth = width, detailsY = y, bottom = y;
    float posterWidth = 0.0f, posterHeight = 0.0f;
    const bool hasPoster = posterTexture != nullptr;
#ifdef __P2PLAY__
    const bool showPosterPlaceholder = !hasPoster && !catalogRequestHash.empty();
#endif
    if (hasPoster) {
        Vector2f tex = {(float) posterTexture->getTextureSize().x, (float) posterTexture->getTextureSize().y};
        float scale = std::min(1.0f, width / tex.x);
        if (!focused) scale = std::min(scale, width * POSTER_HEIGHT / tex.y);
        Vector2f size = {static_cast<float>(std::round(tex.x * scale)), static_cast<float>(std::round(tex.y * scale))};
        posterWidth = size.x;
        posterHeight = size.y;
        poster->setSize(size);
        posterFrame->setSize(size);
        poster->setPosition(margin, y);
        posterFrame->setPosition(margin, y);
        posterFrame->setVisibility(Visibility::Visible);
#ifdef __P2PLAY__
        posterPlaceholder->setVisibility(Visibility::Hidden);
        posterPlaceholderText->setVisibility(Visibility::Hidden);
#endif
#ifdef __P2PLAY__
    } else if (showPosterPlaceholder) {
        posterWidth = std::round(width * 0.32f);
        posterHeight = std::round(posterWidth * 1.5f);
        const Vector2f size{posterWidth, posterHeight};
        posterPlaceholder->setSize(size);
        posterPlaceholder->setPosition(margin, y);
        posterPlaceholder->setVisibility(Visibility::Visible);
        posterFrame->setSize(size);
        posterFrame->setPosition(margin, y);
        posterFrame->setVisibility(Visibility::Visible);
        posterPlaceholderText->setString(pplay::TextWrap::wrap(
            main->getFont(), posterPlaceholderText->getCharacterSize(), pplay::tr("No poster"),
            std::max(1.0f, posterWidth - gap)));
        FloatRect placeholderBounds = posterPlaceholderText->getLocalBounds();
        posterPlaceholderText->setPosition(
            margin + (posterWidth - placeholderBounds.width) * 0.5f - placeholderBounds.left,
            y + (posterHeight - placeholderBounds.height) * 0.5f - placeholderBounds.top);
        posterPlaceholderText->setVisibility(Visibility::Visible);
    } else {
        posterFrame->setVisibility(Visibility::Hidden);
#ifdef __P2PLAY__
        posterPlaceholder->setVisibility(Visibility::Hidden);
        posterPlaceholderText->setVisibility(Visibility::Hidden);
#endif
    }
#else
    } else {
        posterFrame->setVisibility(Visibility::Hidden);
    }
#endif

    float ratingBottom = y;
#ifdef __P2PLAY__
    if (!catalogRatings.empty() && posterWidth > 0.0f) {
        catalogRatingsText->setString(pplay::TextWrap::wrap(
            main->getFont(), catalogRatingsText->getCharacterSize(), catalogRatings, posterWidth));
        catalogRatingsText->setPosition(margin, y + posterHeight + gap);
        catalogRatingsText->setVisibility(Visibility::Visible);
        const FloatRect ratingBounds = catalogRatingsText->getLocalBounds();
        ratingBottom = y + posterHeight + gap + ratingBounds.top + ratingBounds.height;
    } else {
        catalogRatingsText->setString("");
        catalogRatingsText->setVisibility(Visibility::Hidden);
    }
#endif

    if (posterWidth > 0.0f) {
        if (posterWidth <= width * POSTER_SIDE) {
            x = margin + posterWidth + margin;
            detailsWidth = width - posterWidth - margin;
            bottom = std::max(y + posterHeight, ratingBottom);
        } else {
            detailsY = std::max(y + posterHeight, ratingBottom) + gap;
            bottom = detailsY;
        }
    }
    std::string text = details;
    if (!posterError.empty()) {
        text += (text.empty() ? "" : "\n") + pplay::tr("Poster") + ": " + posterError;
    }
#ifdef __P2PLAY__
    text = pplay::FilerDetailsServiceHelp::append(
        std::move(text), pplay::P2Play::serviceEntryHelp(file.path), focused);
#endif
    detailsText->setString(pplay::TextWrap::wrap(main->getFont(), detailsText->getCharacterSize(), text, detailsWidth));
    detailsText->setPosition(x, detailsY);
    if (!text.empty()) {
        FloatRect bounds = detailsText->getLocalBounds();
        bottom = std::max(bottom, detailsY + bounds.top + bounds.height);
    }
    // the last line descenders
    contentHeight = bottom + (float) detailsText->getCharacterSize() * 0.4f;
    content->setSize(getSize().x, contentHeight);
    scrollBy(0);
}

bool DetailsView::scrollWheelAt(const Vector2f &position, int vertical) {
    if (vertical == 0 || view == nullptr || !view->isVisible()) return false;
    const auto pointer = pplay::PointerTransform::fromParent(position).child(*this);
    if (!pointer.child(*view).contains(*view)) return false;
    scrollState.configure(contentHeight, view->getSize().y - contentTop);
    if (!scrollState.canScroll(1.0f)) return false;
    const float previous = scrollState.offset();
    scrollBy(-static_cast<float>(vertical) * std::max(24.0f, 3.0f * main->getFontSize(Main::FontSize::Medium)));
    return std::fabs(scrollState.offset() - previous) > 0.1f;
}

void DetailsView::scrollBy(float delta) {
    scrollState.configure(contentHeight, view->getSize().y - contentTop);
    scrollState.scrollBy(delta);
    updateScroll();
}

void DetailsView::updateScroll() {
    const float viewHeight = view->getSize().y - contentTop;
    scrollState.configure(contentHeight, viewHeight);
    content->setPosition(0, contentTop - std::round(scrollShown));
    if (!scrollState.canScroll(1.0f)) {
        scrollBar->setVisibility(Visibility::Hidden);
        return;
    }
    const float barHeight = scrollState.thumbExtent(viewHeight, 24.0f * main->getScaling().y);
    scrollBar->setSize(scrollBar->getSize().x, barHeight);
    scrollBar->setPosition(getSize().x - MARGIN * main->getScaling().x / 2,
        contentTop + scrollState.thumbOffset(viewHeight, barHeight, scrollShown));
    scrollBar->setVisibility(Visibility::Visible);
}

DetailsView::Action DetailsView::onKeys(unsigned int keys) {
    if (keys & Input::B) return Action::Files;
    if (keys & (Input::LB | Input::RB)) return Action::Menu;
    if (keys & Input::X) return Action::Player;
    if (keys & Input::Y) return Action::Reset;

    scrollState.configure(contentHeight, view->getSize().y - contentTop);
    const float max = scrollState.maxOffset();
    const float step = std::max((view->getSize().y - contentTop) * 0.35f,
                                static_cast<float>(detailsText->getCharacterSize()) * 3.0f);
    if (keys & Input::Up) {
        scrollBy(-step);
    } else if (keys & (Input::Down | Input::Right)) {
        if (scrollState.offset() < max - 0.5f) scrollBy(step);
    } else if (keys & Input::Left) {
        return Action::Files;
    } else if (keys & Input::A) {
        // Filer handles the select key and opens the context menu on long press.
        return Action::None;
    }
    return Action::None;
}

void DetailsView::onUpdate() {
    float dt = frameClock.restart().asSeconds();
#ifdef __P2PLAY__
    pollCatalogDetails();
#endif

    Texture *texture = nullptr;
    std::string error;
    float width = getSize().x - MARGIN * main->getScaling().x * 2;
    if (loader->poll({(int) width, (int) width * 3}, &texture, &error)) {
        if (texture != nullptr) {
            showPoster(texture);
        } else {
            failedPosters.insert(posterUrl);
            std::string next = nextPoster();
            if (!next.empty()) {
                posterUrl = next;
                loader->request(posterUrl, file.path);
            } else {
                posterError = error;
                layout();
            }
        }
    }

    if (pplay::FolderMarks::generation() != folderGeneration) {
        folderGeneration = pplay::FolderMarks::generation();
        if (focused && file.type == Io::Type::Directory) updateHints();
    }

    Player *player = main->getPlayer();
    bool nowPlaying = !player->getMpv()->isStopped();
    bool nowShown = player->isVisible() && !player->isFullscreen();
    if (nowPlaying != playing || nowShown != playerShown) {
        playing = nowPlaying;
        playerShown = nowShown;
        updateHints();
        hintsClock.restart();
    } else if (!player->isFullscreen()
               && (pplay::TorrServe::viewedGeneration() != viewedGeneration
                   || (pplay::Saved::generation() != savedGeneration && hintsClock.getElapsedTime().asSeconds() >= 0.3f)
                   || (playing && hintsClock.getElapsedTime().asSeconds() >= 2 && player->isPlaying(file.path)))) {
        // its position saved meanwhile ("Continue from"), the TorrServer marks
        viewedGeneration = pplay::TorrServe::viewedGeneration();
        savedGeneration = pplay::Saved::generation();
        hintsClock.restart();
        updateHints();
    }

    const float targetScroll = scrollState.offset();
    if (scrollShown != targetScroll) {
        scrollShown += (targetScroll - scrollShown) * std::min(1.0f, dt * 14);
        if (std::fabs(targetScroll - scrollShown) < 0.5f) {
            scrollShown = targetScroll;
        }
        updateScroll();
    }

    posterFrame->setOutlineColor(COLOR_ACCENT);
    scrollBar->setFillColor(focused && button < 0 ? COLOR_ACCENT : Color(255, 255, 255, 60));

    Rectangle::onUpdate();
}
