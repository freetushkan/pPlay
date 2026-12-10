#!/usr/bin/env python3
"""Guard the pPlay UI fixes for embedded startup, History activation and platform input."""

from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def read(path):
    value = (ROOT / path).read_text(encoding="utf-8")
    if not value:
        raise AssertionError(f"{path} is empty")
    return value


filer_dir = read("src/filer/filer_dir.cpp")
assert "waitForEmbeddedStartup" in filer_dir
assert "isEmbeddedNetwork(p)" in filer_dir
assert "!pplay::Io::get()->embeddedReady()" in filer_dir
assert "waitForEmbeddedStartup || (p2playNetwork" in filer_dir
print("PASS built-in P2Play startup presents the modal before waiting for readiness")

filer = read("src/filer/filer.cpp")
open_start = filer.index("bool opensImmediately")
open_end = filer.index("\n}", open_start)
opens_immediately = filer[open_start:open_end]
assert "isContinueWatchingPath" not in opens_immediately
p2play = read("src/net/p2play.cpp")
service_start = p2play.index("bool isServiceEntry(")
service_end = p2play.index("\n    }", service_start)
service_entry = p2play[service_start:service_end]
assert 'p[1] != "history"' in service_entry
assert "bool isHistoryPath(" in p2play
print("PASS History is excluded from immediate service-row activation and follows normal double-click navigation")

text_input = read("src/ui/text_input.cpp")
text_header = read("src/ui/text_input.h")
dialog = read("src/ui/dialog.cpp")
keyboard = read("src/app/keyboard.cpp")
request_start = text_input.index("bool TextInput::requestKeyboard()")
request_end = text_input.index("\n}", request_start)
request = text_input[request_start:request_end]
assert "std::string edited = value;" in request
assert "pplay::Keyboard::edit(placeholder, edited, false)" in request
assert "setText(edited);" in request
assert "return true;" in request
assert "bool requestKeyboard();" in text_header
assert "if (input->requestKeyboard())" in dialog
assert "onTextInputChange(&rows[inputIndex].item, input->text())" in dialog
assert "#if defined(__PS4__) || defined(__PS5__)" in dialog
assert "std::vector<uint16_t> buffer = toUtf16(text);" in keyboard
assert "param.inputTextBuffer = reinterpret_cast<wchar_t *>(buffer.data());" in keyboard
assert "text = toUtf8(buffer.data());" in keyboard
print("PASS PlayStation IME receives the current text and accepts an empty replacement")

main = read("src/main.cpp")
config = read("src/app/pplay_config.h") + read("src/app/pplay_config.cpp")
platform = read("src/app/platform.cpp") + read("src/app/platform.h")
menu = read("src/menus/menu_main.cpp")
activity = read("android/app/src/main/java/com/freetushkan/pplay/PPlayActivity.java")
status_box = read("src/ui/status_box.cpp")
assert "Platform::safeSideInsets(baseSize.x, baseSize.y, true)" in main
assert "manualSideMargins" not in main + platform
assert "OPT_ANDROID_SAFE_MARGIN_LEFT" not in config
assert "OPT_ANDROID_SAFE_MARGIN_RIGHT" not in config
assert "OPT_ANDROID_SAFE_AREA" not in config
assert "Left screen edge margin" not in menu
assert "Right screen edge margin" not in menu
assert "getDisplayCutout()" in activity
assert "getSafeInsetLeft()" in activity and "getSafeInsetRight()" in activity
assert "public static String getDisplayDensity()" in activity
assert "Platform::interfaceScales()" in main
assert "AndroidDpiScale::forDpi(dpi)" in platform
print("PASS Android layout always uses WindowInsets cutout/rounded-corner insets; manual margins are gone")
print("PASS Android density JNI lookup feeds independent main, OSD and menu scale curves")
assert "OPT_SHOW_MENU_BUTTON" in status_box
assert "std::round(42 * sc.y)" in status_box
assert "float left = std::round(22 * sc.x) + menuButtonInset;" in status_box
print("PASS main-screen StatusBox content leaves the breadcrumb menu button clear")
assert "#elif defined(__SWITCH__)" in main
assert 'config->getOption(OPT_UI_SCALE)->setFloat(1.4f);' in main
assert 'config->getOption(OPT_OSD_SCALE)->setFloat(1.2f);' in main
assert 'config->getOption(OPT_MENU_SCALE)->setFloat(1.1f);' in main
assert "if (config->needsDpiScale())" in main
print("PASS Switch first-run defaults set main=1.4, OSD=1.2 and menu=1.1")

