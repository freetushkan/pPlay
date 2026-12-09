#!/usr/bin/env python3
"""Guard the read-only, lazy provider metadata boundary between pPlay and P2Play."""

from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[1]
CORE = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else ROOT / "third_party" / "P2Play"


def read(path):
    value = path.read_text(encoding="utf-8")
    if not value:
        raise AssertionError(f"{path} is empty")
    return value


def section(source, start, end):
    first = source.find(start)
    last = source.find(end, first + len(start)) if first >= 0 else -1
    if first < 0 or last < 0:
        raise AssertionError(f"source section not found: {start}")
    return source[first:last]


client = read(ROOT / "src/net/p2play.cpp")
details = read(ROOT / "src/filer/details_view.cpp")
details_info = read(ROOT / "src/filer/details_info.cpp")
filer_navigation = read(ROOT / "src/filer/filer_dir.cpp")
breadcrumb = read(ROOT / "src/filer/breadcrumb.cpp")
core_api = read(CORE / "src/core/api_catalog.cpp")
provider = read(CORE / "src/core/provider_metadata.hpp")
core_store = read(CORE / "src/core/store.hpp")
core_main = read(CORE / "src/core/core.cpp")
core_p2play_api = read(CORE / "src/core/api_p2play.cpp")
core_covers = read(CORE / "src/core/covers.cpp")

catalog_client = section(client, "bool getCatalogDetails(", "bool getLibraryTorrentDetails(")
assert "isSearchResultPath(contextPath) && hasProviderId" in catalog_client
assert '"/api/v1/catalog/" + pplay::Http::escape(recordHash) + "/metadata"' in catalog_client
assert '"imdb_rating"' in catalog_client and '"kinopoisk_rating"' in catalog_client
assert '"poster_path"' in catalog_client
assert '"poster_url"' not in catalog_client, "provider source URLs must remain server-side"
for forbidden in ("addTorrent(", "previewTorrentLink(", "probeLibraryTorrentMedia("):
    assert forbidden not in catalog_client, f"catalog metadata path must not call {forbidden}"
print("PASS lazy provider lookup is requested only for a selected search result")

# File APIs expose one identifier only: native zero-based torrent order.
file_listing = section(core_main, "json Core::filesData(", "json Core::status(")
assert '"index", f.index' in file_listing and '"id"' not in file_listing
server_file_lookup = section(core_p2play_api, "auto fileAt =", "auto parseFileIndex")
assert "file.index == index" in server_file_lookup
cover_extractor = section(core_covers, "bool Core::coverExtract(", "void Core::coverLoop(")
assert "mainVideo->index" in cover_extractor and "nativeFileIndex" not in cover_extractor
assert "std::vector<FileInfo> videos;" in cover_extractor
assert "std::vector<FileInfo> audios;" in cover_extractor
assert "mainAudio = audios.empty()" in cover_extractor
assert "tryEmbeddedFile(mainVideo)" in cover_extractor and "tryEmbeddedFile(mainAudio)" in cover_extractor
assert "tryEmbeddedFiles" not in cover_extractor
assert "probeFileMedia(t, *candidate, candidate->index, fileMedia" in cover_extractor
assert '"-map", "0:V:0"' in cover_extractor, "frame fallback must exclude attached pictures"
assert core_covers.count("void Core::fileMediaForget(") == 1, "per-file cache cleanup must have one definition"
selected_file_probe = section(core_covers, "bool Core::probeFileMedia(", "bool Core::coverValidate(")
assert "const bool attached" in selected_file_probe
assert "const bool imageAttachment" in selected_file_probe
assert "mimetype" in selected_file_probe and "attached_pic" in selected_file_probe
assert "extractAttachmentImage(" in selected_file_probe
# Embedded builds use the same libavformat stream/cover path as pPlay MediaProbe.
# The existing standalone ffprobe/ffmpeg implementation remains as its fallback.
assert "P2P_USE_LIBAV" in core_covers and "probeMediaWithLibav(" in core_covers
assert "avformat_open_input(&context" in core_covers
assert "avformat_find_stream_info(" in core_covers
assert "stream->attached_pic.data" in core_covers
assert "parameters->extradata" in core_covers
core_cmake = read(CORE / "src/core/CMakeLists.txt")
assert "P2P_USE_LIBAV=1" in core_cmake and "PPLAY_LDFLAGS" in core_cmake
assert "currentNegativeCoverCache(negativeCache)" in core_covers
assert '"extractor_version", kCoverExtractionVersion' in core_covers
assert "GET serves cached metadata and starts a server-side probe on cache miss" in core_p2play_api

