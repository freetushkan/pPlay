#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
CORE="${P2PLAY_EMBEDDED_SOURCE_DIR:-$PWD/third_party/P2Play}"
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
g++ -std=c++17 -O2 -Wall -Wextra -Werror -Isrc/player tests/playback_watchdog.cpp -o "$TMP/watchdog"
"$TMP/watchdog"
g++ -std=c++17 -O2 -Wall -Wextra -Werror -pthread -Isrc/net tests/p2play_activity.cpp -o "$TMP/p2play-activity"
"$TMP/p2play-activity"
g++ -std=c++17 -O2 -Wall -Wextra -Werror -Isrc/net tests/format_rate.cpp -o "$TMP/format-rate"
"$TMP/format-rate"
g++ -std=c++17 -O2 -Wall -Wextra -Werror -Isrc/net tests/details_directory_type.cpp -o "$TMP/details-directory-type"
"$TMP/details-directory-type"
g++ -std=c++17 -O2 -Wall -Wextra -Werror -Isrc/app tests/input_text_mapping.cpp -o "$TMP/input-text-mapping"
"$TMP/input-text-mapping"
g++ -std=c++17 -O2 -Wall -Wextra -Werror -Isrc/app tests/text_editing.cpp -o "$TMP/text-editing"
"$TMP/text-editing"
g++ -std=c++17 -O2 -Wall -Wextra -Werror -Isrc/net tests/p2play_list_ui.cpp -o "$TMP/p2play-list-ui"
"$TMP/p2play-list-ui"
g++ -std=c++17 -O2 -Wall -Wextra -Werror -Isrc/net tests/p2play_file_index.cpp -o "$TMP/p2play-file-index"
"$TMP/p2play-file-index"
g++ -std=c++17 -O2 -Wall -Wextra -Werror tests/details_cache.cpp -o "$TMP/details-cache"
"$TMP/details-cache"
g++ -std=c++17 -O2 -Wall -Wextra -Werror -Isrc/filer tests/details_poster_order.cpp -o "$TMP/details-poster-order"
"$TMP/details-poster-order"
g++ -std=c++17 -O2 -Wall -Wextra -Werror -Isrc/net tests/net_time_check.cpp -o "$TMP/net-time-check"
"$TMP/net-time-check"
g++ -std=c++17 -O2 -Wall -Wextra -Werror -Isrc/app tests/modal_bounds.cpp -o "$TMP/modal-bounds"
"$TMP/modal-bounds"
g++ -std=c++17 -O2 -Wall -Wextra -Werror -Isrc/app tests/android_touch_mode.cpp -o "$TMP/android-touch-mode"
"$TMP/android-touch-mode"
g++ -std=c++17 -O2 -Wall -Wextra -Werror -Isrc/app tests/android_safe_area.cpp -o "$TMP/android-safe-area"
"$TMP/android-safe-area"
# The core must either contain the legacy pPlay shutdown patch or its native
# joinable client-worker lifecycle (used by the current embedded revision).
if git -C "$CORE" apply --reverse --check "$PWD/ci/patches/p2play-http-shutdown.patch"; then
    echo "PASS embedded P2Play HTTP shutdown compatibility patch"
elif grep -q 'struct ClientWorker' "$CORE/src/core/http.hpp" \
    && grep -q 'void HttpServer::reapWorkers(bool all)' "$CORE/src/core/http.cpp" \
    && grep -q 'worker->thread.join()' "$CORE/src/core/http.cpp"; then
    echo "PASS embedded P2Play native joinable HTTP workers"
else
    echo "Embedded P2Play has neither the compatibility patch nor native joinable workers" >&2
    exit 1
fi
python3 ci/patch-p2play-catalog-tags.py --check "$CORE"
python3 tests/p2play_catalog_metadata.py "$CORE"
python3 tests/p2play_wait_overlay.py
python3 tests/menu_network_focus.py
g++ -std=c++17 -O2 -Wall -Wextra -Werror -Isrc/menus tests/menu_layout.cpp -o "$TMP/menu-layout"
"$TMP/menu-layout"
g++ -std=c++17 -O2 -Wall -Wextra -Werror -Isrc/ui tests/focus_navigator.cpp -o "$TMP/focus-navigator"
"$TMP/focus-navigator"
g++ -std=c++17 -O2 -Wall -Wextra -Werror -Isrc/ui tests/scroll_state.cpp -o "$TMP/scroll-state"
"$TMP/scroll-state"
g++ -std=c++17 -pthread -I"$CORE/src/core" tests/p2play_http_shutdown.cpp "$CORE/src/core/http.cpp" -o "$TMP/http"
for scenario in 0 1 2; do timeout 5 "$TMP/http" "$scenario"; done
incs=(-Ilibcross2d/include -Ilibcross2d/source/platforms/glad/gl2/include)
while IFS= read -r dir; do incs+=("-I$dir"); done < <(find src -type d)
read -ra deps <<< "$(pkg-config --cflags sdl2 freetype2 libpng mpv libavformat libavcodec libavfilter libavutil libass libcurl)"
flags=(-std=c++17 -O1 -D__LINUX__ -D__SDL2__ -D__GL2__ -D__GLAD__)
g++ "${flags[@]}" "${incs[@]}" "${deps[@]}" -pthread -I"$CORE/src/core" \
    tests/p2play_embedded_shutdown.cpp src/net/p2play_embedded.cpp "$CORE/src/core/http.cpp" -o "$TMP/embedded"
timeout 5 "$TMP/embedded"
timeout 5 "$TMP/embedded" delayed
g++ "${flags[@]}" "${incs[@]}" "${deps[@]}" -ffunction-sections -fdata-sections \
    tests/mpv_resync.cpp src/player/mpv_props.cpp -Wl,--gc-sections,--wrap=mpv_get_property -lmpv -pthread -o "$TMP/resync"
ffmpeg -hide_banner -loglevel error -f lavfi -i 'color=c=blue:s=160x90:r=24:d=8' -c:v mpeg4 -y "$TMP/test.mp4"
timeout 15 "$TMP/resync" "$TMP/test.mp4"
python3 tests/mpv_keep_open_smoke.py
