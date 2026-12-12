//
// P2Play MediaMesh network client. This module is intentionally separate from torrserve.*.
//
#ifndef PPLAY_P2PLAY_H
#define PPLAY_P2PLAY_H

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "cross2d/c2d.h"
#include "details_directory_type.h"
#include "playback_stats.h"

namespace pplay::P2Play {

    struct TorrentFile { int index = -1; std::string path; int64_t size = 0; }; // native zero-based torrent index
    struct TorrentInfo {
        std::string hash, title;
        int64_t size = 0;
        std::vector<TorrentFile> files;
        // One server-probed media file shown in the transient Add confirmation.
        int previewFileIndex = -1;
        std::string previewFileName, previewMediaSummary;
        bool previewHasCover = false;
    };

    // Owner-only server engine settings exposed by /api/v1/settings.
    struct EngineSettings {
        int64_t cacheSize = 128ll << 20;
        int cacheTtlDays = 7;
        int readAhead = 95;
        int preloadCache = 50;
        bool useDisk = false;
        bool diskCacheEnabled = false;
        int64_t diskCacheSize = 8ll << 30;
        bool disableMeshDirectory = false;
        bool disableTcp = false;
        bool disableUtp = false;
        bool disableDht = false;
        bool disablePex = false;
        bool enableIpv6 = true;
        bool enableLsd = true;
        bool enableLsdIpv6 = false;
        bool forceEncrypt = false;
        bool allowPrivateDhtNodes = false;
        bool disableUpnp = false;
        bool proxyEnabled = false;
        std::string proxyHost;
        int proxyPort = 1080;
        bool proxyCredentialsSet = false;
        bool coverFiles = true;
        bool coverEmbedded = true;
        bool coverProbe = false;
        std::string coverMode = "library";
        std::string savePath;
        std::string dhtBootstrap;
        int listenPort = 0;
        int disconnectTimeout = 30;
        int connectionsLimit = 25;
        int downloadRateLimit = 0;
        int uploadRateLimit = 0;
        bool disableUpload = false;
    };
    struct MetadataSuggestion {
        std::string title, id;
        int year = 0;
    };
    struct CatalogDetails {
        std::string title, description, posterBytes, posterCacheKey, posterSource, torrentLink;
        std::string descriptionError, posterError, provenance;
        bool canDeleteTorrentPoster = false;
        int64_t size = 0, date = 0;
        int files = 0;
        double imdbRating = 0.0, kinopoiskRating = 0.0;
        int64_t imdbVotes = 0, kinopoiskVotes = 0, metadataUpdated = 0;
        std::vector<std::string> tags;
    };
    struct CatalogList {
        std::string pubkey, name, description;
        bool meta = false;
        std::vector<std::string> includes;
    };
    struct DiscoveredCatalogList {
        CatalogList list;
        int holders = 0;
        bool subscribed = false;
    };
    struct CatalogSearchResult {
        std::string hash, title;
        int64_t size = 0;
        std::vector<std::string> tags;
    };

    struct ShardInfo {
        std::string name;
        int64_t bytes = 0, presentBytes = 0;
        bool selected = true, present = true;
    };
    // Display only: policy matching and POSTs must use the raw shard ID.
    std::string shardLabel(const std::string &id);
    struct ListPolicy {
        std::vector<std::string> requested;
        std::vector<ShardInfo> shards;
        int64_t recordBytes = 0;
    };
    std::string discoverPath(const std::string &contextPath, const std::string &query);
    std::string catalogCategoriesPath(const std::string &contextPath);
    std::string catalogPath(const std::string &contextPath, const std::string &key);
    bool getListPolicy(const std::string &contextPath, const std::string &key, int timeout,
                       ListPolicy *policy, std::string *error);
    bool changeList(const std::string &contextPath, const std::string &key, int timeout,
                    const std::string &action, const ListPolicy &policy, std::string *error);

    struct ServerUser {
        std::string id, username;
        int rank = 0;
        bool banned = false;
    };
    struct PlaybackProgress { double position = 0; double duration = 0; bool viewed = false; };
    struct MediaTrack {
        int id = 0, channels = 0, width = 0, height = 0, sampleRate = 0;
        std::string type, title, language, codec, layout;
        long bitRate = 0;
        double fps = 0;
        bool isDefault = false, forced = false, albumArt = false;
    };
    struct FileMediaInfo {
        bool known = false, hasCover = false, canSetTorrentPoster = false;
        long duration = 0;
        std::string format, title, artist, album, date, genre, coverUrl;
        std::vector<MediaTrack> videos, audios, subtitles;
    };
    struct HistoryEntry {
        std::string hash, title, fileName, updatedAt;
        int fileIndex = -1;
        double position = 0, duration = 0;
        bool viewed = false;
    };

