#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
CORE=""
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
g++ -std=c++17 -O2 -Wall -Wextra -Werror -Isrc/player tests/playback_watchdog.cpp -o "$TMP/watchdog"
"$TMP/watchdog"
if [[ "${OPTION_P2PLAY:-OFF}" == "ON" ]]; then
    CORE="${P2PLAY_EMBEDDED_SOURCE_DIR:-$PWD/third_party/P2Play}"
    g++ -std=c++17 -O2 -Wall -Wextra -Werror -pthread -Isrc/net tests/p2play_activity.cpp -o "$TMP/p2play-activity"
    "$TMP/p2play-activity"
fi
g++ -std=c++17 -O2 -Wall -Wextra -Werror -Isrc/net tests/format_rate.cpp -o "$TMP/format-rate"
"$TMP/format-rate"
if [[ "${OPTION_P2PLAY:-OFF}" == "ON" ]]; then
    g++ -std=c++17 -O2 -Wall -Wextra -Werror -Isrc/net tests/details_directory_type.cpp -o "$TMP/details-directory-type"
    "$TMP/details-directory-type"
fi
g++ -std=c++17 -O2 -Wall -Wextra -Werror -Isrc/app tests/input_text_mapping.cpp -o "$TMP/input-text-mapping"
"$TMP/input-text-mapping"
g++ -std=c++17 -O2 -Wall -Wextra -Werror -Isrc/app tests/text_editing.cpp -o "$TMP/text-editing"
"$TMP/text-editing"
if [[ "${OPTION_P2PLAY:-OFF}" == "ON" ]]; then
    g++ -std=c++17 -O2 -Wall -Wextra -Werror -Isrc/net tests/p2play_list_ui.cpp -o "$TMP/p2play-list-ui"
    "$TMP/p2play-list-ui"
    g++ -std=c++17 -O2 -Wall -Wextra -Werror -Isrc/net -Isrc/filer tests/p2play_service_help.cpp -o "$TMP/p2play-service-help"
    "$TMP/p2play-service-help"
    g++ -std=c++17 -O2 -Wall -Wextra -Werror -Isrc/net tests/p2play_file_index.cpp -o "$TMP/p2play-file-index"
    "$TMP/p2play-file-index"
fi
g++ -std=c++17 -O2 -Wall -Wextra -Werror tests/details_cache.cpp -o "$TMP/details-cache"
"$TMP/details-cache"
g++ -std=c++17 -O2 -Wall -Wextra -Werror -Isrc/filer tests/details_poster_order.cpp -o "$TMP/details-poster-order"
"$TMP/details-poster-order"
g++ -std=c++17 -O2 -Wall -Wextra -Werror -Isrc/net tests/net_time_check.cpp -o "$TMP/net-time-check"
"$TMP/net-time-check"
g++ -std=c++17 -O2 -Wall -Wextra -Werror -Isrc/app tests/modal_bounds.cpp -o "$TMP/modal-bounds"
"$TMP/modal-bounds"
g++ -std=c++17 -O2 -Wall -Wextra -Werror -Isrc/ui tests/dialog_scroll_layout.cpp -o "$TMP/dialog-scroll-layout"
"$TMP/dialog-scroll-layout"
g++ -std=c++17 -O2 -Wall -Wextra -Werror -Isrc/ui tests/dialog_shortcut_layout.cpp -o "$TMP/dialog-shortcut-layout"
"$TMP/dialog-shortcut-layout"
g++ -std=c++17 -O2 -Wall -Wextra -Werror -Isrc/app tests/android_touch_mode.cpp -o "$TMP/android-touch-mode"
"$TMP/android-touch-mode"
g++ -std=c++17 -O2 -Wall -Wextra -Werror -Isrc/app tests/android_safe_area.cpp -o "$TMP/android-safe-area"
"$TMP/android-safe-area"
g++ -std=c++17 -O2 -Wall -Wextra -Werror -Isrc/menus tests/menu_layout.cpp -o "$TMP/menu-layout"
"$TMP/menu-layout"
g++ -std=c++17 -O2 -Wall -Wextra -Werror -Isrc/ui tests/focus_navigator.cpp -o "$TMP/focus-navigator"
"$TMP/focus-navigator"
g++ -std=c++17 -O2 -Wall -Wextra -Werror -Isrc/ui tests/scroll_state.cpp -o "$TMP/scroll-state"
"$TMP/scroll-state"
if [[ "${OPTION_P2PLAY:-OFF}" == "ON" ]]; then
    g++ -std=c++17 -pthread -I"$CORE/src/core" tests/p2play_http_shutdown.cpp "$CORE/src/core/http.cpp" -o "$TMP/http"
    for scenario in 0 1 2; do timeout 5 "$TMP/http" "$scenario"; done
fi
incs=(-Ilibcross2d/include -Ilibcross2d/source/platforms/glad/gl2/include)
while IFS= read -r dir; do incs+=("-I$dir"); done < <(find src -type d)
read -ra deps <<< "$(pkg-config --cflags sdl2 freetype2 libpng mpv libavformat libavcodec libavfilter libavutil libass libcurl)"
flags=(-std=c++17 -O1 -D__LINUX__ -D__SDL2__ -D__GL2__ -D__GLAD__)
if [[ "${OPTION_P2PLAY:-OFF}" == "ON" ]]; then
    g++ "${flags[@]}" "${incs[@]}" "${deps[@]}" -pthread -I"$CORE/src/core" \
        tests/p2play_embedded_shutdown.cpp src/net/p2play_embedded.cpp "$CORE/src/core/http.cpp" -o "$TMP/embedded"
    timeout 5 "$TMP/embedded"
    timeout 5 "$TMP/embedded" delayed
fi
g++ "${flags[@]}" "${incs[@]}" "${deps[@]}" -ffunction-sections -fdata-sections \
    tests/mpv_resync.cpp src/player/mpv_props.cpp -Wl,--gc-sections,--wrap=mpv_get_property -lmpv -pthread -o "$TMP/resync"
ffmpeg -hide_banner -loglevel error -f lavfi -i 'color=c=blue:s=160x90:r=24:d=8' -c:v mpeg4 -y "$TMP/test.mp4"
timeout 15 "$TMP/resync" "$TMP/test.mp4"
bash ci/run-gradle-group-test.sh
bash ci/summarize-diagnostics-test.sh
python3 tests/mpv_keep_open_smoke.py
