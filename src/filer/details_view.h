//
// Right side panel of the filer: title, poster and details of the selection, key
// hints at the bottom. Focused (right), it scrolls and the hints become buttons.
//

#ifndef PPLAY_DETAILS_VIEW_H
#define PPLAY_DETAILS_VIEW_H

#include <cstddef>
#ifdef PPLAY_ENABLE_P2PLAY
#include <memory>
#endif
#include <set>
#include <string>
#include <vector>
#include "cross2d/c2d.h"
#include "media_file.h"
#ifdef PPLAY_ENABLE_P2PLAY
#include "details_cache.h"
#endif
#include "scroll_state.h"

class Main;

class KeyHints;

class PosterLoader;

namespace pplay {
    class ClipRect;
#ifdef PPLAY_ENABLE_P2PLAY
    class Worker;
    namespace P2Play { struct CatalogDetails; }
#endif
}

#ifdef PPLAY_ENABLE_P2PLAY
struct CatalogDetailsJob;
#endif

class DetailsView : public c2d::Rectangle {

public:

    // what the filer does on a key (or a hint button)
    enum class Action {
        None,
        Open,
        Parent,
        Menu,
        Panel,
        Files,
        Player,
        MoveMiniature,
        Reset,
        StartOver,
        Watched,
        Save,
        Unsave,
        CancelSaving,
        AddToPlaylist,
        RenamePlaylist,
        DeletePlaylist,
        RemoveFromPlaylist,
        ResetFolder,
        WatchedFolder,
#ifdef PPLAY_ENABLE_P2PLAY
        EditP2PlayTitle,
        EditP2PlayMark,
        SearchP2PlayPoster,
        SetP2PlayMark,
        RemoveP2PlayTorrent,
        RefreshMetadata,
        SetTorrentPoster,
        DeleteP2PlayPoster,
#endif
        ContextMenu
    };

    // Canonical action used by the Filer when a row opens its context menu.
    static constexpr Action contextMenuAction() noexcept { return Action::ContextMenu; }

    DetailsView(Main *main, const c2d::FloatRect &rect);

    ~DetailsView() override;

    void setFile(const MediaFile &file);
#ifdef PPLAY_ENABLE_P2PLAY
    bool requestCatalogMetadataRefresh();
    bool requestSetTorrentPoster();
    bool requestDeleteTorrentPoster();
#endif

    // the directory picture (PosterLoader url) of the next files, "" for none
    void setFolderCover(const std::string &url) { folderCover = url; }

    // watch later / TorrServer viewed state to reset
    static bool isResettable(const MediaFile &file);

    // marked watched (its end kept)
    static bool isWatched(const MediaFile &file, double position);

    bool isFocused() const { return focused; }
    bool isAtTop() const { return scrollState.offset() <= 0.5f; }

    void setFocused(bool focused);
    void setPanelRect(const c2d::FloatRect &rect);

    struct ContextAction {
        Action action = Action::None;
        unsigned int keys = 0;
        std::string label;
        bool enabled = true;
    };
    std::vector<ContextAction> getContextActions();
    bool glyphsAreVisible() const;

    // the filer picks a file (external tracks)
    void setPicking(bool value) { picking = value; }

    // keys while focused
    Action onKeys(unsigned int keys);

    void onPointerDown(const c2d::Vector2f &position);
    void onPointerMove(const c2d::Vector2f &position);
    Action onPointerUp(const c2d::Vector2f &position);
    void cancelPointer();
    bool scrollWheelAt(const c2d::Vector2f &position, int vertical);

    void onUpdate() override;

private:

    void updateHints();

#ifdef PPLAY_ENABLE_P2PLAY
    void startCatalogDetails();
    void pollCatalogDetails();
    void applyCatalogDetails(const pplay::P2Play::CatalogDetails &details, bool updatePoster = true);
#endif

    std::string nextPoster() const;

    void showPoster(c2d::Texture *texture);

    void hidePoster();

    void layout();

    void scrollBy(float delta);

    void updateScroll();

    Main *main;
    MediaFile file;
    std::string posterUrl;
    std::vector<std::string> posterUrls;
    // Number of highest-priority file-specific covers in posterUrls.
#ifdef PPLAY_ENABLE_P2PLAY
    std::size_t filePosterCount = 0;
#endif
    std::set<std::string> failedPosters;
    std::string folderCover;
    std::string shownPoster;
    std::string posterError;
    std::string heading;
    std::string details;
    PosterLoader *loader;
#ifdef PPLAY_ENABLE_P2PLAY
    pplay::Worker *catalogWorker = nullptr;
    CatalogDetailsJob *catalogJob = nullptr;
    std::string catalogRequestPath, catalogRequestHash;
    int catalogRequestTimeout = 15;
    unsigned int catalogGeneration = 0;
    bool catalogPending = false;
    bool catalogRequestTagsOnly = false;
    bool catalogSetTorrentPosterRequested = false;
    bool catalogDeleteTorrentPosterRequested = false;
    bool catalogCanDeleteTorrentPoster = false;
    // Small route-aware metadata LRU. Poster bytes are never retained here: only
    // their key is cached, while PosterCache owns the disk-backed image lifecycle.
    pplay::BoundedDetailsCache<std::string,
        std::shared_ptr<pplay::P2Play::CatalogDetails>, 12> catalogDetailsCache;
    bool catalogMetadataRefreshPending = false;
    bool catalogMetadataRefreshRequested = false;
    bool catalogProviderRefreshQueued = false;
    int64_t catalogMetadataRefreshBaseline = 0;
    c2d::C2DClock catalogMetadataRefreshClock;
    c2d::C2DClock catalogRequestClock;
#endif
    unsigned int folderGeneration = 0;
    std::string posterFileCover, posterFolderCover, posterInfoUrl;
    std::string fileInfoTitle, fileInfoDetails;
    c2d::Texture *posterTexture = nullptr;
    c2d::Texture *placeholder;
    pplay::ClipRect *view;
    c2d::Rectangle *content;
    c2d::Text *title;
    c2d::Sprite *poster;
    c2d::RectangleShape *posterFrame;
#ifdef PPLAY_ENABLE_P2PLAY
    c2d::RectangleShape *posterPlaceholder;
    c2d::Text *posterPlaceholderText;
#endif
#ifdef PPLAY_ENABLE_P2PLAY
    c2d::Text *catalogRatingsText;
    std::string catalogRatings;
#endif
    c2d::Text *detailsText;
    c2d::RectangleShape *scrollBar;
    KeyHints *hints;

    bool focused = false;
    bool picking = false;
    // focused: -1 the content, else a hint button
    int button = -1;
    pplay::ScrollState scrollState;
    float scrollShown = 0;
    float contentTop = 0;
    float contentHeight = 0;
    bool playing = false;
    // the minimized player covers the panel bottom
    bool playerShown = false;
    c2d::C2DClock frameClock;
    // the kept position of the playing file changes, the server marks come
    c2d::C2DClock hintsClock;
    unsigned int viewedGeneration = 0;
    unsigned int savedGeneration = 0;
    bool pointerDown = false;
    bool pointerDragging = false;
    c2d::Vector2f pointerStart;
    c2d::Vector2f pointerLast;
};

#endif //PPLAY_DETAILS_VIEW_H