file_index_helper = read(ROOT / "src/net/p2play_file_index.h")
assert "inline int fromApi(int nativeIndex)" in file_index_helper
assert "legacyId" not in file_index_helper and " - 1" not in file_index_helper
file_index_adapter = section(client, "int fileIndexFromApi(", "bool fileAddressOf(")
assert 'file.find("index")' in file_index_adapter
assert 'file.find("id")' not in file_index_adapter
assert "P2PlayFileIndex::fromApi(index->get<int>())" in file_index_adapter
torrent_info_parser = section(client, "bool parseTorrentInfo(", "bool addTorrent(")
assert "fileIndexFromApi(file)" in torrent_info_parser and "item.index = index;" in torrent_info_parser
assert client.count("const int index = fileIndexFromApi(file);") == 3, (
    "TorrentInfo plus both library and direct virtual file listings must store the native index"
)
assert "libraryTorrentMedia(" not in client and "P2PlayMediaSelection" not in client
print("PASS library/direct paths use the sole native index; torrent details never select a file")


refresh_worker = section(details, "int loadCatalogDetails(", "std::string catalogDate")
assert "const bool metadataRefreshQueued = pplay::P2Play::requestMetadataRefresh(" in refresh_worker
assert "job->providerRefresh = hasProviderId && metadataRefreshQueued;" in refresh_worker
assert "getLibraryTorrentDetails(job->path, job->hash" in refresh_worker
assert "probeLibraryTorrentMedia" not in refresh_worker
assert "setFileAsTorrentPoster" in refresh_worker
print("PASS torrent metadata refresh waits for the server worker; file poster action is separate")

library_details = section(client, "bool getLibraryTorrentDetails(", "bool requestMetadataRefresh(")
assert 'details->posterSource = torrent.value("cover_source"' in library_details
assert "fileMediaName" not in library_details and "fileMediaIndex" not in library_details
assert "getCachedLibraryTorrentMedia" not in client
print("PASS torrent details use only the server-selected torrent poster")

library_refresh = section(client, "bool requestMetadataRefresh(", "bool getCatalogTags(")
assert '"/api/v1/torrents/"' in library_refresh
assert '"/metadata"' in library_refresh and '"POST"' in library_refresh
assert '"/api/v1/catalog/"' not in library_refresh
print("PASS library metadata refresh remains separate from catalog metadata GET")

metadata_route = section(core_api,
                         'if (get && n == 4 && at(3) == "metadata")',
                         'if (get && n == 4 && (at(3) == "description"')
assert "m_mesh.record(at(2), record)" in metadata_route
assert "ProviderMetadata::lookup(" in metadata_route and "record.tags" in metadata_route
assert "fetchUrl(url, maxBytes, bytes, type, failure)" in metadata_route
assert '"poster_url"' in metadata_route and '"imdb_rating"' in metadata_route
for forbidden in ("addTemporary", "coverRequest(", "metadataRequest(", "fileBytes(", "coverExtract("):
    assert forbidden not in metadata_route, f"catalog metadata route must not call {forbidden}"
print("PASS catalog route uses published tags and performs no torrent activation or file reads")

resolver = section(provider, "inline bool lookup(", "} // namespace p2p::ProviderMetadata")
assert "MeshIdentifierTag::parseIdentifierTag(" in resolver
assert "parseIdentifierTagOrLegacy" not in resolver
assert "safePosterUrl(" in resolver
assert "Endpoints::kKinopoiskRatingBase" in resolver
assert "Endpoints::kImdbSuggestionBase" in resolver
assert "Endpoints::kCinemetaMetadataBase" in resolver
assert "addTemporary" not in resolver and "fileBytes" not in resolver
print("PASS shared provider resolver is ID-only and uses bounded transport callbacks")

