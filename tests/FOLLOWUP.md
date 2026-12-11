# Follow-up regression tests (Linux)

Run `bash tests/run-followup.sh` after preparing the pinned embedded core with
`ci/prepare-p2play-embedded.sh`. Requires g++, pkg-config, timeout, ffmpeg, libmpv
and the development headers used by pPlay (SDL2/GLAD/FreeType/FFmpeg/libass/curl).
No Switch toolchain is used by these tests.

The follow-up suite contains behaviour tests, not assertions about source-code
fragments or function names. The old source-shape checks and references to retired
P2Play patch files have been removed.

- `details_directory_type.cpp`: exercises the production path classifier used by the details panel: P2Play service folders remain unlabeled, torrent roots show Torrent, nested content folders show Directory, and TorrServer [all files] remains a service shortcut.
- `net_time_check.cpp`: tests the startup clock consensus rule, including stale endpoints, agreeing sources, majority vs outlier and conflicting clusters.
- `modal_bounds.cpp`: tests transformed button bounds for translation, non-uniform scaling, 90-degree rotation and reflection.
- `p2play_list_ui.cpp`: tests service-folder icon mapping, tag normalization/internal-tag filtering, All records/tag route parsing, infohash identity and the lazy browse limit.
- `p2play_activity.cpp`: stress-tests concurrent partial updates to the shared activity cache; distinct torrent hashes must not overwrite one another.
- `p2play_http_shutdown.cpp`: compiles the actual embedded HTTP implementation and tests shutdown with idle listener, incomplete headers and incomplete body; timeout bounds each potentially hanging case.
- `p2play_embedded_shutdown.cpp`: compiles the actual pPlay lifecycle wrapper and patched HTTP server, stubbing the torrent core C API. Tests shutdown with a live incomplete HTTP connection, shutdown during startup, repeated shutdown and rejection of activation after shutdown. Does not test libtorrent shutdown.
- `mpv_resync.cpp`: compiles the actual `mpv_props.cpp` against system libmpv with a minimal headless Mpv constructor/destructor. Tests load/duration, repeated paused seeks, rapid pause/resume, file replacement and stop. A linker wrapper asserts zero synchronous property reads for pause/idle/EOF/duration/time; this is not an OSD rendering or hardware-decoding test.
- `mpv_keep_open_smoke.py`: runtime EOF/replay contract test.
- `focus_navigator.cpp`: exercises shared directional focus for horizontal groups, disabled items, explicit links, grids and wrapping.
- `breadcrumb_focus.cpp`: tests the actual focus-index transitions between Filer and Details, including the optional menu button and end clamping.
- `key_activation.cpp`: tests short/long press transitions and the dispatch rule that keeps active menu-selection gestures alive through zero-button release frames.
- `subtitle_position.cpp`: tests conversion from pixel offsets to MPV subtitle position, one-pixel precision, OSD overlap and invalid dimensions.
- `scroll_state.cpp`: exercises content/viewport bounds, touch/key offset clamping and shared scrollbar thumb geometry.
- `file_picker_path.cpp`: tests normalized local, SMB and console-volume paths, parent navigation and root containment.
- `filer_pointer_activation.cpp`: tests the production Filer activation contract: mouse single/double-click, touch focus-first/open-second-tap, long-tap context menu, immediate P2Play service-row opening and right-click context behavior.

The embedded dependency patch is stored in pPlay's `ci/patches` and applied by
the prepare script; no separate push to P2Play is required. Its reverse-check
makes repeated preparation idempotent; incompatible core revisions fail explicitly.