    bool isServiceEntry(const std::string &path);
    // Localized description for P2Play service rows shown only in expanded Filer details.
    std::string serviceEntryHelp(const std::string &path);
    // Type shown for directory entries in the Details panel; service folders stay unlabeled.
    DetailsDirectoryType::Kind directoryDetails(const std::string &path);
    bool keepsDirectoryOrder(const std::string &path);
    std::string parentDirectory(const std::string &path);
    // Exact directory to reopen for a remembered P2Play Filer location. Virtual files
    // resolve to their containing folder; legacy ".p2play" sentinels resolve to root.
    std::string directoryForRestore(const std::string &path);
    std::string directoryIcon(const std::string &path);
    std::string removeTorrentAction(const std::string &path);
    bool isSearchPromptPath(const std::string &path);
    bool isSearchResultsPath(const std::string &path);
    bool isTagBrowsePath(const std::string &path);
    bool isTorrentBrowsePath(const std::string &path);
    bool isHistoryPath(const std::string &path);
    std::string historyLabel(const std::string &path);
    bool isSearchResultPath(const std::string &path);
    std::string searchResultsPath(const std::string &contextPath, const std::string &query,
                                  const std::vector<std::string> &selectedLists = {});
    bool getCatalogLists(const std::string &contextPath, int timeout,
                         std::vector<CatalogList> *lists, std::string *error);
    bool getDiscoveredCatalogLists(const std::string &contextPath, int timeout,
                                   std::vector<DiscoveredCatalogList> *lists, std::string *error);
    bool getCatalogListStatus(const std::string &contextPath, const std::string &key, int timeout,
                              std::string *status, std::string *error);
    bool searchCatalogRecords(const std::string &contextPath, const std::string &query,
                              const std::vector<std::string> &selectedLists, int timeout,
                              std::vector<CatalogSearchResult> *records, std::string *error,
                              int limit = 500);
    // Name cached from list metadata/status requests or an already-visible parent row;
    // breadcrumb reads never do network I/O.
    std::string cachedCatalogListName(const std::string &contextPath, const std::string &pubkey);
    // Exact list-root lookup; returns published description without network I/O.
    std::string cachedCatalogListDescription(const std::string &listPath);
    void rememberCatalogListNameFromPath(const std::string &entryPath, const std::string &name);

