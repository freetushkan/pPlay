#!/usr/bin/env python3
"""Static regression checks for player OSD activity, external audio choice and miniature controls."""

from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def read(path: str) -> str:
    return (ROOT / path).read_text(encoding="utf-8")


player = read("src/player/player.cpp")
player_header = read("src/player/player.h")
player_playback = read("src/player/player_playback.cpp")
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
assert "osd == nullptr || !osd->isShown()" in player_playback
assert "new pplay::Worker(playbackStatsThread, this)" in player_playback
assert "getPlaybackStats(path, timeout" in player_playback
assert "statsRequestClock.getElapsedTime().asSeconds() < 4.0f" in player_playback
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
assert "miniatureMoveArrows" in player and "miniatureExpandBack" in player
assert "miniaturePosition.x = -inset" in player
assert "miniaturePosition.x = minX + inset" in player

assert "info_keys" not in player_header
assert "info_keys" not in player
assert "info_keys" not in read("src/player/player_controls.cpp")
print("PASS player OSD network activity is asynchronous, OSD-gated, cached and excludes saved copies")
print("PASS external video containers expose a deferred multi-aid chooser")
print("PASS miniature affordances, edge gap, Player-key fullscreen and information-only overlay")
