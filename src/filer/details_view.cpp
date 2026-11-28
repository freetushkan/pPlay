//
// Filer details panel.
//

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <sstream>
#include <atomic>

#include "main.h"
#include "worker.h"
#include "io.h"
#include "p2play.h"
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
#include "details_view.h"
#include "folder_marks.h"
#include "text_wrap.h"
#include "utility.h"
#include "torrserve.h"
#include "saved.h"
#include "playlists.h"
#include "media_info.h"

using namespace c2d;

struct CatalogDetailsJob {
    std::string path, hash;
    int timeout = 15;
    unsigned int generation = 0;
    pplay::P2Play::CatalogDetails details;
    std::string error;
    bool ok = false;
    std::atomic<bool> done{false};
};

namespace {
    int loadCatalogDetails(void *data) {
        auto *job = static_cast<CatalogDetailsJob *>(data);
        job->ok = pplay::P2Play::getCatalogDetails(job->path, job->hash, job->timeout,
                                                   &job->details, &job->error);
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

    detailsText = new C2DText("", main->getFontSize(Main::FontSize::Small), main->getFont());
    detailsText->setFillColor(COLOR_FONT);
    content->add(detailsText);

    scrollBar = new RectangleShape(Vector2f{bar, 1});
    scrollBar->setVisibility(Visibility::Hidden);
    DetailsView::add(scrollBar);


    separator = new RectangleShape(Vector2f{rect.width - margin * 2, std::max(1.0f, main->getScaling().y)});
    separator->setFillColor(Color(255, 255, 255, 50));
    DetailsView::add(separator);

    hints = new KeyHints(main, rect.width - margin * 2);
    DetailsView::add(hints);
}

DetailsView::~DetailsView() {
    delete (catalogWorker); // joins the outstanding HTTP request
    catalogWorker = nullptr;
    delete (catalogJob);
    catalogJob = nullptr;
    delete (loader);
    delete (posterTexture);
    delete (placeholder);
}

bool DetailsView::isResettable(const MediaFile &file) {
    return file.type == Io::Type::File && !Filer::isPlaceholder(file)
           && (pplay::Utility::isWatchLaterExist(pplay::TorrServe::toStreamUrl(file.path))
               || pplay::TorrServe::isFileViewed(file.path));
}

bool DetailsView::isWatched(const MediaFile &file, double position) {
    std::string url = pplay::TorrServe::toStreamUrl(file.path);
    long duration = file.mediaInfo.duration;
    if (pplay::Utility::isWatchLaterExist(url)) {
        return pplay::Utility::isWatchLaterWatched(url)
               || pplay::Utility::isWatchLaterNearEnd(url, (double) duration)
               || pplay::Utility::isNearEnd(position, (double) duration);
    }
    // the server one only: at its end (the player then starts over)
    return duration > 0 && (position >= (double) duration - 30 || pplay::Utility::isNearEnd(position, (double) duration));
}

void DetailsView::setFile(const MediaFile &f) {
    const bool changed = f.path != file.path || f.name != file.name;
    if (changed) {
        scroll = scrollShown = 0;
        posterError.clear();
        ++catalogGeneration;
        catalogPending = false;
        catalogRequestPath.clear();
        catalogRequestHash.clear();
        // looked at: kept by the cleanups
        if (f.type == Io::Type::File) {
            MediaInfo::touch(f);
            pplay::Saved::touch(f.path);
        }
        if (pplay::P2Play::isSearchResultPath(f.path)) {
            catalogRequestHash = pplay::P2Play::searchResultHash(f.path);
            if (!catalogRequestHash.empty()) {
                catalogRequestPath = f.path;
                auto *io = pplay::Io::get();
                catalogRequestTimeout = io != nullptr ? io->networkTimeout(f.path) : 15;
                catalogPending = true;
                catalogRequestClock.restart();
            }
        }
    }
    file = f;
    pplay::DetailsInfo info = pplay::DetailsInfo::of(file);
    heading = info.title;
    details = info.details;
    // the file own cover, the directory one, the torrent one: the next one if it fails
    posterUrls.clear();
    // offline: the cached ones only (local pictures too), nothing asked from the network
    bool offline = pplay::Offline::isOffline(file.path);
    const bool catalogResult = pplay::P2Play::isSearchResultPath(file.path);
    const std::string p2playCover = catalogResult ? std::string() : pplay::P2Play::coverPath(file.path);
    for (auto &url: {info.cover, p2playCover, file.type == Io::Type::File ? folderCover : "",
                     catalogResult ? std::string() : info.poster}) {
        bool local = c2d::Utility::startWith(url, "dir:") && url.find("://") == std::string::npos;
        if (!url.empty() && (!offline || local || !pplay::PosterCache::find(url).empty())) {
            posterUrls.push_back(url);
        }
    }
    std::string wanted = nextPoster();
    if (wanted != shownPoster) {
        hidePoster();
    }
    posterUrl = wanted;
    loader->request(posterUrl == shownPoster ? "" : posterUrl, file.path);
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

void DetailsView::startCatalogDetails() {
    if (catalogWorker != nullptr || !catalogPending || catalogRequestPath.empty() ||
        catalogRequestHash.empty()) return;
    catalogJob = new CatalogDetailsJob();
    catalogJob->path = catalogRequestPath;
    catalogJob->hash = catalogRequestHash;
    catalogJob->timeout = catalogRequestTimeout;
    catalogJob->generation = catalogGeneration;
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
                             catalogJob->path == file.path &&
                             pplay::P2Play::isSearchResultPath(file.path);
        if (current && catalogJob->ok) {
            applyCatalogDetails(catalogJob->details);
        } else if (current && !catalogJob->error.empty()) {
            pplay::Utility::log(pplay::Utility::LogLevel::Info,
                                "P2Play catalog details: " + catalogJob->error);
        }
        delete catalogJob;
        catalogJob = nullptr;
    }
    // Debounce fast navigation through a search result list before issuing HTTP requests.
    if (catalogWorker == nullptr && catalogPending &&
        catalogRequestClock.getElapsedTime().asMilliseconds() >= 250) {
        startCatalogDetails();
    }
}

void DetailsView::applyCatalogDetails(const pplay::P2Play::CatalogDetails &catalog) {
    if (!catalog.title.empty()) heading = encoding::fix(catalog.title);
    std::ostringstream out;
    const std::string date = catalogDate(catalog.date);
    if (!date.empty()) out << pplay::tr("Published") << ": " << date << "\n";
    if (catalog.size > 0) out << pplay::tr("Size") << ": "
                              << pplay::Utility::formatSize(static_cast<uint64_t>(catalog.size)) << "\n";
    if (catalog.files > 0) out << pplay::tr("Files") << ": " << catalog.files << "\n";
    if (!catalog.provenance.empty()) out << pplay::tr("Catalog sources") << ": "
                                         << encoding::fix(catalog.provenance) << "\n";
    if (!catalog.tags.empty()) {
        out << pplay::tr("Tags") << ": ";
        for (size_t i = 0; i < catalog.tags.size(); ++i) {
            if (i) out << ", ";
            out << encoding::fix(catalog.tags[i]);
        }
        out << "\n";
    }
    const std::string metadata = out.str();
    if (!catalog.description.empty()) {
        details = metadata + (metadata.empty() ? "" : "\n") + encoding::fix(catalog.description);
    } else {
        details = metadata;
    }

    if (!catalog.posterBytes.empty() && !catalog.posterCacheKey.empty()) {
        std::string cacheError;
        if (pplay::PosterCache::store(catalog.posterCacheKey, catalog.posterBytes, &cacheError)) {
            failedPosters.erase(catalog.posterCacheKey);
            posterUrls.insert(posterUrls.begin(), catalog.posterCacheKey);
        } else {
            posterError = cacheError;
        }
    } else if (!catalog.posterError.empty()) {
        posterError = catalog.posterError;
    }

    const std::string wanted = nextPoster();
    if (wanted != shownPoster) hidePoster();
    posterUrl = wanted;
    loader->request(posterUrl == shownPoster ? "" : posterUrl, file.path);
    layout();
}

void DetailsView::onPointerDown(const Vector2f &position) {
    pointerDown = true;
    pointerDragging = false;
    pointerStart = pointerLast = position;
    pointerOnHints = hints->getGlobalBounds().contains(position);
}

void DetailsView::onPointerMove(const Vector2f &position) {
    if (!pointerDown) return;
    float dy = position.y - pointerLast.y;
    if (!pointerOnHints) {
        pointerDragging = pointerDragging || std::fabs(position.y - pointerStart.y) > 12 * main->getScaling().y;
        if (pointerDragging) scrollBy(-dy);
    }
    pointerLast = position;
}

void DetailsView::cancelPointer() {
    pointerDown = pointerDragging = pointerOnHints = false;
}

DetailsView::Action DetailsView::onPointerUp(const Vector2f &position) {
    if (!pointerDown) return Action::None;
    const bool hintsArea = pointerOnHints || hints->getGlobalBounds().contains(position);
    const bool dragged = pointerDragging;
    pointerDown = pointerDragging = pointerOnHints = false;
    if (dragged) return Action::None;

    if (!hintsArea) {
        // The information area behaves like Right from the file list: enter the details
        // panel, but keep the text area focused so it can be read / scrolled.
        if (!focused) {
            return Action::Panel;
        }
        button = -1;
        hints->setFocus(-1);
        return Action::None;
    }

    const int hit = hints->indexAt(position);
    if (!focused) {
        // The first tap enters button mode and transfers focus to the action
        // that was actually clicked. "Details" becomes the text/content focus.
        const std::string clickedAction = hit >= 0 && !hints->isOff(hit)
                                          ? hints->actionAt(hit) : std::string();
        setFocused(true);
        if (clickedAction == "Details") {
            button = -1;
        } else {
            button = hints->indexOfAction(clickedAction);
            if (button < 0) {
                button = hints->usable(0, 1);
            }
        }
        hints->setFocus(button);
        return Action::None;
    }

    if (hit >= 0 && !hints->isOff(hit)) {
        if (hit != button) {
            // First click on another button only moves the focus.
            button = hit;
            hints->setFocus(button);
            return Action::None;
        }
        // The same button is already focused: the second click activates it.
        return (Action) hints->idAt(button);
    }

    return Action::None;
}

void DetailsView::setFocused(bool value) {
    if (focused == value) {
        return;
    }
    focused = value;
    // marks changed meanwhile: listed again
    if (focused && file.type == Io::Type::Directory && !Filer::isPlaceholder(file) && file.name != "..") {
        pplay::FolderMarks::request(file, true);
    }
    button = -1;
    scroll = 0;
    hints->setButtons(focused);
    updateHints();
    layout();
    // nothing to scroll: the buttons at once
    if (focused && contentHeight <= view->getSize().y - contentTop + 0.5f && hints->count() > 0) {
        button = hints->usable(0, 1);
        hints->setFocus(button);
    }
}

void DetailsView::updateHints() {
    bool empty = Filer::isPlaceholder(file);
    std::string open = file.type == Io::Type::Directory ? "Open" : "Play";
    bool resume = false, watched = false;
    // a kept position: where it goes on
    if (file.type == Io::Type::File && !empty) {
        double position = pplay::TorrServe::keptPosition(file.path, main->getConfig()->getOption(OPT_TS_PROGRESS)->getInteger());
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

    std::vector<KeyHints::Hint> list;
    auto add = [&list](unsigned int keys, const std::string &action, Action id, bool off = false) {
        list.push_back({keys, action, (int) id, off});
    };
    // the action first, the navigation, the reset last
    if (focused) {
        if (!empty) {
            add(Input::A, open, Action::Open);
        }
        if (!pplay::P2Play::removeTorrentAction(file.path).empty()) {
            add(0, "Remove from my library…", Action::RemoveP2PlayTorrent);
        }
        // buttons only (no key)
        if (resume) {
            add(0, "Start over", Action::StartOver);
        }
        if (playing) {
            add(Input::X, "Player", Action::Player);
        }
        add(Input::B, "Back", Action::Files);
        if (resettable) {
            add(Input::Y, "Reset progress", Action::Reset);
        }
        if (file.type == Io::Type::File && !empty && !watched && pplay::Utility::isMedia(file)) {
            add(resettable ? 0 : Input::Y, "Mark watched", Action::Watched);
        }
        // a directory: its files listed in a thread, the buttons once known
        if (file.type == Io::Type::Directory && !empty && file.name != "..") {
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
        add(Input::Right, "Details", Action::Panel);
        add(Input::Up | Input::Down, "Select", Action::None);
        add(Input::B, "Back", Action::Parent);
        add(Input::Left, "Menu", Action::Menu);
        if (playing) {
            add(Input::X, "Player", Action::Player);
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

void DetailsView::showPoster(c2d::Texture *texture) {
    poster->setTexture(placeholder, true);
    delete (posterTexture);
    posterTexture = texture;
    poster->setTexture(posterTexture, true);
    poster->setVisibility(Visibility::Visible, true);
    posterFrame->setVisibility(Visibility::Visible);
    shownPoster = posterUrl;
    posterError.clear();
    layout();
}

void DetailsView::hidePoster() {
    poster->setVisibility(Visibility::Hidden);
    posterFrame->setVisibility(Visibility::Hidden);
    if (posterTexture != nullptr) {
        // Shape::setTexture(nullptr) is a no-op
        poster->setTexture(placeholder, true);
        delete (posterTexture);
        posterTexture = nullptr;
    }
    shownPoster.clear();
}

void DetailsView::layout() {
    Vector2f scaling = main->getScaling();
    float margin = MARGIN * scaling.x;
    // the clock is over the panel (the path line)
    float top = MARGIN * scaling.y;
    float width = getSize().x - margin * 2;
    float gap = margin / 2;

    // fixed bottom: the keys (above the minimized player), a separator
    // (screen heights, the panel is under the path line)
    float limit = main->getSize().y - margin - getPosition().y;
    if (playerShown) {
        limit = main->getSize().y * 0.75f - 16 - gap - getPosition().y;
    }
    hints->setPosition(margin, limit - hints->getHeight());
    float separatorY = hints->getPosition().y - margin * 0.6f;
    separator->setPosition(margin, separatorY);
    float viewHeight = std::max(1.0f, separatorY - margin * 0.6f - top);
    // clipped at the panel edge, the top margin scrolls with the content
    contentTop = top;
    view->setPosition(0, 0);
    view->setSize(getSize().x, viewHeight + top);

    // title, the poster with the details right of it (narrow) or below
    float y = 0;
    title->setString(pplay::TextWrap::wrap(main->getFont(), title->getCharacterSize(), heading, width, false));
    title->setPosition(margin, y);
    if (!heading.empty()) {
        y += title->getLocalBounds().top + title->getLocalBounds().height + gap;
    }
    float x = margin, detailsWidth = width, detailsY = y, bottom = y;
    if (posterTexture != nullptr) {
        Vector2f tex = {(float) posterTexture->getTextureSize().x, (float) posterTexture->getTextureSize().y};
        // focused: the panel width at most; never upscaled
        float scale = std::min(1.0f, width / tex.x);
        if (!focused) {
            scale = std::min(scale, width * POSTER_HEIGHT / tex.y);
        }
        Vector2f size = {std::round(tex.x * scale), std::round(tex.y * scale)};
        poster->setSize(size);
        posterFrame->setSize(size);
        poster->setPosition(margin, y);
        posterFrame->setPosition(margin, y);
        if (size.x <= width * POSTER_SIDE) {
            x = margin + size.x + margin;
            detailsWidth = width - size.x - margin;
        } else {
            detailsY = y + size.y + gap;
        }
        bottom = y + size.y;
    }
    std::string text = details;
    if (!posterError.empty()) {
        text += (text.empty() ? "" : "\n") + pplay::tr("Poster") + ": " + posterError;
    }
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

void DetailsView::scrollBy(float delta) {
    float max = std::max(0.0f, contentHeight - (view->getSize().y - contentTop));
    scroll = std::max(0.0f, std::min(max, scroll + delta));
    updateScroll();
}

void DetailsView::updateScroll() {
    content->setPosition(0, contentTop - std::round(scrollShown));
    float viewHeight = view->getSize().y - contentTop;
    if (contentHeight <= viewHeight + 1) {
        scrollBar->setVisibility(Visibility::Hidden);
        return;
    }
    float barHeight = std::max(viewHeight * viewHeight / contentHeight, 24 * main->getScaling().y);
    float max = contentHeight - viewHeight;
    scrollBar->setSize(scrollBar->getSize().x, barHeight);
    scrollBar->setPosition(getSize().x - MARGIN * main->getScaling().x / 2,
                           contentTop + (viewHeight - barHeight) * std::min(1.0f, scrollShown / max));
    scrollBar->setVisibility(Visibility::Visible);
}

DetailsView::Action DetailsView::onKeys(unsigned int keys) {
    if (keys & Input::B) {
        return Action::Files;
    }
    if (keys & (Input::LB | Input::RB)) {
        return Action::Menu;
    }
    if (keys & Input::X) {
        return Action::Player;
    }
    if (keys & Input::Y) {
        return Action::Reset;
    }

    if (button < 0) {
        float max = std::max(0.0f, contentHeight - (view->getSize().y - contentTop));
        float step = std::max((view->getSize().y - contentTop) * 0.35f, (float) detailsText->getCharacterSize() * 3);
        if ((keys & Input::Right) && hints->count() > 0) {
            button = hints->usable(0, 1);
        } else if (keys & (Input::Down | Input::Right)) {
            // at the end: the buttons
            if (scroll < max - 0.5f) {
                scrollBy(step);
            } else if (hints->count() > 0) {
                button = hints->usable(0, 1);
            }
        } else if (keys & Input::Up) {
            scrollBy(-step);
        } else if (keys & Input::Left) {
            return Action::Files;
        } else if (keys & Input::A) {
            return Action::Open;
        }
    } else {
        if (keys & Input::Up) {
            // the row above, or the content
            button = hints->neighbor(button, -1);
        } else if (keys & Input::Down) {
            int below = hints->neighbor(button, 1);
            button = below >= 0 ? below : button;
        } else if (keys & Input::Left) {
            // the row start: out of the panel
            int left = hints->usable(button - 1, -1);
            if (left < 0 || !hints->sameRow(button, left)) {
                return Action::Files;
            }
            button = left;
        } else if (keys & Input::Right) {
            int right = hints->usable(button + 1, 1);
            button = right >= 0 && hints->sameRow(button, right) ? right : button;
        } else if (keys & Input::A) {
            return (Action) hints->idAt(button);
        }
    }
    hints->setFocus(button);
    return Action::None;
}

void DetailsView::onUpdate() {
    float dt = frameClock.restart().asSeconds();
    pollCatalogDetails();

    Texture *texture;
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
        if (focused && file.type == Io::Type::Directory) {
            updateHints();
            layout();
        }
    }

    Player *player = main->getPlayer();
    bool nowPlaying = !player->getMpv()->isStopped();
    bool nowShown = player->isVisible() && !player->isFullscreen();
    if (nowPlaying != playing || nowShown != playerShown) {
        playing = nowPlaying;
        playerShown = nowShown;
        updateHints();
        layout();
        hintsClock.restart();
    } else if (!player->isFullscreen()
               && (pplay::TorrServe::viewedGeneration() != viewedGeneration
                   || (pplay::Saved::generation() != savedGeneration && hintsClock.getElapsedTime().asSeconds() >= 0.3f)
                   || (playing && hintsClock.getElapsedTime().asSeconds() >= 2 && player->isPlaying(file.path)))) {
        // its position saved meanwhile ("Continue from"), the TorrServer marks
        viewedGeneration = pplay::TorrServe::viewedGeneration();
        savedGeneration = pplay::Saved::generation();
        hintsClock.restart();
        float height = hints->getHeight();
        updateHints();
        if (hints->getHeight() != height) {
            layout();
        }
    }

    if (scrollShown != scroll) {
        scrollShown += (scroll - scrollShown) * std::min(1.0f, dt * 14);
        if (std::fabs(scroll - scrollShown) < 0.5f) {
            scrollShown = scroll;
        }
        updateScroll();
    }

    posterFrame->setOutlineColor(COLOR_ACCENT);
    scrollBar->setFillColor(focused && button < 0 ? COLOR_ACCENT : Color(255, 255, 255, 60));

    Rectangle::onUpdate();
}
