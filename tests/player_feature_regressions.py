#!/usr/bin/env python3
"""Static regression checks for player OSD activity, external audio choice and miniature controls."""

from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def read(path: str) -> str:
    return (ROOT / path).read_text(encoding="utf-8")


player = read("src/player/player.cpp")
player_header = read("src/player/player.h")
player_playback = read("src/player/player_playback.cpp")
player_controls = read("src/player/player_controls.cpp")
osd = read("src/player/player_osd.cpp")
osd_header = read("src/player/player_osd.h")
torrserve_h = read("src/net/torrserve.h")
torrserve = read("src/net/torrserve.cpp")
p2play_h = read("src/net/p2play.h")
p2play = read("src/net/p2play.cpp")

assert "bool Player::hasNetworkPlaybackStats() const" in player
stats_gate = player[player.index("bool Player::hasNetworkPlaybackStats() const"):
                    player.index("pplay::PlaybackStats Player::getNetworkPlaybackStats()")]
assert "isSavedCopy()" in stats_gate
assert "DeviceType::TorrServe" in stats_gate and "DeviceType::P2Play" in stats_gate
assert "const bool osdVisible = osd != nullptr && osd->isShown();" in player_playback
assert "shouldPollPlaybackStats(osdVisible, isInfoVisible())" in player_playback
stats_header = read("src/net/playback_stats.h")
assert "return osdVisible || infoVisible;" in stats_header
assert "if (isInfoVisible())" in player_playback or "isInfoVisible()" in player_playback
assert "new pplay::Worker(playbackStatsThread, this)" in player_playback
assert "getPlaybackStats(path, timeout" in player_playback
assert "statsRequestClock.getElapsedTime().asSeconds() < 2.0f" in player_playback
assert "if (result.connectedSeeders >= 0)" in player_playback
assert "std::isfinite(result.downloadBytesPerSecond)" in player_playback
assert "statsCache = result;" not in player_playback
assert "void Player::updateBufferingStatus()" in player_playback
assert "mpv->isPausedForCache()" in player_playback
assert "!userPaused && mpv->isPausedForCache()" in player_playback
assert "if (!switchPaused && !cachePaused)" in player_playback
assert "userPaused = paused;" in player_playback
assert "const bool pauseRequested = userPaused || switchPaused;" in player_playback
assert "userPaused = loadPaused;" in player
assert "userPaused = true;" in player
assert "userPaused = false;" in player
assert "bool paused = userPaused || (mpv->isPaused() && !mpv->isPausedForCache()) || mpv->isAtEnd();" in player_controls
assert 'getString("paused-for-cache") == "yes"' not in player_playback
assert 'show("Wait", "Buffering", true)' in player_playback
assert 'hideIfMessage("Buffering")' in player_playback
status_box_h = read("src/ui/status_box.h")
status_box = read("src/ui/status_box.cpp")
assert "void hideIfMessage(const std::string &message);" in status_box_h
assert "currentMessage == pplay::tr(message)" in status_box
assert 'getDouble("demuxer-cache-duration", -1)' in player_controls
assert "std::isfinite(cacheDuration) && cacheDuration >= 0.0" in player_controls
assert 'out << "—";' in player_controls
assert "pplay::RateFormat::bytesPerSecond(stats.downloadBytesPerSecond)" in osd
assert "fetchTorrents(apiRoot(path), std::max(1, timeout), &ok, true)" in torrserve
assert "if (!forceRefresh && cacheFresh)" in torrserve
assert "if (!forceRefresh && refreshedWhileWaiting)" in torrserve
assert "std::vector<Torrent> fetchTorrents(const std::string &root, int timeout, bool *ok);" not in torrserve
assert "connected_seeders" in p2play and "download_speed" in p2play
assert "getPlaybackStats(const std::string &filePath" in p2play_h
assert "connectedSeeders" in torrserve and "downloadSpeed" in torrserve
assert "getPlaybackStats(const std::string &path" in torrserve_h
assert 'pplay::tr("Seeds")' in osd and '"—"' in osd
assert "bool isShown() const;" in osd_header

