# Follow-up regression tests (Linux)

Run `bash tests/run-followup.sh` after preparing the pinned embedded core with
`ci/prepare-p2play-embedded.sh`. Requires g++, pkg-config, timeout, ffmpeg, libmpv
and the development headers used by pPlay (SDL2/GLAD/FreeType/FFmpeg/libass/curl).
No Switch toolchain is used by these tests.

- `details_directory_type.cpp`: tests the production path classifier used by the details panel: P2Play service folders remain unlabeled, torrent roots show Torrent, nested content folders show Directory, and TorrServer [all files] remains a service shortcut.
- `net_time_check.cpp`: tests the production consensus rule for startup clock checks: one stale endpoint cannot trigger a warning, two agreeing sources can, a majority wins over one outlier, and conflicting clusters fail closed.
- `modal_bounds.cpp`: tests the production axis-aligned button-background helper for translation, non-uniform scaling, 90-degree rotation and reflection. The transform composition itself remains in the UI call site.
- `p2play_list_ui.cpp`: tests service-folder icon mapping, tag normalization/internal-tag filtering, All records/tag route parsing, infohash identity and the 300-record lazy browse limit.
- `p2play_wait_overlay.py`: guards the translucent modal overlay, input blocking, pre-lock rendering, search/tag route coverage and localized wait labels.
- `ci/patch-p2play-catalog-tags.py`: applies/verifies an exact-anchor, idempotent update to the pinned embedded core. The compact `/api/v1/catalog/tags` route streams signed records into a bounded unique-tag set without retaining the catalog; older external servers use the existing bounded search fallback.
- `p2play_activity.cpp`: also stress-tests concurrent partial updates to the shared activity cache; distinct torrent hashes must not overwrite one another.
- `p2play_http_shutdown.cpp`: compiles the actual embedded HTTP implementation;
  tests idle listener, incomplete HTTP headers and incomplete HTTP body. The last
  two cases hang with the unpatched pinned e33886c core (external timeout required).
- `p2play_embedded_shutdown.cpp`: compiles the actual pPlay lifecycle wrapper and
  patched HTTP server, stubbing the torrent core C API. Tests shutdown with a live
  incomplete HTTP connection, shutdown during startup, repeated shutdown and
  rejection of activation after shutdown. Does not test libtorrent shutdown.
- `mpv_resync.cpp`: compiles the actual `mpv_props.cpp` against system libmpv,
  using a minimal headless Mpv constructor/destructor. Tests load/duration,
  repeated paused seeks, rapid pause/resume, file replacement and stop. A linker
  wrapper asserts zero synchronous property reads for pause/idle/EOF/duration/time.
  This is not an OSD rendering or hardware-decoding test.
- `mpv_keep_open_smoke.py`: pre-existing EOF/replay contract test.

The nested dependency patch is stored in pPlay's `ci/patches` and applied by the
prepare script; no separate push to P2Play is required. Its reverse-check makes
repeated preparation idempotent; incompatible core revisions fail explicitly.

- `focus_navigator.cpp`: exercises the shared directional focus contract for horizontal groups, disabled items, explicit links, grids and wrapping.
- `scroll_state.cpp`: exercises content/viewport bounds, touch/key offset clamping and shared scrollbar thumb geometry.

- `filer_pointer_activation.cpp`: tests the production Filer activation contract: mouse single/double-click, touch focus-first/open-second-tap, long-tap context menu, immediate P2Play service-row opening and right-click context behavior.
