//
// Created by cpasjuste on 12/04/18.
//

#ifndef NXFILER_FILER_H
#define NXFILER_FILER_H

#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <thread>
#include "cross2d/c2d.h"
#include "pplay_config.h"
#include "filer_item.h"
#include "media_file.h"
#include "highlight.h"
#include "breadcrumb.h"
#include "details_view.h"
#include "clip_rect.h"
#include "key_activation.h"

class Main;

class MediaProbe;
#ifdef PPLAY_ENABLE_P2PLAY
class P2PlayDialog;
#endif
class AddToPlaylistDialog;
class FilerContextDialog;
struct DialogItem;

class RoundRect;

class Filer : public c2d::Rectangle {

public:

    Filer(Main *main, const std::string &path, const c2d::FloatRect &rect);

    ~Filer() override;

    void setMediaInfo(const MediaFile &target, const MediaInfo &mediaInfo);
    void requestMediaProbe(const MediaFile &file);
    long mediaDuration(const std::string &path) const;

    virtual bool getDir(const std::string &path, bool showWaitOverlay = true);

    virtual std::string getPath();

    virtual MediaFile getSelection() const;

    virtual std::vector<MediaFile> getFilesSnapshot() const;
    virtual bool selectByPath(const std::string &targetPath);
    bool scrollWheelAt(const c2d::Vector2f &position, int vertical, int horizontal);

    // Copy the current listing and focus state into a freshly constructed filer
    // after the interface scale changes.
    void copyStateFrom(const Filer &other);

    virtual void setSelection(int index);

    int getSelectionIndex() const { return item_index; }

    bool isDetailsFocused() const { return details != nullptr && details->isFocused(); }
    bool isBreadcrumbFocused() const { return crumbs != nullptr && crumbs->isFocused(); }
    void setDetailsPanelFocus(bool focused);
    bool isSelectionPressActive() const { return selectPress.active; }
    bool isSelectionPressConsumed() const { return selectPress.longPressTriggered; }

    virtual void clearHistory();

    std::string getError();

    void refresh() { dirty = true; }

    // the picture (cover.jpg...) of a listed directory, by a file of it ("" if none)
    std::string folderCoverOf(const std::string &filePath) const;

    // the media information cache was cleared
    void clearMediaInfo();
#ifdef PPLAY_ENABLE_P2PLAY
    void openP2PlayLink(const std::string &url, const std::string &name);
    void searchP2Play(const std::string &entryPath);
    void showP2PlayRecord(const MediaFile &file);
#endif
    void applySafeInsets();

    // "<Empty>" entry of an empty directory
    static bool isPlaceholder(const MediaFile &file);

    bool onInput(c2d::Input::Player *players) override;

    void onUpdate() override;

    // faded in / out by a cover of the background color: the alphas of the parts kept (a
    // parent alpha tween would set them all)
    void setVisibility(c2d::Visibility visibility, bool tweenPlay = false) override;


private:

    // a key or context-menu action.
    void run(DetailsView::Action action);
    void openContextMenu();
    c2d::FloatRect selectedRowBounds() const;

    void resetProgress(const MediaFile &file);

    void forgetPlayback(const std::string &path);

    // the full duration kept, locally and on TorrServer
    void markWatched(const MediaFile &file);

    // the files of a directory (as listed for its panel): marked watched, or reset
    void markFolder(const MediaFile &dir, bool watched);

    // the saved copies of a file / directory deleted (asked first)
    void unsave(const MediaFile &file);

    // the last playlist used, else a name asked
    void addToPlaylist(const MediaFile &file);
    void ensureAddToPlaylistDialog();
    void completeAddToPlaylist(const std::string &name, bool cancelled);

    void renamePlaylist(const MediaFile &file);

    void deletePlaylist(const MediaFile &file);

