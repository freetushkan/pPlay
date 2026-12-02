#!/usr/bin/env python3
"""Guard the blocking wait overlay around synchronous P2Play search/tag catalog reads."""

from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def read(relative):
    value = (ROOT / relative).read_text(encoding="utf-8")
    if not value:
        raise AssertionError(f"{relative} is empty")
    return value


main_h = read("src/main.h")
main = read("src/main.cpp")
overlay_h = read("src/ui/wait_overlay.h")
overlay = read("src/ui/wait_overlay.cpp")
filer = read("src/filer/filer_dir.cpp")
p2play = read("src/net/p2play.cpp")
list_ui = read("src/net/p2play_list_ui.h")
ru = read("data/common/romfs/lang/ru.lang")
en = read("data/common/romfs/lang/en.lang")

assert "WaitOverlay *waitOverlay = nullptr;" in main_h
assert "void showWaitOverlay(const std::string &message);" in main_h
assert "waitOverlay = new WaitOverlay(this);" in main
assert "waitOverlay->show(message);" in main
assert "waitOverlay->onUpdate();" in main and "flip();" in main
assert "waitOverlay != nullptr && waitOverlay->isVisible()" in main
print("PASS wait overlay is rendered before blocking and consumes input")

assert "RectangleShape *backdrop" in overlay_h
assert "Color(0, 0, 0, 176)" in overlay
assert "panel->setFillColor" in overlay
assert 'icon->setIcon("wait.png"' in overlay
assert "messageText->setString(message)" in overlay
assert "messageText->getLocalBounds().width" in overlay
assert "const float rowWidth = iconSize + iconGap + textWidth;" in overlay
assert "const float rowLeft = center.x - rowWidth / 2.0f;" in overlay
assert "icon->setPosition(rowLeft + iconSize / 2.0f, center.y);" in overlay
assert "messageText->setPosition(rowLeft + iconSize + iconGap + textWidth / 2.0f, center.y);" in overlay
print("PASS wait overlay keeps the spinner immediately left of a jointly centered message")

get_dir = filer[filer.find("bool Filer::getDir("):]
show_at = get_dir.find("main->showWaitOverlay")
lock_at = get_dir.find("mutex->lock();", show_at)
hide_at = get_dir.find("main->hideWaitOverlay")
assert show_at >= 0 and lock_at >= 0 and show_at < lock_at
assert hide_at > lock_at
assert "isSearchResultsPath(p)" in get_dir
assert "isTorrentBrowsePath(p)" in get_dir
assert "isTagBrowsePath(p)" in get_dir
assert "isTagBrowsePath(path)" in get_dir
print("PASS catalog search and tag browse open/exit are covered before Filer locks")

assert "inline bool isTagBrowsePath(" in list_ui
assert "isAllRecordsPath(parts)" in list_ui and "isTagSearchPath(parts)" in list_ui
assert "P2PlayListUi::isTagBrowsePath(pathParts(path))" in p2play
assert "P2PlayListUi::isTorrentBrowsePath(pathParts(path))" in p2play
assert "P2PlayListUi::isAllRecordsPath(parts)" in p2play
assert 'virtualPath(context, {".p2play", "search"})' in p2play
assert "Wait = Пожалуйста, подождите…" in ru
assert "Wait = Please wait…" in en
print("PASS tag route classification and English/Russian wait labels are covered")

# Lists are a section at the P2Play network root; search, tag browsing and list
# entries are siblings inside that section, not flattened into the root or nested
# under the search-results screen.
catalog_root_start = p2play.find("if (parts.empty()) {", p2play.find("getDirList("))
catalog_root_end = p2play.find('if (parts.size() == 2 && parts[0] == ".p2play")', catalog_root_start)
catalog_root = p2play[catalog_root_start:catalog_root_end]
assert 'section("catalogs", "Lists");' in catalog_root
assert 'virtualPath(context, {".p2play", "list", list.pubkey})' not in catalog_root
catalog_section_start = p2play.find('if (parts[1] == "catalogs")', catalog_root_end)
catalog_section_end = p2play.find('if (parts[1] == "add")', catalog_section_start)
catalog_section = p2play[catalog_section_start:catalog_section_end]
search_pos = catalog_section.find('pplay::tr("Search lists…")')
tags_pos = catalog_section.find('pplay::tr("Browse tags")')
key_pos = catalog_section.find('pplay::tr("Open list by key…")')
lists_pos = catalog_section.find("for (const auto &list : catalogs)")
assert 0 <= search_pos < key_pos < lists_pos < tags_pos
assert 'virtualPath(context, {".p2play", "tags"})' in catalog_section
assert "getCatalogLists(context, timeout, &catalogs, &failure)" in catalog_section
assert 'section == "discover" || section == "lists" || section == "tags"' in p2play
discover_start = p2play.find('(parts.size() == 2 || parts.size() == 3) && parts[1] == "discover"')
discover_end = p2play.find('if (parts.size() == 2 && parts[1] == "lists")', discover_start)
discover_section = p2play[discover_start:discover_end]
assert 'pplay::tr("Browse tags")' not in discover_section
print("PASS Lists is a root section with sibling search/tag actions followed by the available lists")