    // Silo-compatible user management. Tokens are deliberately not exposed.
    bool getCurrentUserRank(const std::string &contextPath, int timeout, int *rank, std::string *error);
    bool getUsers(const std::string &contextPath, int timeout, std::vector<ServerUser> *users,
                  int *actorRank, std::string *error);
    bool getEngineSettings(const std::string &contextPath, int timeout, EngineSettings *settings,
                           std::string *error);
    // valueJson is a JSON literal (integer, boolean or quoted string). Restart-only
    // settings are reported through restartRequired and never restarted implicitly.
    bool setEngineSetting(const std::string &contextPath, const std::string &key,
                          const std::string &valueJson, int timeout,
                          bool *restartRequired, std::string *error);
    bool createUser(const std::string &contextPath, const std::string &username, const std::string &password,
                    int rank, int timeout, std::string *error);
    bool updateUserPassword(const std::string &contextPath, const std::string &userId,
                            const std::string &password, int timeout, std::string *error);
    bool setUserRank(const std::string &contextPath, const std::string &userId,
                     int rank, int timeout, std::string *error);
    bool deleteUser(const std::string &contextPath, const std::string &userId,
                    int timeout, std::string *error);
    struct LibraryTorrent {
        std::string hash, title, marks; // comma-joined display/editor form; API sends an array
        std::vector<std::string> tags;
        double imdbRating = 0.0, kinopoiskRating = 0.0;
        int64_t imdbVotes = 0, kinopoiskVotes = 0, metadataUpdated = 0;
        int64_t size = 0;
        int64_t addedAt = 0;
        bool viewed = false; // detailed viewed state is not part of the v1 library card
        bool active = false; // P2Play native session state (getting info, preload or working)
    };
    struct LibraryQuery {
        std::string query;
        std::string marks; // empty: all; "none": unmarked; otherwise exact mark
        std::string sort = "date";
        std::string order = "desc";
        int offset = 0;
        int limit = 1000;
    };
    bool getLibrary(const std::string &contextPath, int timeout, std::vector<LibraryTorrent> *torrents,
                    std::string *error, const LibraryQuery &query = LibraryQuery{}, int *total = nullptr);
    // Refresh activity while a full or filtered library listing is visible.
    // The UI reads the cached state/generation and never requests activity per row.
    bool isLibraryListingPath(const std::string &path);
    bool refreshLibraryActivity(const std::string &contextPath, int timeout, std::string *error);
    // Cached activity for the exact top-level torrent folders in the native library.
    bool isActiveLibraryTorrentDirectory(const std::string &path);
    unsigned int libraryActivityGeneration(const std::string &path);
    // Latest byte/sec sample from the account-scoped library listing cache.
    bool libraryDownloadSpeed(const std::string &path, double *bytesPerSecond);
    bool libraryUploadSpeed(const std::string &path, double *bytesPerSecond);
    bool getLibraryMarks(const std::string &contextPath, int timeout, std::vector<std::string> *marks,
                              std::string *error);
    bool updateTorrent(const std::string &contextPath, const std::string &hash,
                       const std::string &title, bool updateTitle,
                       const std::string &marks, bool updateMarks,
                       int timeout, std::string *error);
    bool getMetadataSuggestions(const std::string &contextPath, const std::string &title,
                                int timeout, std::vector<MetadataSuggestion> *suggestions,
                                std::string *error);
    bool updateTorrentProviderMetadata(const std::string &contextPath, const std::string &hash,
                                       const std::string &originalTitle, const std::string &imdbId,
                                       int timeout, std::string *error);
    bool deleteTorrent(const std::string &contextPath, const std::string &hash, int timeout, std::string *error);
    bool deleteTorrentPoster(const std::string &contextPath, const std::string &hash, int timeout, std::string *error);
    bool addTorrentFile(const std::string &contextPath, const std::string &localFilePath, int timeout,
                        TorrentInfo *torrent, std::string *error);
    // Filer virtual paths used for native library browsing and management.
    std::string libraryPath(const std::string &contextPath, const LibraryQuery &query = LibraryQuery{});
    void setLibraryQuery(const std::string &contextPath, const LibraryQuery &query);
    LibraryQuery getLibraryQuery(const std::string &contextPath);
    void clearLibraryQuery(const std::string &contextPath);
    bool libraryAction(const std::string &path, std::string *action, std::string *hash = nullptr);
    bool setFileViewed(const std::string &filePath, bool viewed, int timeout, std::string *error);
    bool getFileProgress(const std::string &filePath, int timeout, PlaybackProgress *progress, std::string *error);
    bool setFileProgress(const std::string &filePath, double position, double duration, int timeout, std::string *error);
    bool resetFileProgress(const std::string &filePath, int timeout, std::string *error);
    bool getHistory(const std::string &contextPath, int timeout, std::vector<HistoryEntry> *history,
                    std::string *error);
    // Fetch signed description/poster refs only when a result is selected, never during search.
    bool getCatalogDetails(const std::string &contextPath, const std::string &recordHash, int timeout,
                           CatalogDetails *details, std::string *error);
    // Lightweight tags-only lookup used while navigating within a torrent.
    bool getCatalogTags(const std::string &contextPath, const std::string &recordHash, int timeout,
                        std::vector<std::string> *tags, std::string *error);
    bool getLibraryTorrentDetails(const std::string &contextPath, const std::string &recordHash, int timeout,
                                  CatalogDetails *details, std::string *error);
    bool requestMetadataRefresh(const std::string &contextPath, int timeout, std::string *error);
    std::string catalogRecordHashForDetails(const std::string &path);
    std::string catalogDetailsCacheKey(const std::string &contextPath, const std::string &recordHash);
    std::string searchResultHash(const std::string &path);
    std::string directTorrentPath(const std::string &contextPath, const std::string &torrentHash,
                                  const std::string &torrentTitle = "");
    std::string libraryDirectoryForFile(const std::string &filePath);
    bool isLibraryDirectoryPath(const std::string &path);
    bool libraryFileIdentity(const std::string &filePath, std::string *hash, int *index);
    bool isLibraryFilePath(const std::string &filePath);
    bool getPlaybackStats(const std::string &filePath, int timeout, PlaybackStats *stats, std::string *error);
    bool getTorrentFileProgress(const std::string &filePath, int timeout,
                                std::map<int, PlaybackProgress> *progress, std::string *error);
    void requestTorrentFileProgress(const std::string &filePath, int timeout);
    bool cachedTorrentFileProgress(const std::string &filePath, PlaybackProgress *progress);
    unsigned int torrentFileProgressGeneration();
    bool getFileMediaInfo(const std::string &filePath, int timeout, FileMediaInfo *media, std::string *error);
    bool setFileAsTorrentPoster(const std::string &filePath, int timeout, std::string *error);
    std::string fileCoverPath(const std::string &filePath);
    std::string coverPath(const std::string &filePath);

    bool addCatalogRecord(const std::string &contextPath, const std::string &recordHash, int timeout,
                          TorrentInfo *torrent, std::string *error);
    bool previewTorrentLink(const std::string &contextPath, const std::string &link, const std::string &title,
                            int timeout, TorrentInfo *torrent, std::string *error,
                            const std::vector<std::string> &tags = {});
    bool addTorrentLink(const std::string &contextPath, const std::string &link, const std::string &title,
                        int timeout, TorrentInfo *torrent, std::string *error);

    // Browse discovered/subscribed MediaMesh lists and records as a virtual filesystem.
    std::vector<c2d::Io::File> getDirList(const std::string &path, int timeout, std::string *error = nullptr);

    // Convert a P2Play virtual file path into its authenticated native stream URL.
    std::string toStreamUrl(const std::string &path);

    // Called when a network's credentials or TLS policy change.
    void forgetFailures();
}

#endif // PPLAY_P2PLAY_H