apply_details = section(details, "void DetailsView::applyCatalogDetails(",
                        "void DetailsView::onPointerDown(")
assert "P2PlayIdentifierTag::parseIdentifierTag(tag, &identifier)" in apply_details
assert "P2PlayIdentifierTag::parseIdentifierTagOrLegacy" not in apply_details
assert "P2PlayCategoryTag::parseCategoryTag(tag, &category)" in apply_details
assert "categories.push_back(std::move(category))" in apply_details
assert "categories.push_back(tag)" not in apply_details
assert 'catalog.posterCacheKey.rfind("https://", 0) == 0' in apply_details
assert "PosterCache::find(catalog.posterCacheKey)" in apply_details
print("PASS Details renders only strict category/provider tags and consumes HTTPS artwork through the poster cache")

# A library "Update metadata" operation is torrent-wide; file-level probes belong
# to MediaProbe and the currently selected virtual file only.
refresh_worker = section(details, "int loadCatalogDetails(", "std::string catalogDate")
assert "requestMetadataRefresh" in refresh_worker
assert "probeLibraryTorrentMedia" not in refresh_worker
assert "getLibraryTorrentDetails(job->path, job->hash" in refresh_worker
assert "setFileAsTorrentPoster" in refresh_worker
print("PASS torrent metadata action is independent from the selected-file probe")

assert '#include "details_poster_order.h"' in details
poster_header = read(ROOT / "src/filer/details_poster_order.h")
assert "std::min(filePosterCount, posterCount)" in poster_header
assert "DetailsPosterOrder::catalogPosterInsertIndex(" in details
assert "libraryTorrent, filePosterCount, posterUrls.size()" in details
assert "if (catalogEntry && !catalog.title.empty()) heading" in details
tag_section = section(details, 'if (!categories.empty()) {', 'const std::string metadata = out.str();')
assert 'pplay::tr("Infohash")' in tag_section and "fileMediaName" not in details
print("PASS library title/hash layout and embedded-cover poster priority are explicit")

filer_ui = read(ROOT / "src/filer/filer.cpp")
for status in ("Updating metadata…", "Metadata updated", "Metadata update incomplete",
               "Metadata update failed", "Metadata update timed out"):
    assert status in details or status in filer_ui or status in read(ROOT / "data/common/romfs/lang/en.lang")
assert 'pplay::tr("Updating metadata…")' in filer_ui
print("PASS metadata refresh exposes localized request, completion, failure and timeout status")

# P2Play media probing belongs exclusively to the P2Play server.
file_media = section(client, "bool getFileMediaInfo(", "bool setFileAsTorrentPoster(")
assert '"/metadata"' in file_media and '"GET"' in file_media
assert '"POST"' not in file_media, "pPlay must not initiate P2Play probes with POST"
assert "status != 404" not in file_media
assert 'response.value("can_set_poster", false)' in file_media
preview = section(client, "bool previewTorrentLink(", "bool addTorrentLink(")
assert "addTorrent(cleanRoot(context)" in preview
preview_media = section(client, "void loadPreviewFileMedia(", "bool parseTorrentInfo(")
assert '/files/' in preview_media and '/metadata' in preview_media
assert '"GET"' in preview_media and '"POST"' not in preview_media
assert "std::max(timeout, 100)" in preview_media
header_info = read(ROOT / "src/net/p2play.h")
for field in ("previewFileIndex", "previewFileName", "previewMediaSummary", "previewHasCover"):
    assert field in header_info, f"TorrentInfo is missing {field}"
