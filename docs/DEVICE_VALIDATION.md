# Physical-device validation — pPlay and native P2Play UI

These checks are deliberately separate from automated CI. CI verifies builds, unit/integration tests and the simulated watchdog; the checks below require the actual target device, screen, input hardware or storage counters.

## Native P2Play active-torrent indicator

- [ ] Open the P2Play Library in the native Filer and verify that an active torrent shows a small green dot in the upper-right of its folder icon.
- [ ] Verify that the dot overlaps only a small corner, does not cover the folder icon, and is readable at each target resolution/DPI and in the active row/selection state.
- [ ] Verify that inactive/closed torrents and ordinary folders have no dot.
- [ ] Start and stop torrents while the Library stays open; confirm the marker follows the refreshed activity state (background refresh interval is 30 seconds).
- [ ] Repeat the start/stop check in filtered, category-filtered and sorted library listings; confirm the dot updates there too and never appears on nested folders.
- [ ] Check the marker does not interfere with D-pad focus, remote navigation, touch selection, mouse hover or the existing watched/saved indicators.

## Physical input and screen coverage

- [ ] Test the actual remote/controller models used with PS4, PS5, Switch and Android TV/boxes.
- [ ] On Linux, repeat pointer hit-testing and dialog/menu navigation after window resize, DPI/scale changes and fullscreen transitions.
- [ ] Inspect long setting names and values across the menus at narrow and wide layouts; confirm the shared right-hand value column never clips, overlaps or hides the action indicator.
- [ ] Test touchscreen interaction on an Android phone and on an Android TV/box with touch support.
- [ ] Test mouse and D-pad navigation, including focus changes while the player is open/closed and while the library list is refreshed.
- [ ] Check text, folder icon and green-dot legibility on small screens, large TVs and high-DPI displays.

## P2Play Filer icons and saved network location

- [ ] Open P2Play virtual folders (Library, History, Add, Search, Browse tags, Lists, Find lists, Downloaded lists and a downloaded list's Browse torrents) and verify each service folder shows its dedicated glyph, not a generic network folder or a missing icon.
- [ ] Open a torrent from the native library; verify the torrent root uses the torrent glyph and folders inside it use the ordinary folder glyph.
- [ ] Navigate into the P2Play module root, Library, Lists and Browse tags; switch to another module/network and return. Verify the saved path is restored exactly, without an "Unknown P2Play virtual path" error or falling back to an invalid bare `.p2play` entry.

## P2Play Browse tags and All records

- [ ] With a non-empty catalog, open Browse tags and verify the tag list populates promptly without loading a full search-results page.
- [ ] Open All records and verify results appear; open a specific tag and verify only matching records appear.
- [ ] Repeat with `CacheListsInMemory` disabled and enabled, and against an older external P2Play server without the compact tags endpoint (fallback behavior).

## Dialog appearance and interaction

- [ ] Open Search torrents / Search lists and verify the custom text-entry dialog has a rounded surface and rounded action buttons. Exercise keyboard, mouse, touchscreen, controller and TV remote; tap OK/Cancel and confirm the visible controls are hit-testable.
- [ ] Open Choose shards and representative one-/two-button message dialogs. Verify button background shapes align exactly with their labels/buttons and stay inside the rounded dialog at different resolutions/scales.
- [ ] Trigger the installed-time warning in a controlled test environment; verify the OK background stays aligned and no single bad HTTP Date source is sufficient to raise a clock warning.

## P2Play search, list browsing and root navigation

- [ ] In Search torrents, Search lists and Search this list, enter a multiword query; verify Space inserts a space, Backspace deletes the character left of the cursor, and Enter submits. Outside text editors, verify Space and Backspace retain their normal actions.
- [ ] Open a downloaded list with more than 300 records; verify the list root opens without loading torrent records. Open its Browse torrents subfolder and verify that only the first page of up to 300 records is requested.
- [ ] Verify the breadcrumb uses the list metadata name, including when opening a list from Find lists, and shows Browse torrents as the child crumb.
- [ ] In Find lists, verify names show a `holders` count. The count includes one local copy when `subscribed=true`, in addition to remote HAVE peers.
- [ ] At a root-level Filer path, test Back using keyboard, controller and remote; each should open the main menu.
- [ ] Repeat Back with Details focused and with the mini-player selected; it must only return focus to the file list or deselect the mini-player. Verify file-picker behavior remains unchanged.

## Long-running network playback

- [ ] Run a 30–60 minute playback session over a normal connection with a full/steady buffer; verify there are no repeated retries or a final false "Stalled playback".
- [ ] Repeat with realistic jitter, temporary bandwidth reduction and a short disconnect/reconnect; record recovery time and any retry count.
- [ ] Confirm growing cache activity does not indefinitely postpone detection of a genuine stall.
- [ ] Record first-frame latency, interruptions, average/peak throughput, device temperature and memory use.

## Embedded memory and cold start

- [ ] On each low-memory target, record baseline RSS/PSS, select the embedded P2Play network, open the library and start playback; record peak RSS/PSS and check for the previously observed 1.5–2 GiB allocation spike.
- [ ] Switch away from the network and leave the library/player; verify RSS/PSS returns toward baseline and note the time to reclaim memory.
- [ ] Cold-start pPlay with an existing embedded pplay/p2play_embedded/lists directory and confirm the library loads.
- [ ] Repeat with that directory temporarily moved aside; confirm first-run/empty-library startup works and no stale temporary state is recreated unexpectedly.
- [ ] Repeat the memory/cold-start checks after a second application launch and after a long playback session.

## Device result record

| Device / model | OS / firmware | Build SHA | Test date | Inputs / scenarios | Result / measurements |
|---|---|---|---|---|---|
| Android phone |  |  |  | Touch |  |
| Android TV / box |  |  |  | Remote / D-pad / touch |  |
| PS4 |  |  |  | Controller |  |
| PS5 |  |  |  | Controller |  |
| Switch |  |  |  | Joy-Con / Pro Controller |  |
| Other embedded target |  |  |  |  |  |

Attach logs/screenshots and actual RSS/latency/temperature/storage measurements per device. Do not mark a hardware item complete from a GitHub Actions runner result.
