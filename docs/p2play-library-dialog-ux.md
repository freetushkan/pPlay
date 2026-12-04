# P2Play library root and dialog-driven Filer

Status: draft specification for the next pPlay implementation PR.

## Goal

Make the P2Play library the Filer root. Opening a P2Play network should show the authenticated user's complete torrent library, not a folder of service folders. Keep normal torrent directories and file selection below that root, but move library-level actions into modal dialogs rather than virtual navigation.

The current Search torrents dialog is the visual and interaction reference for the new dialogs.

## Root rows and navigation

- [ ] The P2Play network root displays the full torrent library listing.
- [ ] Above the torrent rows, show service rows in this order: History, Add torrent, Search torrents, Sort and filter.
- [ ] History remains a virtual directory and opens the existing continue-watching list.
- [ ] Add torrent, Search torrents, and Sort and filter invoke dialogs. They must not navigate Filer to `.p2play/action/*`, `.p2play/add`, `.p2play/search`, or any other service directory.
- [ ] Search torrents stays visible even when the server has zero subscribed lists.
- [ ] Keep existing torrent row details, active-torrent indicator, progress, poster and playback behaviour.

## Search torrents dialog

- [ ] Keep the existing Search torrents dialog as the style/interaction baseline.
- [ ] Add the text `List to search: <num>` to the left of the list-selection button.
- [ ] Add the list-selection button immediately to the left of the existing Manage lists button; preserve that order and spacing.
- [ ] List selection supports none (search all lists), one list and multiple lists. Show the selected-list count in the label.
- [ ] Search results stay within the dialog workflow; selecting a record opens its details/add confirmation without moving Filer into a catalog-results directory.
- [ ] Opening or closing Search/Manage lists must preserve the current query, selection and Filer location.

## Manage lists dialog

- [ ] Replace the current navigation/action rows for list management with a compact modal.
- [ ] Use the current Web-UI list-management information as a reference, but keep only what the native client needs: list name/public key, subscribed/discovered state, useful status, and the required subscribe/unsubscribe/refresh/retry actions.
- [ ] Preserve current policy controls that are exposed by the API (record budget and shard selection) where they are needed; avoid a full Web-UI clone.
- [ ] The dialog uses the same component/style as Search torrents and returns to Search with the selected lists/query intact.
- [ ] Lists being empty, unavailable or undiscoverable must produce an informative empty/error state, not hide Search torrents.

## Sort and filter dialog

- [ ] Replace the current nested Search / More / Category / Sort message sequence with one dialog.
- [ ] Show all controls in that one window: library text query, category (All, Uncategorized and available categories), sort field (Date, Title, Size), and order (Ascending/Descending).
- [ ] Apply, Reset and Cancel are available without navigating through additional levels.
- [ ] Keep the view state scoped to the P2Play server/account and refresh the root library in place after Apply.

## Add torrent dialog

- [ ] Replace Add torrent service-directory navigation with a modal.
- [ ] Support magnet/torrent URL input and the existing local `.torrent` file picker/upload flow.
- [ ] After a successful add, refresh the root library and select/open the new torrent without leaving a persisted service path.

## Dialog style and input

- [ ] All dialogs use the current pPlay style: rounded corners, no border, consistent spacing and the existing accent/button system.
- [ ] Every action works with controller/remote, keyboard, mouse and touch; no hover-only actions.
- [ ] Search, Manage lists, Sort and filter and Add torrent have predictable focus order, Back/Cancel handling and visible action hints.
- [ ] Use a shared dialog implementation where practical; do not create a second ad-hoc input system.

## Saved paths and History

- [ ] Never persist a service/action/dialog path as the last Filer location.
- [ ] Persist the P2Play library root (including its current query/filter view only if it can be restored deterministically).
- [ ] Keep History available as a virtual directory during the current session.
- [ ] Persist only the P2Play library root or a torrent directory. History and transient service paths restore to the library root because full History restoration is not a requirement.
- [ ] No migration logic is required for interim catalog/search/add/action paths or legacy `watch_later` state; unknown saved locations may fall back directly to the library root.
- [ ] Add restore coverage for the library root and torrent directories, plus a negative check that History/service paths are not persisted.

## Pre-release contract policy

The P2Play integration has not shipped in a pPlay release. Its native API and internal Filer paths are pre-release implementation details, not compatibility surfaces. They may be reshaped or removed when that makes the implementation simpler. We do not need migration or compatibility handling for interim/forked builds, old service paths or legacy `watch_later` state. Update in-tree callers together when a deliberate API change affects them.

## MediaProbe, library boundaries and progress

- [ ] Preserve the server-owned P2Play media-probe boundary. The client must not run local MediaProbe for P2Play files, including a stale queued job, preview path or background-duration request.
- [ ] Keep local libavformat MediaProbe and Cover behaviour unchanged for TorrServer and all other transports.
- [ ] Preserve library ownership boundaries: catalog/preview items must not receive library viewed marks, playback progress, FolderMarks or persistent library side effects until the user explicitly adds them.
- [ ] Do not loosen file-index validation or server-side poster/file metadata routing when replacing the service directories.
- [ ] Keep active-library state and row indicators scoped to the current server/account and update them without per-row network requests.

## Required regression and acceptance

- [ ] Root listing shows every library torrent across multiple API pages; no silent 1000-item truncation.
- [ ] Search with no lists, one list, multiple lists and zero search results.
- [ ] Manage lists: empty discovery, subscribed/discovered lists, subscribe, unsubscribe, status refresh and policy changes.
- [ ] Sort/filter: all fields together, every category mode and both order directions.
- [ ] Add link and add torrent file, including cancel/error/success flows.
- [ ] Last-location persistence: restore the library root or torrent directory; History and service/action paths fall back to the library root.
- [ ] Non-library catalog/preview cannot get viewed/progress marks or launch local MediaProbe.
- [ ] TorrServer local MediaProbe regression remains unchanged.
- [ ] Dialogs checked on desktop, Android/TV and console input paths; automated tests cover focus, actions, Back and pointer hit-testing.

## Implementation boundary

pPlay owns the dialog/Filer experience. P2Play remains responsible for library/catalog/list APIs and server-side media metadata. A companion P2Play PR should add or adjust API tests only where the client contract is genuinely missing; do not duplicate API features that already exist.