assert "previewMediaFile(torrent->files)" in preview_media
set_poster = section(client, "bool setFileAsTorrentPoster(", "std::string fileCoverPath(")
assert '"/files/" +' in set_poster and '"/poster"' in set_poster
media_info = read(ROOT / "src/media/media_info.h")
assert "p2playProbeDone" in media_info and "p2playCanSetTorrentPoster" in media_info
media_probe = read(ROOT / "src/media/media_probe.cpp")
probe_request = section(media_probe, "void MediaProbe::request(", "void MediaProbe::requestDuration(")
probe_background = section(media_probe, "void MediaProbe::requestBackground(", "void MediaProbe::clearBackground(")
probe_run_start = media_probe.find("int MediaProbe::run(")
assert probe_run_start >= 0
probe_run = media_probe[probe_run_start:]
assert "DeviceType::P2Play" in probe_request and "pending = false" in probe_request
assert "DeviceType::P2Play" in probe_background and "return;" in probe_background
assert "getFileMediaInfo" not in media_probe and "serverProbe" not in media_probe
assert "P2Play media probing is server-owned" in probe_run
assert "AVFormatContext *ctx = pplay::AvOpen::open(url, &error);" in probe_run
assert "pplay::Cover::save(ctx, url, &coverError);" in probe_run
assert "file.mediaInfo.p2playHasCover" in details and "!file.mediaInfo.p2playHasCover" in details
filer_selection = read(ROOT / "src/filer/filer.cpp")
mark_watched = section(filer_selection, "void Filer::markWatched(", "void Filer::markFolder(")
assert "DeviceType::P2Play" in mark_watched and "!pplay::P2Play::isLibraryFilePath(file.path)" in mark_watched
assert mark_watched.index("!pplay::P2Play::isLibraryFilePath(file.path)") < mark_watched.index("setWatchLaterWatched")
mark_folder = section(filer_selection, "void Filer::markFolder(", "void Filer::queueDurations(")
assert "DeviceType::P2Play" in mark_folder and "!pplay::P2Play::isLibraryDirectoryPath(dir.path)" in mark_folder
file_viewed = section(client, "bool setFileViewed(", "bool getFileProgress(")
assert "!isLibraryFilePath(filePath)" in file_viewed and "return false;" in file_viewed
file_progress = section(client, "bool getFileProgress(", "bool resetFileProgress(")
assert "!isLibraryFilePath(filePath)" in file_progress and "return false;" in file_progress
selection = section(filer_selection, "void Filer::setSelection(", "void Filer::scrollList(")
scroll_commit = section(filer_selection, "if (listScrolled) {", "if (!dragged) {")
assert "P2Play::isLibraryFilePath(file.path) ||" not in selection
assert "P2Play::isLibraryFilePath(selected.path) ||" not in scroll_commit
assert "probe->request(file)" not in selection or "OPT_MEDIA_PROBE" in selection
assert "probe->request(selected)" not in scroll_commit or "OPT_MEDIA_PROBE" in scroll_commit
file_job = section(details, "struct CatalogDetailsJob", "namespace {")
assert "P2Play::FileMediaInfo fileMedia" in file_job and "fileMediaLoaded" in file_job
worker = section(details, "int loadCatalogDetails(", "std::string catalogDate")
assert "P2Play::getFileMediaInfo(" in worker and "P2Play::isLibraryFilePath(job->path)" in worker
poll = section(details, "void DetailsView::pollCatalogDetails(", "void DetailsView::applyCatalogDetails(")
assert "file.mediaInfo = std::move(media)" in poll and "setFile(file)" in poll
assert "!f.mediaInfo.p2playProbeDone" in details
assert "media.p2playProbeDone = true;" in details
assert '"Set as torrent poster", Action::SetTorrentPoster' in details
assert "file.mediaInfo.p2playCanSetTorrentPoster" in details
assert "P2Play::setFileAsTorrentPoster(job->path" in details
poster_setup = section(details, "void DetailsView::setFile(", "std::string DetailsView::nextPoster()")
p2play_order = section(poster_setup, "if (pplay::P2Play::isLibraryFilePath(file.path)) {",
                       "} else {")
assert p2play_order.index("addPoster(p2playCover, true);") < p2play_order.index("addPoster(p2playFileCover, true);")
torrserver_order = section(poster_setup, "} else {", "if (changed && cachedCatalogDetails)")
assert torrserver_order.index("addPoster(info.cover, true);") < torrserver_order.index("addPoster(p2playCover, false);")
apply_details = section(details, "void DetailsView::applyCatalogDetails(", "void DetailsView::onPointerDown(")
assert 'catalog.posterSource == "probe"' in apply_details
assert 'startWith(catalog.posterSource, "embedded:")' in apply_details
assert "serverSelectedArtwork ? 0" in apply_details
print("PASS P2Play probes stay server-owned, torrent artwork wins before file fallback, TorrServer local probe path stays unchanged")