breadcrumb = read("src/filer/breadcrumb.cpp")
breadcrumb_header = read("src/filer/breadcrumb.h")
round_rect = read("src/ui/round_rect.cpp")
round_rect_header = read("src/ui/round_rect.h")
focus_start = breadcrumb.index("void Breadcrumb::updateFocusBorders()")
focus_end = breadcrumb.index("\n}\n", focus_start)
focus_update = breadcrumb[focus_start:focus_end]
assert "currentBorder" not in breadcrumb + breadcrumb_header
assert "if (!focused || focusIndex < 0) return;" in focus_update
assert focus_update.index("if (!focused || focusIndex < 0) return;") < focus_update.index("setBorder(")
assert "new RoundRect({1.0f, 1.0f}, -1.0f, thickness)" in breadcrumb
assert "float outlineThickness;" in round_rect_header
assert "alpha *= 1.0f - innerAlpha;" in round_rect
print("PASS breadcrumb frames are focus-only and use rounded outlines")

input_map_header = read("src/app/input_map.h")
input_map = read("src/app/input_map.cpp")
assert "void setTextInputNavigation(bool active);" in input_map_header
assert "bool g_textInputNavigation = false;" in input_map
assert "return heldMs < 150 ? 150 : 50;" in input_map
assert "pplay::InputMap::setTextInputNavigation(focused);" in text_input
print("PASS focused text inputs use a 150 ms initial and 50 ms cursor repeat interval")

playback_stats = read("src/net/playback_stats.h")
p2play = read("src/net/p2play.cpp")
playback = read("src/player/player_playback.cpp")
osd = read("src/player/player_osd.cpp")
assert "cacheFilledBytes" in playback_stats and "cacheCapacityBytes" in playback_stats
assert '"/api/v1/torrents/" + pplay::Http::escape(hash) + "/cache"' in p2play
assert 'cacheFilledBytes = filled->get<int64_t>()' in p2play
assert "statsCache.cacheFilledBytes = result.cacheFilledBytes;" in playback
assert 'if (!player->isP2PlayPlayback() && stats.cacheFilledBytes >= 0 && stats.cacheCapacityBytes > 0)' in osd
info_overlay = read("src/player/player_controls.cpp")
subtitle_line = info_overlay.index('out << pplay::tr("Subtitles")')
mpv_cache_line = info_overlay.index('out << pplay::tr("Cache")')
p2play_cache_line = info_overlay.index('out << pplay::tr("P2Play cache")')
assert subtitle_line < mpv_cache_line < p2play_cache_line
assert "mpv->getCacheSpeed()" in info_overlay and "mpv->getSpeed()" in info_overlay
assert "stats.cacheDetailsAvailable" in info_overlay
assert "stats.cacheFilledBytes" in info_overlay and "stats.cacheCapacityBytes" in info_overlay
assert "stats.cacheStorage" in info_overlay
assert "Torrent pieces" not in info_overlay and "Stream readers" not in info_overlay
assert "reader.start" not in info_overlay and "reader.end" not in info_overlay
assert "pplay::shouldPollPlaybackStats(osdVisible, isInfoVisible())" in playback
print("PASS Info keeps the MPV cache line first and shows only a concise P2Play cache summary below it")

network_config = read("src/app/pplay_config.cpp")
network_config_header = read("src/app/pplay_config.h")
io = read("src/app/io.cpp")
io_header = read("src/app/io.h")
embedded = read("src/net/p2play_embedded.cpp")
embedded_header = read("src/net/p2play_embedded.h")
p2play_client = read("src/net/p2play.cpp")
utility = read("src/app/utility.cpp")
assert '"_OWNER_TOKEN"' in network_config and '"owner_token"' in network_config
assert "networkOwnerTokenOption" in network_config_header
assert "Utility::sha256hash(ownerToken)" in io
assert "ownerToken(const std::string &url)" in io_header
assert "ownerToken, httpPort, loopbackOnly" in embedded
assert "ownerToken(context)" in p2play_client
assert "Utility::sha256hash" in utility
print("PASS embedded P2Play storage is isolated by SHA-256 of the stable owner API token")

owner_token_patch = read("ci/patches/p2play-owner-token.patch")
assert "const char *owner_token;" in owner_token_patch
assert "std::string Auth::setOwnerToken(const std::string &token)" in owner_token_patch
assert "c.ownerToken = config->owner_token;" in owner_token_patch
print("PASS embedded P2Play core receives the configured stable owner API token")