    // the selected entry of the opened playlist
    void removeFromPlaylist();

#ifdef PPLAY_ENABLE_P2PLAY
    // Native P2Play library management actions shown by the virtual directory.
    void runP2PlayLibraryAction(const MediaFile &file);
    void ensureP2PlayDialog();
    void showP2PlayDialog(const std::string &title, const std::vector<DialogItem> &items,
                          const std::string &selection = {}, bool preserveFocus = false);
    void closeP2PlayDialog();
    void openP2PlaySearchDialog(const std::string &contextPath, bool preserveFocus = false);
    void openP2PlayPosterSearchDialog(const std::string &contextPath, const std::string &hash,
                                      const std::string &initialTitle);
    void rebuildP2PlayPosterSearchDialog();
    void openP2PlayMarkDialog(const std::string &contextPath, const std::string &hash);
    void rebuildP2PlayMarkDialog();
    void rebuildP2PlaySearchDialog();
    void openP2PlayListSelection();
    void rebuildP2PlayListSelection();
    void openP2PlayManageLists(bool preserveFocus = false);
    void rebuildP2PlayManageListsDialog(bool preserveFocus);
    void startP2PlayManageListsRefresh();
    void applyP2PlayManageListsRefresh();
    void openP2PlayListPolicy(const std::string &key);
    void rebuildP2PlayPolicyDialog();
    void openP2PlaySortFilter(const std::string &contextPath);
    void rebuildP2PlaySortFilterDialog();
    void openP2PlayAddDialog(const std::string &contextPath);
    void handleP2PlayDialogAction(const std::string &action, const std::string &data, int id, int direction);
    void searchP2PlayCatalog();
    void loadP2PlaySearchHistory(const std::string &contextPath);
    void saveP2PlaySearchHistory();
    void rememberP2PlaySearchQuery(const std::string &query);
    std::vector<std::string> filteredP2PlaySearchHistory(const std::string &query) const;
    void returnFromP2PlayManageLists();
    void refreshP2PlayLibrarySelect(const std::string &contextPath, const std::string &hash);
    void addP2PlayLink(const std::string &contextPath);
    void addP2PlayFile(const std::string &contextPath);
    void showP2PlayCatalogRecord(const std::string &contextPath, const std::string &hash);

    struct P2PlayDialogList {
        std::string pubkey, name, description;
        int holders = 0;
        bool subscribed = false;
    };
    struct P2PlayDialogResult {
        std::string hash, title;
        int64_t size = 0;
    };
    struct P2PlayPosterSuggestion { std::string title, id, label; int year = 0; };
    enum class P2PlayDialogMode {
        None, Search, SearchLists, ManageLists, ManagePolicy, SortFilter, Add,
        TorrentDetails, PosterSearch, SetMark
    };
#endif

    virtual void enter(int index);

    virtual void exit();

    // local or network root
    bool isTopLevel(const std::string &path);

    Main *main;
    std::string path;
    // the rows: the file above the first visible one, the visible ones, one under them
    // (scrolling smoothly)
    std::vector<FilerItem *> items;
    pplay::ClipRect *list = nullptr;
    Breadcrumb *crumbs = nullptr;
    int top = 0;
    float scrollOffset = 0;
    c2d::C2DClock scrollClock;

    void placeItems();
    void scrollList(float delta);
    void updateDetailsPanel();
    std::vector<MediaFile> files;
    // the listed directories pictures (PosterLoader urls)
    std::map<std::string, std::string> folderCovers;
    Highlight *highlight;
    c2d::RectangleShape *scrollBar = nullptr;
    DetailsView *details = nullptr;
    RoundRect *detailsCard = nullptr;
    c2d::RectangleShape *detailsScrim = nullptr;
    float detailsPanelBaseWidth = 0.0f;
    float detailsPanelFullWidth = 0.0f, detailsPanelHeight = 0.0f, detailsPanelCardHeight = 0.0f;
    float detailsPanelScrimHeight = 0.0f;
    float detailsPanelCrumbHeight = 0.0f, detailsPanelInset = 0.0f;
    float detailsPanelWidth = 0.0f, detailsPanelX = 0.0f;
    float detailsPanelFromWidth = 0.0f, detailsPanelFromX = 0.0f;
    float detailsPanelTargetWidth = 0.0f, detailsPanelTargetX = 0.0f;
    float detailsPanelAppliedWidth = -1.0f, detailsPanelAppliedX = -1.0f;
    float detailsPanelScrimAlpha = 0.0f, detailsPanelFromAlpha = 0.0f, detailsPanelTargetAlpha = 0.0f;
    bool detailsPanelTargetFocused = false, detailsPanelTweening = false;
    c2d::C2DClock detailsPanelTweenClock;
    FilerContextDialog *contextMenu = nullptr;
    AddToPlaylistDialog *addToPlaylistDialog = nullptr;
    MediaFile addToPlaylistFile;
    MediaProbe *probe = nullptr;
    float listWidth = 0;
    float item_height;
    int item_max;
    int item_index = 0;
    std::vector<int> item_index_prev;
    // Keep actual navigation parents paired with their selections; virtual filesystems
    // need not use the textual URL parent.
    std::vector<std::string> path_prev;
    c2d::C2DMutex *mutex;