# The library listing already contains live download_speed in bytes/sec. Keep it
# account-scoped and render it as a human-readable rate without per-row requests.
activity = read(ROOT / "src/net/p2play_activity.h")
assert "observeRates(" in activity and "downloadRate(" in activity
assert "downloadRatesByAccount_" in activity
assert "g_activeLibraryCache.observeRates(cacheKey, observedRates, completeSnapshot)" in client
assert 'item.find("download_speed")' in client
assert "bool libraryDownloadSpeed(" in client
assert "libraryDownloadSpeed(file.path, &downloadSpeed)" in details
rate_formatter = read(ROOT / "src/net/format_rate.h")
assert '" bit/s"' in rate_formatter and '"kbit/s"' in rate_formatter and '"Mbit/s"' in rate_formatter and '"Gbit/s"' in rate_formatter
print("PASS library download rate is account-scoped, cached per listing and localized")

# List descriptions are public list metadata, cached off the UI thread and displayed
# only when the exact list root is selected. Cache contents survive session resets.
description_cache = section(client, "void rememberListDescription(",
                            "bool rememberListNameFromDiscovery(")
assert "g_catalogListDescriptions" in description_cache
assert "maxDescriptionBytes" in description_cache and "size() >= 64" in description_cache
list_index = section(client, "bool getCatalogLists(", "std::string cachedCatalogListName(")
assert "list.description" in list_index
assert "rememberListDescription(context, list.pubkey, list.description)" in list_index
description_lookup = section(client, "std::string cachedCatalogListDescription(",
                             "void rememberCatalogListNameFromPath(")
assert 'parts[0] != ".p2play"' in description_lookup and 'parts[1] != "list"' in description_lookup
assert "findListDescription(root, parts[2])" in description_lookup
assert "cachedCatalogListDescription(file.path)" in details_info
assert "encoding::fix(description)" in details_info
print("PASS list descriptions are cached, path-scoped to list roots and shown in Details")

list_status = section(client, 'if (parts.size() == 3 && parts[1] == "list")',
                      'fail("Unknown P2Play virtual path")')
assert 'status.find("description")' in list_status
assert "rememberListNameFromDiscovery" in list_status and "getCatalogLists(context" in list_status
list_entry = section(filer_navigation, "void Filer::enter(", "void Filer::exit(")
assert list_entry.find("rememberCatalogListNameFromPath") < list_entry.find("getDir(file.path)")
breadcrumb_split = section(breadcrumb, "std::vector<Breadcrumb::Entry> Breadcrumb::split(",
                           "Breadcrumb::Breadcrumb(")
assert "cachedCatalogListName" in breadcrumb_split
assert "getCatalogLists(" not in breadcrumb_split and "apiJson(" not in breadcrumb_split
session_reset = section(client, "void forgetFailures()", "} // namespace pplay::P2Play")
assert "g_catalogListNames.clear()" not in session_reset
assert "g_catalogListDescriptions.clear()" not in session_reset
print("PASS list names survive network resets and are cached before breadcrumb navigation")

# Linux text-entry caret hit testing and rendering must share soft-wrapped UTF-8 rows.
text_editor = read(ROOT / "src/app/keyboard.cpp")
text_editing = read(ROOT / "src/app/text_editing.h")
assert "visibleTextWrapped(" in text_editor
assert "cursorAtVisualLineX(" in text_editor
assert "visualLines(" in text_editing
assert "cursorAtVisualLineX(" in text_editing
print("PASS Linux text editor uses shared soft-wrap map for display and pointer caret")


# Catalog/list tags are user-facing Categories; per-torrent marks remain user Tags.
marks_route = section(core_p2play_api, "// GET /api/v1/library/marks",
                      "// GET /api/v1/library/torrents")
assert 'at(3) == "marks"' in marks_route
assert '"marks", values' in marks_route
library_marks_client = section(client, "bool getLibraryMarks(",
                               "bool updateTorrent(")
assert '"/api/v1/library/marks"' in library_marks_client
assert 'arrayAt(answer, "marks", &values)' in library_marks_client

