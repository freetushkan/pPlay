#include "p2play.h"
#include "p2play_embedded.h"

namespace pplay::P2Play {
namespace {
constexpr const char *kDisabled = "P2Play support is disabled in this build";
void setError(std::string *error) { if (error != nullptr) *error = kDisabled; }
template <typename T> void clear(T *value) { if (value != nullptr) *value = T{}; }
}

std::string shardLabel(const std::string &id) { return id; }
std::string discoverPath(const std::string &, const std::string &) { return {}; }
std::string catalogCategoriesPath(const std::string &) { return {}; }
std::string catalogPath(const std::string &, const std::string &) { return {}; }
bool getListPolicy(const std::string &, const std::string &, int, ListPolicy *policy, std::string *error) { clear(policy); setError(error); return false; }
bool changeList(const std::string &, const std::string &, int, const std::string &, const ListPolicy &, std::string *error) { setError(error); return false; }
bool isServiceEntry(const std::string &) { return false; }
std::string serviceEntryHelp(const std::string &) { return {}; }
DetailsDirectoryType::Kind directoryDetails(const std::string &) { return DetailsDirectoryType::Kind::Unrelated; }
bool keepsDirectoryOrder(const std::string &) { return false; }
std::string parentDirectory(const std::string &) { return {}; }
std::string directoryForRestore(const std::string &) { return {}; }
std::string directoryIcon(const std::string &) { return {}; }
std::string removeTorrentAction(const std::string &) { return {}; }
bool isSearchPromptPath(const std::string &) { return false; }
bool isSearchResultsPath(const std::string &) { return false; }
bool isTagBrowsePath(const std::string &) { return false; }
bool isTorrentBrowsePath(const std::string &) { return false; }
bool isHistoryPath(const std::string &) { return false; }
std::string historyLabel(const std::string &) { return {}; }
bool isSearchResultPath(const std::string &) { return false; }
std::string searchResultsPath(const std::string &, const std::string &, const std::vector<std::string> &) { return {}; }
bool getCatalogLists(const std::string &, int, std::vector<CatalogList> *lists, std::string *error) { clear(lists); setError(error); return false; }
bool getDiscoveredCatalogLists(const std::string &, int, std::vector<DiscoveredCatalogList> *lists, std::string *error) { clear(lists); setError(error); return false; }
bool getCatalogListStatus(const std::string &, const std::string &, int, std::string *status, std::string *error) { clear(status); setError(error); return false; }
bool searchCatalogRecords(const std::string &, const std::string &, const std::vector<std::string> &, int, std::vector<CatalogSearchResult> *records, std::string *error, int) { clear(records); setError(error); return false; }
std::string cachedCatalogListName(const std::string &, const std::string &) { return {}; }
std::string cachedCatalogListDescription(const std::string &) { return {}; }
void rememberCatalogListNameFromPath(const std::string &, const std::string &) {}
bool getCurrentUserRank(const std::string &, int, int *rank, std::string *error) { if (rank != nullptr) *rank = 0; setError(error); return false; }
bool getUsers(const std::string &, int, std::vector<ServerUser> *users, int *actorRank, std::string *error) { clear(users); if (actorRank != nullptr) *actorRank = 0; setError(error); return false; }
bool getEngineSettings(const std::string &, int, EngineSettings *settings, std::string *error) { clear(settings); setError(error); return false; }
bool setEngineSetting(const std::string &, const std::string &, const std::string &, int, bool *restartRequired, std::string *error) { if (restartRequired != nullptr) *restartRequired = false; setError(error); return false; }
bool createUser(const std::string &, const std::string &, const std::string &, int, int, std::string *error) { setError(error); return false; }
bool updateUserPassword(const std::string &, const std::string &, const std::string &, int, std::string *error) { setError(error); return false; }
bool setUserRank(const std::string &, const std::string &, int, int, std::string *error) { setError(error); return false; }
bool deleteUser(const std::string &, const std::string &, int, std::string *error) { setError(error); return false; }
bool getLibrary(const std::string &, int, std::vector<LibraryTorrent> *torrents, std::string *error, const LibraryQuery &, int *total) { clear(torrents); if (total != nullptr) *total = 0; setError(error); return false; }
bool isLibraryListingPath(const std::string &) { return false; }
bool refreshLibraryActivity(const std::string &, int, std::string *error) { setError(error); return false; }
bool isActiveLibraryTorrentDirectory(const std::string &) { return false; }
unsigned int libraryActivityGeneration(const std::string &) { return 0; }
bool libraryDownloadSpeed(const std::string &, double *rate) { if (rate != nullptr) *rate = 0.0; return false; }
bool libraryUploadSpeed(const std::string &, double *rate) { if (rate != nullptr) *rate = 0.0; return false; }
bool getLibraryMarks(const std::string &, int, std::vector<std::string> *marks, std::string *error) { clear(marks); setError(error); return false; }
bool updateTorrent(const std::string &, const std::string &, const std::string &, bool, const std::string &, bool, int, std::string *error) { setError(error); return false; }
bool getMetadataSuggestions(const std::string &, const std::string &, int, std::vector<MetadataSuggestion> *suggestions, std::string *error) { clear(suggestions); setError(error); return false; }
bool updateTorrentProviderMetadata(const std::string &, const std::string &, const std::string &, const std::string &, int, std::string *error) { setError(error); return false; }
bool deleteTorrent(const std::string &, const std::string &, int, std::string *error) { setError(error); return false; }
bool deleteTorrentPoster(const std::string &, const std::string &, int, std::string *error) { setError(error); return false; }
bool addTorrentFile(const std::string &, const std::string &, int, TorrentInfo *torrent, std::string *error) { clear(torrent); setError(error); return false; }
std::string libraryPath(const std::string &, const LibraryQuery &) { return {}; }
void setLibraryQuery(const std::string &, const LibraryQuery &) {}
LibraryQuery getLibraryQuery(const std::string &) { return {}; }
void clearLibraryQuery(const std::string &) {}
bool libraryAction(const std::string &, std::string *action, std::string *hash) { clear(action); clear(hash); return false; }
bool setFileViewed(const std::string &, bool, int, std::string *error) { setError(error); return false; }
bool getFileProgress(const std::string &, int, PlaybackProgress *progress, std::string *error) { clear(progress); setError(error); return false; }
bool setFileProgress(const std::string &, double, double, int, std::string *error) { setError(error); return false; }
bool resetFileProgress(const std::string &, int, std::string *error) { setError(error); return false; }
bool getHistory(const std::string &, int, std::vector<HistoryEntry> *history, std::string *error) { clear(history); setError(error); return false; }
bool getCatalogDetails(const std::string &, const std::string &, int, CatalogDetails *details, std::string *error) { clear(details); setError(error); return false; }
bool getCatalogTags(const std::string &, const std::string &, int, std::vector<std::string> *tags, std::string *error) { clear(tags); setError(error); return false; }
bool getLibraryTorrentDetails(const std::string &, const std::string &, int, CatalogDetails *details, std::string *error) { clear(details); setError(error); return false; }
bool requestMetadataRefresh(const std::string &, int, std::string *error) { setError(error); return false; }
std::string catalogRecordHashForDetails(const std::string &) { return {}; }
std::string catalogDetailsCacheKey(const std::string &, const std::string &) { return {}; }
std::string searchResultHash(const std::string &) { return {}; }
std::string directTorrentPath(const std::string &, const std::string &, const std::string &) { return {}; }
std::string libraryDirectoryForFile(const std::string &) { return {}; }
bool isLibraryDirectoryPath(const std::string &) { return false; }
bool libraryFileIdentity(const std::string &, std::string *hash, int *index) { clear(hash); if (index != nullptr) *index = -1; return false; }
bool isLibraryFilePath(const std::string &) { return false; }
bool getPlaybackStats(const std::string &, int, PlaybackStats *stats, std::string *error) { clear(stats); setError(error); return false; }
bool getTorrentFileProgress(const std::string &, int, std::map<int, PlaybackProgress> *progress, std::string *error) { clear(progress); setError(error); return false; }
void requestTorrentFileProgress(const std::string &, int) {}
bool cachedTorrentFileProgress(const std::string &, PlaybackProgress *progress) { clear(progress); return false; }
unsigned int torrentFileProgressGeneration() { return 0; }
bool getFileMediaInfo(const std::string &, int, FileMediaInfo *media, std::string *error) { clear(media); setError(error); return false; }
bool setFileAsTorrentPoster(const std::string &, int, std::string *error) { setError(error); return false; }
std::string fileCoverPath(const std::string &) { return {}; }
std::string coverPath(const std::string &) { return {}; }
bool addCatalogRecord(const std::string &, const std::string &, int, TorrentInfo *torrent, std::string *error) { clear(torrent); setError(error); return false; }
bool previewTorrentLink(const std::string &, const std::string &, const std::string &, int, TorrentInfo *torrent, std::string *error, const std::vector<std::string> &) { clear(torrent); setError(error); return false; }
bool addTorrentLink(const std::string &, const std::string &, const std::string &, int, TorrentInfo *torrent, std::string *error) { clear(torrent); setError(error); return false; }
std::vector<c2d::Io::File> getDirList(const std::string &, int, std::string *error) { setError(error); return {}; }
std::string toStreamUrl(const std::string &) { return {}; }
void forgetFailures() {}
}

namespace pplay::P2PlayEmbedded {
bool activate(const std::string &, const std::string &, const std::string &, int, bool) { return false; }
bool waitUntilReady(int) { return false; }
void deactivate() {}
void update() {}
bool isReady() { return false; }
void shutdown() {}
}