external_h = read("src/media/external_tracks.h")
external = read("src/media/external_tracks.cpp")
tracks = read("src/player/player_tracks.cpp")
menus = read("src/player/player_menus.cpp")
submenu_h = read("src/menus/menu_video_submenu.h")
submenu = read("src/menus/menu_video_submenu.cpp")
assert "audioTrackExtensions()" in external_h and "videoExtensions()" in external_h
assert "std::vector<std::string> result = audioExtensions()" in external
assert "bool isVideo(const std::string &name)" in external_h
assert "audio ? pplay::ExternalTracks::audioTrackExtensions()" in tracks
assert "externalSelectVideo = pplay::ExternalTracks::isVideo(pickedPath)" in tracks
assert "externalAudioChoiceIds = std::move(matches)" in tracks
assert "setCloseOnSelection(true)" in menus
assert "externalAudioChoiceMenu" in menus
assert "setCloseOnSelection(bool enabled)" in submenu_h
assert "if (closeOnSelection && type == MENU_VIDEO_TYPE_AUD" in submenu
assert 'items.emplace_back("Add file", "", MenuItem::Position::Top, MENU_TRACK_ADD);' in menus
assert 'items.emplace_back("Reset external audio bindings", "", MenuItem::Position::Top, MENU_TRACK_RESET);' in menus
assert "if (type == MENU_VIDEO_TYPE_AUD && item->id == MENU_TRACK_RESET)" in submenu
assert "void Player::resetExternalAudioBindings()" in tracks
assert "[](const pplay::ExternalTracks::Track &track) { return track.audio; }" in tracks
assert "ExternalTracks::save(playingKey, externalBindings)" in tracks
assert "externalCarry[0].clear()" in tracks
assert "Reset external audio bindings =" in read("data/common/romfs/lang/en.lang")
assert "Reset external audio bindings =" in read("data/common/romfs/lang/ru.lang")

open_picker_h = read("src/ui/open_file_dialog.h")
open_picker = read("src/ui/open_file_dialog.cpp")
main_h = read("src/main.h")
main_cpp = read("src/main.cpp")
assert "using FileFilter = std::function<bool(const std::string &)>;" in open_picker_h
assert "FileFilter includeFile = {}" in open_picker_h
assert "if (includeFile && !includeFile(file.path)) continue;" in open_picker
assert "std::function<bool(const std::string &)> includeFile = {}" in main_h
assert "std::move(includeFile)" in main_cpp
assert "io->originalPath(path)" in tracks
assert "addExcluded(file.path)" in tracks
assert "for (const auto &track : externalBindings)" in tracks
assert "for (const auto &track : externalAll)" in tracks
assert "return std::find(excludedAudioPaths.begin(), excludedAudioPaths.end(), key)" in tracks

filer = read("src/filer/filer.cpp")
assert "keys & (Input::A | Input::X)" in filer
assert "void Player::updateMiniatureControls()" in player
assert "miniatureMoveArrows" in player and "miniatureCorners" in player
assert "miniatureExpandBack" not in player and "miniatureExpandIcon" not in player
assert "miniatureExpandBack" not in player_header and "miniatureExpandIcon" not in player_header
assert "miniatureCorners" in player_header
assert "Move miniature" in read("src/filer/details_view.cpp")
assert "case Action::MoveMiniature:" in filer
assert "player->moveMiniature(-step, 0.0f)" in filer
assert "player->moveMiniature(step, 0.0f)" in filer
assert "player->moveMiniature(0.0f, -step)" in filer
assert "player->moveMiniature(0.0f, step)" in filer
assert "SDL_CONTROLLERTOUCHPADMOTION" in read("src/app/input_map.cpp")
assert "setPanelRect" in read("src/filer/details_view.cpp")
assert "detailsPanelFullWidth * 0.7f" in filer
assert "detailsScrim->setFillColor" in filer
assert "player->setFullscreen(true)" in filer
io_source = read("src/app/io.cpp")
mpv_source = read("src/player/mpv.cpp")
network_menu = read("src/menus/menu_main.cpp")
assert "return 10;" in io_source
assert "std::max(10, megabytes)" in mpv_source
assert '"cache-pause-wait", "5"' in mpv_source
assert '"cache-pause-initial", "yes"' in mpv_source
assert "updateBufferingStatus();" in player
assert '" buffer"' in network_menu
assert "key + \" buffer\"" in network_menu
assert "case 16: // MPV demux buffer for ordinary network streams" in read("src/app/pplay_config.cpp")
assert "miniaturePosition.x = -inset" in player
assert "miniaturePosition.x = minX + inset" in player

assert "info_keys" not in player_header
assert "info_keys" not in player
assert "info_keys" not in read("src/player/player_controls.cpp")
print("PASS player OSD network activity is asynchronous, OSD-gated, cached and excludes saved copies")
print("PASS external video containers expose a deferred multi-aid chooser")
print("PASS miniature affordances, edge gap, Player-key fullscreen and information-only overlay")