detail_categories = section(details, "if (!categories.empty()) {",
                            "if (libraryTorrent)")
assert 'pplay::tr("Categories")' in detail_categories
dialog_workflow = read(ROOT / "src/filer/p2play_dialog_workflow.cpp")
catalog_categories = section(dialog_workflow,
                             "const auto categoryLabels = pplay::P2PlayListUi::visibleCatalogTags(catalog.tags);",
                             "for (auto &line : metadata)")
assert "if (!categoryLabels.empty())" in catalog_categories
assert 'pplay::tr("Categories")' in catalog_categories
assert 'catalogTagTranslationKey(categoryLabels[i])' in catalog_categories
assert "metadata.push_back(std::move(tags))" in catalog_categories

# Keep one Add action at the top level; search and category browsing belong in its dialog.
get_dir_start = client.find("std::vector<c2d::Io::File> getDirList(")
assert get_dir_start >= 0
get_dir = client[get_dir_start:]
root_start = get_dir.find("if (parts.empty()) {")
root_end = get_dir.find('if (parts.size() == 2 && parts[0] == ".p2play")', root_start)
assert root_start >= 0 and root_end > root_start
root_actions = get_dir[root_start:root_end]
assert root_actions.index('pplay::tr("Add torrent")') < root_actions.index('pplay::tr("History")')
assert 'pplay::tr("Sort and filter")' in root_actions
assert 'pplay::tr("Search torrents")' not in root_actions
assert 'pplay::tr("Browse categories")' not in root_actions

open_search = section(dialog_workflow, "void Filer::openP2PlaySearchDialog(",
                        "void Filer::rebuildP2PlaySearchDialog(")
assert "getCatalogLists(" not in open_search
assert "P2PlayWaitScope" not in open_search

add_dialog = section(dialog_workflow, "void Filer::openP2PlayAddDialog(",
                     "void Filer::searchP2PlayCatalog(")
assert '"add-search"' in add_dialog and '"Search torrents"' in add_dialog
assert '"add-browse-categories"' in add_dialog and '"Browse categories"' in add_dialog
assert '"add-manage-lists"' in add_dialog and '"Manage lists"' in add_dialog
assert "catalogCategoriesPath(" not in add_dialog
assert "getDirList(" not in add_dialog
assert "P2PlayWaitScope" not in add_dialog
add_actions = section(dialog_workflow, 'if (p2playDialogMode == P2PlayDialogMode::Add)',
                      "void Filer::searchP2Play(")
assert 'searchP2Play(p2playDialogContext)' in add_actions
assert 'action == "add-manage-lists"' in add_actions
assert "openP2PlayManageLists()" in add_actions
assert "catalogCategoriesPath(p2playDialogContext)" in add_actions
assert "getDir(target)" in add_actions
assert "getDiscoveredCatalogLists(" in section(
    dialog_workflow, "void Filer::openP2PlayManageLists(", "void Filer::rebuildP2PlayManageListsDialog(")
assert "p2playManageReturnToListSelection = false;" in add_actions

history_client = section(client, "bool getHistory(", "bool getCurrentUserRank(")
assert '"/api/v1/history"' in history_client
assert 'arrayAt(answer, "history", &items)' in history_client
assert '"/api/v1/progress"' not in history_client
per_file = section(client, "bool setFileProgress(", "bool getHistory(")
assert '"/files/"' in per_file and '"/progress"' in per_file
assert 'parts[2] == "progress"' in client
assert 'parts[1] == "history"' in client
assert 'isContinueWatchingPath' not in client
assert 'isHistoryPath' in client
print("PASS P2Play History client uses /history while per-file playback keeps /progress")

workflow = read(ROOT / ".github/workflows/main.yml")
assert 'CORE_SHA="012b94307347e84f21be8fb22c4aae0049acc03a"' in workflow
assert 'CORE_SHA="3dae86488ce8eadccae20da631e9dedb949a73fa"' in workflow
assert "P2Play strict typed tags and History endpoint" in workflow
assert "P2Play networking controls, late directory peer hints and MediaMesh version-peer diagnostics" in workflow