    bool dirty = false;
#ifdef PPLAY_ENABLE_P2PLAY
    bool playerWasFullscreen = false;
#endif
    c2d::RectangleShape *cover = nullptr;
    // 1: covering (then hidden), -1: uncovering, 0: still
    int fadeDirection = 0;
    float coverAlpha = 0;
    c2d::C2DClock fadeClock;
    unsigned int playlistGeneration = 0;
    unsigned int torrentsGeneration = 0;
    unsigned int durationsGeneration = 0;

#ifdef PPLAY_ENABLE_P2PLAY
    // One modal surface owns native P2Play workflows. Service rows never become
    // Filer paths and therefore cannot be persisted as a last location.
    P2PlayDialog *p2playDialog = nullptr;
    P2PlayDialogMode p2playDialogMode = P2PlayDialogMode::None;
    std::string p2playDialogContext, p2playSearchQuery, p2playSearchFocusName,
                p2playManageKey, p2playManageListsError, p2playDetailsHash,
                p2playDialogTorrentHash, p2playPosterTitle, p2playMarkValue;
    std::vector<P2PlayPosterSuggestion> p2playPosterSuggestions;
    std::vector<std::string> p2playDialogMarks;
    std::string p2playSearchHistoryKey, p2playSearchHistoryFile;
    std::vector<std::string> p2playSearchHistory;
    int p2playSearchFocusId = -1;
    int p2playSubscribedListCount = -1;
    bool p2playSearchRestoreFocus = false;
    bool p2playDetailsReturnToSearch = false;
    bool p2playSearchPerformed = false;
    bool p2playManageReturnToListSelection = false;
    std::string p2playFilterQuery, p2playFilterMark = "", p2playFilterSort = "date",
                p2playFilterOrder = "desc";
    std::vector<std::string> p2playSelectedLists, p2playMarks, p2playPolicyShards,
                              p2playPolicyShardNames;
    std::vector<P2PlayDialogList> p2playDialogLists;
    std::vector<P2PlayDialogResult> p2playDialogResults;
    int64_t p2playRecordBudget = 0;
    std::thread p2playManageListsThread;
    std::atomic<bool> p2playManageListsRefreshRunning{false};
    std::atomic<uint64_t> p2playManageListsRefreshGeneration{0};
    std::mutex p2playManageListsRefreshMutex;
    bool p2playManageListsRefreshReady = false;
    std::string p2playManageListsRefreshContext, p2playManageListsRefreshError;
    std::vector<P2PlayDialogList> p2playManageListsPending;

    // Refresh P2Play activity off the render thread while its library root is open.
    std::thread libraryActivityThread;
    std::atomic<bool> libraryActivityRunning{false};
    c2d::C2DClock libraryActivityClock;
#endif

    // the files with a kept position but no duration (no progress line): probed in turn
    void queueDurations();

    float crumbsWidth = 0;
    float safeLeft = 0, safeRight = 0;

    bool pointerDown = false;
    c2d::C2DClock pointerClock, pointerClickClock;
    int pointerClickIndex = -1;
    bool pointerClickActive = false;
    int pointerSelectionAtDown = 0;
    bool pointerTouchGesture = false;
    bool pointerLongPressTriggered = false;
    bool pointerDetailsFocusedAtDown = false;
    c2d::C2DClock selectPressClock;
    pplay::FilerKeyActivation::Press selectPress;
    bool pointerDragging = false;
    bool pointerInDetails = false;
    bool pointerInCrumbs = false;
    bool pointerInPlayer = false;
    c2d::Vector2f pointerStart;
    c2d::Vector2f pointerLast;
    c2d::Vector2f pointerContextPosition;
    bool pointerContextPositionValid = false;
    int pointerStartRow = 0;
    bool pointerListScrolling = false;
};

#endif //NXFILER_FILER_H