modules = read("src/main_modules.cpp")
assert "P2Play::isLibraryListingPath(path)" in modules
assert "P2Play::isLibraryDirectoryPath(path)" in modules
assert "P2Play::isLibraryListingPath(currentPath)" in modules
assert "P2Play::isLibraryDirectoryPath(currentPath)" in modules
assert 'config->getOption(lastOption)->setString(path);' in modules
print("PASS P2Play startup restoration and saved location are restricted to the library")

filer_h = read("src/filer/filer.h")
filer = read("src/filer/filer.cpp")
filer_dir = read("src/filer/filer_dir.cpp")
tracks = read("src/player/player_tracks.cpp")
assert "bool returnToPlayerOnCancel = true" in filer_h
assert "pickReturnToPlayerOnCancel = returnToPlayerOnCancel" in filer_dir
assert "returnToPlayer && !player->getMpv()->isStopped()" in filer
assert '}, false);' in filer[filer.find('if (action == "add-file")'):]
assert "startPick(" in tracks and "setFullscreen(true)" in tracks
print("PASS .torrent cancellation is separate from the external-track picker")

details_h = read("src/filer/details_view.h")
details = read("src/filer/details_view.cpp")
p2play_client = read("src/net/p2play.cpp")
poster_h = read("src/filer/poster_loader.h")
poster = read("src/filer/poster_loader.cpp")
audio_view_h = read("src/player/audio_view.h")
audio_view = read("src/player/audio_view.cpp")

# Preserve the existing raw Texture* contract in both PosterLoader consumers.
assert "c2d::Texture *posterTexture = nullptr;" in details_h
assert "showPoster(c2d::Texture *texture)" in details_h
assert "c2d::Texture **texture" in poster_h
assert "Texture *texture = nullptr;" in details
assert "posterTexture = nullptr;" in details
assert "*texture = pplay::Image::load" in poster
assert "c2d::Texture *pictureTexture = nullptr;" in audio_view_h
assert "showPicture(c2d::Texture *texture)" in audio_view_h
assert "Texture *texture = nullptr;" in audio_view
assert "std::unique_ptr<c2d::Texture>" not in audio_view_h + audio_view + poster_h + poster
print("PASS PosterLoader and AudioView retain their established raw Texture* contract")

# Same-row updates preserve the loaded catalog poster and the Sprite texture.
assert "const bool artworkChanged = changed || info.cover != posterFileCover ||" in details
assert "if (artworkChanged) {" in details
assert "applyCatalogDetails(*cachedCatalogDetails, false);" in details
assert "!catalogMetadataRefreshRequested && !catalogMetadataRefreshPending" in details
assert "applyCatalogDetails(const pplay::P2Play::CatalogDetails &catalog, bool updatePoster)" in details
assert "if (updatePoster) {" in details
print("PASS same-row metadata refresh does not discard the visible poster")

# File-list waits remain bounded for direct add/preview and library-directory reads.
add_torrent = p2play_client[p2play_client.find("bool addTorrent("):p2play_client.find("bool addCatalogRecord(")]
assert '"/files?wait=" + std::to_string(waitSeconds)' in add_torrent
library_listing = p2play_client[p2play_client.find("std::vector<c2d::Io::File> getDirList("):]
assert '"/files?wait=" + std::to_string(waitSeconds)' in library_listing
assert "getCachedLibraryTorrentMedia" not in p2play_client
assert '"/api/v1/lists/discover"' in p2play_client
assert "rememberListNameFromDiscovery(root, path, pubkey, timeout);" in p2play_client
assert "const bool hasListName = name != item.end() && name->is_string()" in p2play_client
assert "if (hasListName) rememberListName(context, list.pubkey, list.name);" in p2play_client
print("PASS bounded torrent file-list waits and remote list-name fallback are retained")

discovery = read("src/net/discovery.cpp")
assert 'url + "api/v1/system/stats"' in discovery
assert 'url + "api/p2play/version"' in discovery
assert "active_sessions" in discovery and "cache_capacity" in discovery
print("PASS P2Play LAN discovery recognizes the current public system endpoint")

menus = read("src/menus/menu_main.cpp") + read("src/menus/menu_main_options_submenu.cpp")
assert 'item.value = "-";' not in menus
details_menu = read("src/filer/details_view.cpp")
assert "hints->setFlatButtons(true)" not in details_menu
print("PASS setting values are not replaced with dash placeholders and Details keeps standard buttons")

menu = read("src/menus/menu.cpp")
highlight_h = read("src/ui/highlight.h")
highlight_cpp = read("src/ui/highlight.cpp")
search_menu = read("src/menus/menu_main_options_submenu.cpp")
assert "highlight->snapTo({0, buttons[index]->getPosition().y});" in menu
assert "void snapTo(const c2d::Vector2f &position);" in highlight_h
assert "tween->setState(TweenState::Stopped);" in highlight_cpp
assert 'MenuItem retry("Search again", "", MenuItem::Position::Top);' in search_menu
assert 'retry.label = pplay::tr("No servers found");' in search_menu
assert 'items.emplace_back("Search again", "", MenuItem::Position::Top);' in search_menu
assert 'items.emplace_back("No servers found", "", MenuItem::Position::Top);' not in search_menu
print("PASS menu highlight rebuild and empty discovery result rows are stable")

filer = read("src/filer/filer.cpp")
assert "pointerClock.getElapsedTime().asMilliseconds() >= 500" not in filer
assert "if (pointerDragging && std::fabs(totalDy) > verticalThreshold)" in filer
print("PASS file-list touch scrolling starts as soon as the drag threshold is crossed")