network_settings_menu = read(ROOT / "src/menus/menu_main.cpp")
network_settings_editor = read(ROOT / "src/menus/menu_main_options_submenu.cpp")
settings_client = read(ROOT / "src/net/p2play.cpp")
embedded = read(ROOT / "src/net/p2play_embedded.cpp")
assert 'add("EnableLPD"' in network_settings_menu
assert 'add("ForceEncrypt"' in network_settings_menu
assert 'add("DisablePEX"' in network_settings_menu
assert 'add("EnableIPv6"' in network_settings_menu
assert 'add("LPDIPv6"' in network_settings_menu
assert 'add("AllowPrivateDhtNodes"' in network_settings_menu
assert 'add("PublisherProxyEnabled"' in network_settings_menu
assert 'boolean("EnableIPv6", settings->enableIpv6)' in settings_client
assert 'boolean("EnableLPD", settings->enableLsd)' in settings_client
assert 'boolean("LPDIPv6", settings->enableLsdIpv6)' in settings_client
assert 'boolean("ForceEncrypt", settings->forceEncrypt)' in settings_client
assert 'boolean("DisablePEX", settings->disablePex)' in settings_client
assert 'config.log_path = logPath.c_str()' in embedded
assert 'setting == "EnableIPv6"' in network_settings_menu
assert 'setting == "LPDIPv6"' in network_settings_menu
assert 'setting == "EnableIPv6"' in network_settings_editor
assert 'setting == "LPDIPv6"' in network_settings_editor
assert 'updateSetting = "PublisherProxy"' in network_settings_editor
print("PASS pPlay network options and embedded pplay.log wiring match the selected P2Play core")
assert 'CORE_SHA="9943ccfb548c6bae236d3559f2d0643ccb18e3fb"' in workflow
assert "P2Play MediaMesh directory peer-hint diagnostics" in workflow

list_status_view = section(client,
                           'if (parts.size() == 3 && parts[1] == "list") {',
                           "const bool meta = status.value")
assert 'net.value("peer_hints", 0)' in list_status_view
assert 'pplay::tr("Peer hints")' in list_status_view
assert "peerHintSummary" in list_status_view
print("PASS pending MediaMesh subscription displays directory peer-hint diagnostics")

# Catalog category keys stay distinct in both the canonical English UI and Russian locale.
def language_entries(path):
    entries = {}
    for raw in read(path).splitlines():
        line = raw.strip()
        if not line or line.startswith("#") or "=" not in line:
            continue
        key, value = line.split("=", 1)
        entries[key.strip()] = value.strip()
    return entries

english = language_entries(ROOT / "data/common/romfs/lang/en.lang")
russian = language_entries(ROOT / "data/common/romfs/lang/ru.lang")
category_labels = {
    "Cartoon Movies": "Мультфильмы",
    "Cartoon Series": "Мультсериалы",
    "Cartoons": "Мультипликация",
    "Documentary Movies": "Документальные фильмы",
    "Documentary Series": "Документальные сериалы",
    "Documentaries": "Документалистика",
}
for key, translation in category_labels.items():
    assert english.get(key) == key, f"missing English catalog category key: {key}"
    assert russian.get(key) == translation, f"wrong Russian translation for {key}"
assert russian["Cartoon Movies"] != russian["Cartoon Series"]
assert russian["Documentary Movies"] != russian["Documentary Series"]
print("PASS catalog categories have separate human-readable names and translations")
print("PASS embedded marks API, catalog category labels and Add-dialog navigation stay aligned")

# Strict catalog tags have one endpoint and no old-server search fallback.
tag_loading = section(client, 'if ((parts.size() == 2 && parts[1] == "tags")', 'if ((parts.size() == 2 || parts.size() == 3) && parts[1] == "discover")')
assert '"/api/v1/catalog/tags"' in tag_loading
assert "searchResults(root, context, {}, {}, timeout" not in tag_loading
assert 'failure.find("HTTP 404")' not in tag_loading
assert not (ROOT / "ci/patch-p2play-catalog-tags.py").exists()
assert "parseIdentifierTagOrLegacy" not in client
print("PASS catalog category loading requires the typed tags endpoint without compatibility fallback")
