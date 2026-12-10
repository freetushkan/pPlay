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
menu_button = read("src/menus/menu_button.h")
menu = read("src/menus/menu.cpp")
p2play = read("src/net/p2play.cpp")
list_ui = read("src/net/p2play_list_ui.h")
ru = read("data/common/romfs/lang/ru.lang")
en = read("data/common/romfs/lang/en.lang")

embedded_io = read("src/app/io.cpp")
assert "Io::~Io()" in embedded_io
assert "P2PlayEmbedded::shutdown();" in embedded_io
assert "P2PlayEmbedded::shutdown();" not in main
print("PASS embedded P2Play shutdown remains owned by Io lifetime, not duplicated in main")

switch_crashlog = read("src/switch/crashlog.cpp")
cmake = read("CMakeLists.txt")
workflow = read(".github/workflows/main.yml")
assert 'set(OPTION_SWITCH_EXCEPTION_HANDLER ON CACHE BOOL' in cmake
assert "if (OPTION_SWITCH_EXCEPTION_HANDLER)" in cmake
assert "#ifdef PPLAY_SWITCH_EXCEPTION_HANDLER" in switch_crashlog
assert "Exception handler: pPlay custom" in switch_crashlog
assert "Exception handler: libnx default (pPlay handler disabled)" in switch_crashlog
assert "-DOPTION_SWITCH_EXCEPTION_HANDLER=OFF" not in workflow
assert "PPLAY_SOURCE_COMMIT: ${{ github.event.pull_request.head.sha || github.sha }}" in workflow
assert "APP_SOURCE_COMMIT" in cmake and "0 12 APP_COMMIT" in cmake
print("PASS Switch build uses pPlay exception handler and exact source SHA")
platform = read("src/app/platform.cpp")
for stage in ("Main::quit: syncLastLocation", "Main::quit: keepSession",
              "Main::quit: config->save", "Platform::exit: usbExit",
              "Platform::exit: appletUnhook", "Platform::exit: appletUnlockExit",
              "Platform::exit: socketExit", "Platform::exit: csrngExit"):
    assert stage in main or stage in platform
print("PASS Switch shutdown trace marks each blocking save/teardown stage")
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
# Ordinary library refresh/startup, torrent directories and History must not
# enter the blocking overlay path. The root is fetched during Main construction,
# before the renderer's first frame.
assert "isLibraryListingPath(p)" not in get_dir
assert "isLibraryDirectoryPath(p)" not in get_dir
assert "isContinueWatchingPath(p)" not in get_dir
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

# CI entrypoints are called through bash, so Windows worktrees with core.filemode
# disabled cannot turn a shell-script mode bit into a build failure.
network_workflow = read(".github/workflows/p2play-network.yml")
prepare_script = read("ci/prepare-p2play-embedded.sh")
android_build_script = read("ci/android-build.sh")
static_deps_script = read("ci/linux-static-deps.sh")
assert "run: bash ci/prepare-p2play-embedded.sh" in workflow
assert "run: bash ci/prepare-p2play-embedded.sh" in network_workflow
assert 'bash ci/linux-static-deps.sh "$PPLAY_STATIC"' in workflow
assert 'bash ci/linux-static-deps.sh "$PPLAY_STATIC"' in network_workflow
assert "bash ci/linux-appimage.sh cmake-build" in workflow
assert "bash ci/linux-appimage.sh cmake-build" in network_workflow
assert "bash ci/android-build.sh" in workflow
assert "android-prefix-${{ env.MPV_ANDROID_REV }}-${{ env.SDL_TAG }}-${{ env.PNG_TAG }}-v4" in workflow
assert "hashFiles('ci/android-build.sh')" not in workflow
assert "uses: actions/cache/restore@v6" in workflow
assert "uses: actions/cache/save@v6" in workflow
assert "save-always: true" not in workflow
assert "cache-provider: basic" in workflow

assert 'bash "$CORE/ci/boost-headers.sh"' in prepare_script
normalized_android_build = "\n".join(line.strip() for line in android_build_script.splitlines())
assert "scripts/mbedtls.sh\nfi" in normalized_android_build
assert "bash ./include/download-sdk.sh" in android_build_script
assert "bash ./include/download-deps.sh" in android_build_script
assert "bash ./buildall.sh" in android_build_script
assert "bash ./gradlew --no-daemon assembleRelease" in android_build_script
assert "bash ./configure --prefix=" in static_deps_script
assert "chmod +x" not in android_build_script
print("PASS pPlay CI shell entrypoints do not depend on executable-bit metadata")

# The P2Play network root exposes Add first, History second and library filtering
# third. Search and category browsing belong inside the Add dialog.
catalog_root_start = p2play.find("if (parts.empty()) {", p2play.find("getDirList("))
catalog_root_end = p2play.find('if (parts.size() == 2 && parts[0] == ".p2play")', catalog_root_start)
catalog_root = p2play[catalog_root_start:catalog_root_end]
assert 'pplay::tr("Add torrent")' in catalog_root
assert 'pplay::tr("History")' in catalog_root
assert 'pplay::tr("Sort and filter")' in catalog_root
assert catalog_root.index('pplay::tr("Add torrent")') < catalog_root.index('pplay::tr("History")')
assert catalog_root.index('pplay::tr("History")') < catalog_root.index('pplay::tr("Sort and filter")')
assert 'pplay::tr("Search torrents")' not in catalog_root
assert 'pplay::tr("Browse categories")' not in catalog_root
assert 'virtualPath(context, {".p2play", "history"})' in catalog_root
assert 'virtualPath(context, {".p2play", "action", "add-torrent"})' in catalog_root
assert 'virtualPath(context, {".p2play", "action", "filter-library"})' in catalog_root
assert 'section("catalogs", "Lists");' not in catalog_root

# History mirrors GET /api/v1/history: completed and zero-position
# records are valid rows (the web UI displays them too).
history_parser_start = p2play.find("bool getHistory(")
history_parser_end = p2play.find("bool getCurrentUserRank(", history_parser_start)
history_parser = p2play[history_parser_start:history_parser_end]
assert history_parser_start >= 0 and history_parser_end > history_parser_start
assert 'entry.viewed = item.value("viewed", false);' in history_parser
assert 'entry.position' in history_parser and 'entry.duration' in history_parser
history_start = p2play.find('if (parts.size() == 2 && parts[1] == "history") {')
history_end = p2play.find('if ((parts.size() == 3 || parts.size() == 4) && parts[1] == "results")', history_start)
history_listing = p2play[history_start:history_end]
assert history_start >= 0 and history_end > history_start
assert "getHistory(context, timeout, &history, &failure)" in history_listing
assert "entry.viewed" not in history_listing
assert "entry.position <= 0" not in history_listing
assert "history->push_back" in history_parser
assert "if (parts.empty() || (parts.size() >= 2 && parts[1] == \"library\"))" in p2play
pagination_start = p2play.find("// The API caps each page at 1000 rows.")
pagination_end = p2play.find("if (!parts.empty() && pplay::P2PlayActivity::isLibraryListing(parts))", pagination_start)
pagination = p2play[pagination_start:pagination_end]
assert pagination_start >= 0 and pagination_end > pagination_start
assert "query.offset = 0;" in pagination and "query.limit = 1000;" in pagination
assert "while (library.size() < static_cast<size_t>(total))" in pagination
assert "query.offset = static_cast<int>(library.size());" in pagination
assert "page.empty()" in pagination and "pagination stopped before the reported total" in pagination
print("PASS P2Play Filer root lists the library and exposes only History as a virtual service directory")
print("PASS P2Play client reconstructs the complete library from bounded pages and fails on a truncated snapshot")

dialog_workflow = read("src/filer/p2play_dialog_workflow.cpp")
dialog_header = read("src/filer/p2play_dialog.h")
dialog_impl = read("src/filer/p2play_dialog.cpp")
shared_dialog_header = read("src/ui/dialog.h")
shared_dialog_impl = read("src/ui/dialog.cpp")
keyboard_avoidance = read("src/ui/keyboard_avoidance.h")
platform_header = read("src/app/platform.h")
platform_impl = read("src/app/platform.cpp")
android_activity = read("android/app/src/main/java/com/freetushkan/pplay/PPlayActivity.java")
text_input_header = read("src/ui/text_input.h")
text_input_impl = read("src/ui/text_input.cpp")
input_map_header = read("src/app/input_map.h")
input_map_impl = read("src/app/input_map.cpp")
cross2d_input = read("libcross2d/include/cross2d/skeleton/input.h")

# Reuse the same blocking WaitOverlay for synchronous dialog operations. This is
# deliberately distinct from a status-bar message: Main::onInput consumes all
# controller/keyboard/pointer input until the network operation has completed.
assert "class P2PlayWaitScope" in dialog_header
assert "P2PlayWaitScope::P2PlayWaitScope" in dialog_impl
assert 'main->showWaitOverlay(pplay::tr("Wait"))' in dialog_impl
assert "main->hideWaitOverlay();" in dialog_impl
assert "P2PlayWaitScope wait(main);" in dialog_workflow
assert 'getStatus()->show("Wait"' not in dialog_workflow
filer_source = read("src/filer/filer.cpp")
assert "P2PlayWaitScope wait(main);" in filer_source
assert 'getStatus()->show("Wait"' not in filer_source
for method, following in [
    ("void Filer::searchP2PlayCatalog()", "void Filer::refreshP2PlayLibrarySelect"),
    ("void Filer::addP2PlayLink(", "void Filer::addP2PlayFile"),
    ("void Filer::addP2PlayFile(", "void Filer::showP2PlayCatalogRecord"),
    ("void Filer::showP2PlayCatalogRecord(", "void Filer::handleP2PlayDialogAction"),
]:
    method_start = dialog_workflow.find(method)
    method_end = dialog_workflow.find(following, method_start + len(method))
    assert method_start >= 0 and method_end > method_start
    assert "P2PlayWaitScope wait(main);" in dialog_workflow[method_start:method_end]
search_start = dialog_workflow.find("void Filer::rebuildP2PlaySearchDialog()")
search_end = dialog_workflow.find("void Filer::openP2PlayListSelection()", search_start)
search_dialog = dialog_workflow[search_start:search_end]
assert 'p2playDialogRow("torrent-name"' in search_dialog
assert 'pplay::tr("Enter a torrent name")' in search_dialog
assert "input.textInput = true;" in search_dialog
assert "input.inputSuggestions = filteredP2PlaySearchHistory(p2playSearchQuery);" in search_dialog
assert 'p2playDialogRow("search-close"' in search_dialog
assert 'p2playDialogRow("search-choose-lists"' in search_dialog
assert 'p2playDialogRow("search-run"' in search_dialog
assert "search-manage-lists" not in search_dialog
assert 'p2playDialogRow("search-no-results", pplay::tr("No results found")' in search_dialog
assert 'p2playDialogRow("search-lists-all", pplay::tr("Search all lists")' in dialog_workflow
assert 'pplay::tr("No subscribed lists. Search all lists is still available.")' in dialog_workflow
assert "p2playSelectedLists" in dialog_workflow
assert "searchCatalogRecords(p2playDialogContext, p2playSearchQuery," in dialog_workflow
assert "p2playSelectedLists, timeout" in dialog_workflow
assert search_dialog.find('p2playDialogRow("search-close"') < search_dialog.find('p2playDialogRow("search-choose-lists"')
assert search_dialog.find('p2playDialogRow("search-choose-lists"') < search_dialog.find('p2playDialogRow("search-run"')
assert 'true, Position::Body, {}, 0, 2));' in search_dialog
assert "true, Position::Footer, {}, 0, 2));" not in search_dialog
assert "pplay::Keyboard::edit" not in search_dialog
lists_start = dialog_workflow.find("void Filer::rebuildP2PlayListSelection()")
lists_end = dialog_workflow.find("void Filer::openP2PlayManageLists", lists_start)
list_selection = dialog_workflow[lists_start:lists_end]
assert 'p2playDialogRow("search-lists-manage"' in list_selection
assert list_selection.find('p2playDialogRow("search-lists-manage"') < list_selection.find('p2playDialogRow("search-lists-done"')
assert "returnFromP2PlayManageLists();" in dialog_workflow
assert 'p2play_search_" + key + ".json"' in dialog_workflow
assert 'loginOf(contextPath, &account, &ignoredPassword)' in dialog_workflow
assert 'md5hash(historyContext + "|torrent-name")' in dialog_workflow
assert 'document["queries"] = p2playSearchHistory;' in dialog_workflow
assert "p2playSearchHistory.size() > 10" in dialog_workflow
assert "candidate.find(needle) != std::string::npos" in dialog_workflow
assert "filteredP2PlaySearchHistory(p2playSearchQuery)" in dialog_workflow
assert "class TextInput : public c2d::RectangleShape" in text_input_header
assert "TextInput::handleInput" in text_input_impl
assert "TextEditing::previousCharacter" in text_input_impl
assert "TextEditing::nextCharacter" in text_input_impl
assert "suggestionHeight = std::max(18.0f * scale.y, fieldHeight * (2.0f / 3.0f));" in text_input_impl
assert "historyActive = true;" in text_input_impl and "keys & Input::Down" in text_input_impl
assert "MoveNext" in text_input_header
assert "return Action::MoveNext;" in text_input_impl
assert "keys & Input::Right" in text_input_impl and "keys & Input::Left" in text_input_impl
assert "historyActive = false;" in text_input_impl[text_input_impl.find("bool TextInput::updateTextEvents()"):text_input_impl.find("TextInput::Action TextInput::handleInput")]
assert "historyActive = false;" in text_input_impl[text_input_impl.find("void TextInput::setCursorAt"):text_input_impl.find("bool TextInput::chooseSuggestion")]
assert "TextInputEvents takeTextInputEvents();" in input_map_header
assert "void setInlineTextInput(bool active);" in input_map_header
assert "event->type == SDL_TEXTINPUT" in input_map_impl
assert "g_textBackspaces" in input_map_impl
assert "!(g_inlineTextInput && sym == SDLK_SPACE)" in input_map_impl
assert "const Vector2f dialogPoint =" in shared_dialog_impl
assert "fromParent(pointerStart).child(*this).localPosition()" in shared_dialog_impl
assert "for (size_t inputIndex = 0; inputIndex < rows.size(); ++inputIndex)" in shared_dialog_impl
assert "index = static_cast<int>(inputIndex);" in shared_dialog_impl
assert "input->containsField(dialogPoint)" in shared_dialog_impl
assert "fromParent(point).child(*this).localPosition()" in shared_dialog_impl
assert "if (action == TextInput::Action::MoveNext)" in shared_dialog_impl
assert "keys & Input::Y" in text_input_impl
assert "row.input = new TextInput" in shared_dialog_impl
assert "onTextInputChange(item, rows[index].input->text())" in shared_dialog_impl
assert "for (Dialog *other : dialogs)" in shared_dialog_impl
assert "other->onTextInputChange(&row.item, row.input->text())" in shared_dialog_impl
assert "dialog->updateSelectionState();" in shared_dialog_impl
assert 'p2playDialog->hasPointerCapture()) return;' in dialog_workflow
assert "class Dialog : public c2d::RectangleShape" in shared_dialog_header
assert "static bool routeInput(c2d::Input::Player *players);" in shared_dialog_header
assert "static bool anyVisible();" in shared_dialog_header
assert "Dialog::routeInput" in shared_dialog_impl
assert "Dialog::anyVisible" in shared_dialog_impl
assert "[](Dialog *dialog) { return dialog != nullptr && dialog->isVisible(); }" in shared_dialog_impl
assert "Dialog::routeInput(players)" in main
assert "Dialog::anyVisible()" in main
assert "onP2PlayDialogInput" not in read("src/filer/filer.h")
assert "isP2PlayDialogVisible" not in read("src/filer/filer.h")
assert "class P2PlayDialog : public Dialog" in dialog_header
assert "P2PlayDialogItem" not in dialog_header and "MenuItem" not in dialog_header
assert "P2PlayDialogMenu" not in dialog_header and "class Menu" not in dialog_header
assert "struct DialogItem" in shared_dialog_header
assert "std::string payload;" in shared_dialog_header
assert "data_str" not in shared_dialog_header
assert "enum class Position" in shared_dialog_header
assert "new Button(" in shared_dialog_impl and "new RoundRect(" in shared_dialog_impl
assert "footerSeparator" in shared_dialog_header
assert "frame->setFillColor(COLOR_ACCENT)" not in shared_dialog_impl
assert "Main::FontSize::Medium" in shared_dialog_impl
assert "46.0f * scale.y" in shared_dialog_impl
assert "tallestButtonText + buttonPaddingY * 2.0f" in shared_dialog_impl
assert "setOverflow(Text::NewLine)" in shared_dialog_impl
assert "maximumWidth" in shared_dialog_header and "maximumHeight" in shared_dialog_header
assert "const FloatRect bounds = measure->getLocalBounds();" in shared_dialog_impl
assert "bounds.top + bounds.height" in shared_dialog_impl
assert 'label += ": " + item.value;' in shared_dialog_impl
assert "row.trailingValue" not in shared_dialog_impl
assert "row.item.trailingValue" in shared_dialog_impl
assert "row.item.valueAccent" in shared_dialog_impl
assert "row.valueText->setFillColor(selected ? COLOR_FONT" in shared_dialog_impl
assert "const bool returnToSearch = p2playDialogMode == P2PlayDialogMode::Search;" in dialog_workflow
assert 'p2playSearchFocusName = "catalog-result";' in dialog_workflow
assert "case P2PlayDialogMode::TorrentDetails:" in dialog_workflow
assert "openP2PlaySearchDialog(p2playDialogContext, true);" in dialog_workflow
assert "p2playDetailsReturnToSearch = false;" in dialog_workflow
assert "pplay::TextWrap::ellipsize" in shared_dialog_impl
assert "text->setOrigin(Origin::Center);" in shared_dialog_impl
assert "available * row.contentWidth / std::max(1.0f, baseWidth)" in shared_dialog_impl
assert "struct DialogContentBlock" in shared_dialog_header
assert "pplay::ClipRect *contentClip" in shared_dialog_header
assert "Dialog::layoutContent" in shared_dialog_impl
assert "void Dialog::updateContentScroll()" in shared_dialog_impl
assert "void Dialog::updateKeyboardAvoidance()" in shared_dialog_impl
assert "KeyboardAvoidance::offset(" in shared_dialog_impl
assert "Platform::softwareKeyboardTop(" in shared_dialog_impl
assert "Prepare the fallback before SDL starts a platform keyboard" in shared_dialog_impl
assert "backdrop->setPosition(0.0f, -keyboardOffsetY)" in shared_dialog_impl
assert "backdrop->setVisibility(Visibility::Hidden, false)" in shared_dialog_impl
assert "backdrop->setVisibility(Visibility::Visible, false)" in shared_dialog_impl
assert "void Dialog::clearSpotlightRect()" in shared_dialog_impl
assert "resetKeyboardAvoidance();" in shared_dialog_impl
assert "float softwareKeyboardTop(float uiWidth, float uiHeight);" in platform_header
assert "return -2.0f;" in platform_impl[platform_impl.find("float softwareKeyboardTop"):platform_impl.find("c2d::Vector2f safeSideInsets")]
assert "UnknownKeyboardTop" in keyboard_avoidance and "HiddenKeyboardTop" in keyboard_avoidance
assert "WindowInsets.Type.ime()" in android_activity
assert "getWindowVisibleDisplayFrame(visible)" in android_activity
assert "getSoftwareKeyboardTop" in android_activity
assert "void Dialog::jumpToEnd()" in shared_dialog_impl
assert "contentCanScroll" in shared_dialog_impl
assert "pointerDown = pointerDragging = pointerContent = false;" in shared_dialog_impl
assert "const float maxHeight = std::max(1.0f, std::min(maximumHeight, main->getSize().y * 0.84f));" in shared_dialog_impl
assert "maximumHeight = std::max" not in shared_dialog_impl
search_lists_start = dialog_workflow.find("void Filer::rebuildP2PlaySearchDialog()")
search_lists_end = dialog_workflow.find("void Filer::openP2PlayListSelection()", search_lists_start)
search_dialog = dialog_workflow[search_lists_start:search_lists_end]
assert 'pplay::tr("Lists")' in search_dialog
assert "p2playSelectedLists.empty()" in search_dialog
assert "p2playSubscribedListCount" in search_dialog
assert "pplay::tr(\"All\")" in search_dialog
assert "p2playDialog->openContent" not in search_dialog
assert 'true, Position::Body, {}, 0, 2));' in search_dialog
assert "input.inputHistory = true;" in search_dialog
assert "input.nextFocused = TextInputNextFocused::Right;" in search_dialog
assert "bool historyEnabled = false;" in text_input_header
assert "bool suggestionsVisible = false;" in text_input_header
assert "if (suggestionsVisible)" in text_input_impl
assert "moveSelection(1, nextFocused);" in shared_dialog_impl
assert 'row.trailingValue = !size.empty();' in search_dialog
assert 'row.id = static_cast<int>(i) + 1;' in search_dialog
assert 'row.valueAccent = true;' in search_dialog
assert 'row.valueLarge = true;' in search_dialog
assert 'searchResultId = static_cast<int>(result - p2playDialogResults.begin()) + 1;' in dialog_workflow
assert 'heading.showBackground = false;' in search_dialog
assert 'heading.heading = true;' in search_dialog
assert 'pplay::P2Play::getCatalogLists' in dialog_workflow
assert 'p2playSubscribedListCount = static_cast<int>(std::count_if' in dialog_workflow

details_start = dialog_workflow.find("void Filer::showP2PlayCatalogRecord(")
details_end = dialog_workflow.find("void Filer::handleP2PlayDialogAction(", details_start)
details_dialog = dialog_workflow[details_start:details_end]
assert "DialogContentBlock::Style::Heading" in details_dialog
assert "DialogContentBlock::Style::Metadata" in details_dialog
assert "DialogContentBlock::Style::Paragraph" in details_dialog
assert "DialogContentBlock::Style::Section" in details_dialog
assert "DialogContentBlock::Style::ListItem" in details_dialog
assert "torrent.files" in details_dialog
assert "p2playDialog->openContent" in details_dialog
assert "main->showMessage(pplay::tr(\"Torrent details\")" not in details_dialog
assert "P2PlayDialogMode::TorrentDetails" in details_dialog
details_actions = dialog_workflow[dialog_workflow.find("if (p2playDialogMode == P2PlayDialogMode::TorrentDetails)"):
    dialog_workflow.find("if (p2playDialogMode == P2PlayDialogMode::Search)")]
assert 'action == "torrent-add"' in details_actions
assert 'action == "torrent-cancel"' in details_actions
assert 'if (returnToSearch) openP2PlaySearchDialog(p2playDialogContext, true);' in details_actions
assert "pplay::P2Play::addCatalogRecord" in details_actions
assert "std::string paragraph;" in details_dialog
assert "flushParagraph();" in details_dialog
print("PASS Search list counts, split result values, Search/Close footer and rich scrollable torrent details are covered")
assert "manage-list-description" in dialog_workflow
assert "descriptionCell.maxLines = 2;" in dialog_workflow
assert "descriptionCell.maxWidth = 220.0f;" in dialog_workflow
assert "getLibraryMarks(" in p2play
assert '/api/v1/library/marks' in p2play
assert 'route += "&mark="' in p2play
assert 't.marks = item.value("marks", item.value("category", std::string()));' in p2play
assert "openP2PlayMarkDialog" in dialog_workflow
assert "P2PlayDialogMode::SetMark" in dialog_workflow
assert "p2playFilterMark" in dialog_workflow

sort_start = dialog_workflow.find("void Filer::rebuildP2PlaySortFilterDialog()")
sort_end = dialog_workflow.find("void Filer::openP2PlayAddDialog(", sort_start)
sort_dialog = dialog_workflow[sort_start:sort_end]
assert sort_dialog.count("Position::Footer, {}, 0, 2") == 3
assert 'p2playDialogRow("filter-query"' in sort_dialog
assert 'p2playDialogRow("filter-mark"' in sort_dialog
assert 'p2playDialogRow("filter-sort"' in sort_dialog
assert 'p2playDialogRow("filter-order"' in sort_dialog
filter_actions_start = dialog_workflow.find("if (p2playDialogMode == P2PlayDialogMode::SortFilter)")
filter_actions_end = dialog_workflow.find("if (p2playDialogMode == P2PlayDialogMode::Add)", filter_actions_start)
filter_actions = dialog_workflow[filter_actions_start:filter_actions_end]
assert 'values = {"", "none"}' in filter_actions
assert 'values = {"date", "title", "size"}' in filter_actions
assert 'p2playFilterOrder == "asc" ? "desc" : "asc"' in filter_actions
assert 'query.marks = p2playFilterMark;' in filter_actions
assert 'query.sort = p2playFilterSort;' in filter_actions
assert 'query.order = p2playFilterOrder;' in filter_actions
assert 'setLibraryQuery(p2playDialogContext, query)' in filter_actions
assert 'action == "filter-cancel"' in filter_actions
assert "COLOR_ACCENT : Color(48, 52, 58)" in shared_dialog_impl
assert "Main::FontSize::Large" in shared_dialog_impl
assert "setVisibility(Visibility::Visible, false)" in shared_dialog_impl
assert "TweenPosition" not in shared_dialog_impl
assert "bool Dialog::onInput" in shared_dialog_impl
assert "void Dialog::onUpdate" in shared_dialog_impl
assert "keys & (Input::B | Input::X | Input::Quit)" in shared_dialog_impl
assert "Dialog::onOptionSelection(DialogItem *)" in shared_dialog_impl
assert "Dialog::onOptionChange(DialogItem *, int)" in shared_dialog_impl
assert "P2PlayDialog::onOptionSelection" in dialog_impl
assert "P2PlayDialog::onOptionChange" in dialog_impl
assert "P2PlayDialog::onUpdate" in dialog_impl
assert "class P2PlayDialog : public Dialog" in dialog_header
assert "Dialog::open(title, items, selection, preserveSelection)" in dialog_impl
assert "class Dialog" in shared_dialog_header and "P2Play" not in shared_dialog_header
assert "p2playDialogShade" not in dialog_workflow
assert "p2playDialogShade" not in read("src/filer/filer.h")
assert "p2playDialogShade" not in read("src/filer/filer.cpp")
print("PASS Search uses the shared inline TextInput, network-scoped query history and the Close / Lists / Search footer")

assert "std::chrono::seconds(15)" in dialog_impl
assert 'handler("manage-auto-refresh"' in dialog_impl
assert "startP2PlayManageListsRefresh();" in dialog_workflow
assert "getDiscoveredCatalogLists(context, timeout" in dialog_workflow
assert "p2playStableDialogId" in dialog_workflow
manage_start = dialog_workflow.find("void Filer::rebuildP2PlayManageListsDialog")
manage_end = dialog_workflow.find("void Filer::startP2PlayManageListsRefresh", manage_start)
manage_dialog = dialog_workflow[manage_start:manage_end]
assert 'name.column = 0;' in manage_dialog and 'descriptionCell.column = 1;' in manage_dialog
assert 'statusCell' not in manage_dialog
assert 'subscription.column = 2;' in manage_dialog and 'configure.column = 3;' in manage_dialog
assert 'pplay::tr(list.subscribed ? "Unsubscribe" : "Subscribe")' in manage_dialog
assert 'list.subscribed, Position::Body' in manage_dialog
assert 'manage-config-refresh' in manage_dialog and 'manage-config-policy' in manage_dialog
assert 'Position::Footer, {}, 0, 2));' in manage_dialog
assert 'std::map<int, float> columnWidths;' in read("src/ui/dialog.cpp")
assert 'row.item.column >= 0' in shared_dialog_impl
assert 'pplay::TextWrap::ellipsize(main->getFont(), fontSize, label, textWidth)' in shared_dialog_impl
assert "rebuildP2PlayManageListsDialog(true)" in dialog_workflow
assert "openP2PlayManageLists(true);" in dialog_workflow
assert "generation == p2playManageListsRefreshGeneration.load()" in dialog_workflow
assert "std::lock_guard<std::mutex> lock(p2playManageListsRefreshMutex);" in dialog_workflow
assert "preserveSelection" in dialog_header
assert "preserveVisibleSelection" in shared_dialog_impl
assert "dialogLimitedText" in shared_dialog_impl
assert "descriptionCell.maxLines = 2;" in dialog_workflow
assert "descriptionCell.maxWidth = 220.0f;" in dialog_workflow
print("PASS Manage lists refreshes in the background and rebuilds rows with stable focus identity")

modules = read("src/main_modules.cpp")
p2play = read("src/net/p2play.cpp")
assert "P2Play::isLibraryListingPath(path)" in modules
assert "P2Play::isLibraryDirectoryPath(path)" in modules
assert "P2Play::isLibraryListingPath(currentPath)" in modules
assert "P2Play::isLibraryDirectoryPath(currentPath)" in modules
assert 'config->getOption(lastOption)->setString(path);' in modules
print("PASS P2Play startup restoration and saved location are restricted to the library")

p2play_list_ui = read("src/net/p2play_list_ui.h")
assert 'parts[1] == "tags"' in p2play
assert '"/api/v1/catalog/tags"' in p2play
assert 'catalogTagTranslationKey(tag)' in p2play
assert 'virtualPath(root, {".p2play", "tags"})' in p2play
assert "visibleCatalogTags(rawTags)" in p2play
assert 'inline bool isP2PlayVirtualDirectory' in p2play_list_ui
assert 'parts[1] != "action" && parts[1] != "file"' in p2play_list_ui
restore_directory = p2play[p2play.find("std::string directoryForRestore("):
                                p2play.find("std::string directoryIcon(")]
assert 'return pplay::P2PlayListUi::isP2PlayVirtualDirectory(parts) ? path : root;' in restore_directory

restore_helper = modules[modules.find("static std::string p2playRestoreLocation("):
                         modules.find("void Main::showLast()")]
assert "pplay::P2Play::directoryForRestore(sourcePath)" in restore_helper
assert "P2Play::isLibraryListingPath(path)" in restore_helper
assert "P2Play::isLibraryDirectoryPath(path)" in restore_helper

restore_directory = p2play[p2play.find("std::string directoryForRestore("):
                                p2play.find("std::string directoryIcon(")]
assert 'if (parts[1] == "file")' in restore_directory
assert "libraryDirectoryForFile(path)" in restore_directory
assert 'if (parts[1] == "action")' in restore_directory
assert "isP2PlayVirtualDirectory(parts) ? path : root" in restore_directory

sync_location = modules[modules.find("void Main::syncLastLocation()"):]
assert "const bool keepLibraryLocation = p2playNetwork &&" in sync_location
assert "P2Play::isLibraryListingPath(currentPath)" in sync_location
assert "P2Play::isLibraryDirectoryPath(currentPath)" in sync_location
assert "p2playNetwork ? (keepLibraryLocation ? currentPath : p2playRoot)" in sync_location
keep_session = modules[modules.find("void Main::keepSession()"):
                       modules.find("void Main::restoreSession()")]
assert "p2playRestoreLocation(networkRoot, path)" in keep_session
assert "setString(lastLocation)" in keep_session
show_start = modules.find("void Main::show(MenuType type, bool showWaitOverlay)")
show_end = modules.find("void Main::openLink(", show_start)
assert show_start >= 0 and show_end > show_start
show_module = modules[show_start:show_end]
assert "path = p2playRestoreLocation(root, path);" in show_module
print("PASS P2Play restore maps library files to torrent folders and rejects History/service paths")

filer_h = read("src/filer/filer.h")
filer = read("src/filer/filer.cpp")
filer_dir = read("src/filer/filer_dir.cpp")
tracks = read("src/player/player_tracks.cpp")
open_file_h = read("src/ui/open_file_dialog.h")
open_file = read("src/ui/open_file_dialog.cpp")
main_h = read("src/main.h")
main = read("src/main.cpp")
assert "class OpenFileDialog : public Dialog" in open_file_h
assert "io->getDirList" in open_file
assert "io->getLastError()" in open_file
assert 'normalized.find(":/")' in open_file
assert "const auto pickerLess = [](const auto &left, const auto &right)" in open_file
assert "Dialog::open" in open_file and "setDismissible(true)" in open_file
assert "void openFile(" in main_h and "openFileDialog->open" in main
workflow_add_file = read("src/filer/p2play_dialog_workflow.cpp")
assert 'main->openFile({".torrent"}, home' in workflow_add_file
assert "startPick(" not in workflow_add_file
assert "closeP2PlayDialog();" not in workflow_add_file[workflow_add_file.find("void Filer::addP2PlayFile"):workflow_add_file.find("void Filer::showP2PlayCatalogRecord")]
assert "main->openFile(" in tracks
assert "pplay::ExternalTracks::fromPath(audio, pickedPath, file.path)" in tracks

add_dialog_start = dialog_workflow.find("void Filer::openP2PlayAddDialog(")
add_dialog_end = dialog_workflow.find("void Filer::searchP2PlayCatalog()", add_dialog_start)
add_dialog = dialog_workflow[add_dialog_start:add_dialog_end]
assert 'p2playDialogRow("add-link", pplay::tr("Magnet or torrent URL"))' in add_dialog
assert 'p2playDialogRow("add-file", pplay::tr("Local .torrent file"))' in add_dialog
assert 'p2playDialogRow("add-cancel", pplay::tr("Cancel")' in add_dialog

add_link_start = dialog_workflow.find("void Filer::addP2PlayLink(")
add_link_end = dialog_workflow.find("void Filer::addP2PlayFile(", add_link_start)
add_link = dialog_workflow[add_link_start:add_link_end]
assert 'main->editText(pplay::tr("Magnet or torrent URL"), link' in add_link
assert "Keyboard::edit(" not in add_link
assert "if (link.empty()) return;" in add_link
assert "addTorrentLink(contextPath, link" in add_link
assert 'main->showMessage("P2Play", error' in add_link
assert "refreshP2PlayLibrarySelect(contextPath, torrent.hash)" in add_link

add_file_start = dialog_workflow.find("void Filer::addP2PlayFile(")
add_file_end = dialog_workflow.find("void Filer::showP2PlayCatalogRecord(", add_file_start)
add_file = dialog_workflow[add_file_start:add_file_end]
assert 'main->openFile({".torrent"}, home' in add_file
assert "addTorrentFile(contextPath, selectedPath" in add_file
assert 'main->showMessage("P2Play", error' in add_file
assert "refreshP2PlayLibrarySelect(contextPath, torrent.hash)" in add_file
assert "startPick(" not in add_file
assert "startPick(" not in filer_h + filer + filer_dir + tracks
assert "bool picking" not in filer_h and "pickExtensions" not in filer_h
assert "details->setPicking(picking)" not in filer
track_picker = tracks[tracks.find("void Player::pickExternalTrack"):]
track_picker = track_picker[:track_picker.find("\nvoid Player::", 5)]
assert "setFullscreen(false)" not in track_picker and "setFullscreen(true)" not in track_picker
assert "setDismissible(bool value)" in read("src/ui/dialog.h")
assert "raiseDialogStack()" in read("src/ui/dialog.cpp")
assert "if (dismissible) onPointerBack();" in read("src/ui/dialog.cpp")
assert "if (!inside && dismissible)" in read("src/ui/dialog.cpp")
message_dialog_header = read("src/ui/message_dialog.h")
message_dialog_impl = read("src/ui/message_dialog.cpp")
assert "class MessageDialog : public Dialog" in message_dialog_header
assert "messageDialog->openMessage(title, message, buttonLeft, buttonRight, dismissible);" in main
assert "textEntryDialog->openText(title, text);" in main
assert "textEntryDialog->accepted()" in main
assert "bool Main::editText(const std::string &title, std::string &text)" in main
assert "void Main::pumpModal(Dialog *dialog" in main
assert "class TextEntryDialog : public Dialog" in read("src/ui/message_dialog.h")
assert 'input.name = "text-entry";' in read("src/ui/message_dialog.cpp")
assert "input.maxLength = pplay::Keyboard::maxLength(false);" in read("src/ui/message_dialog.cpp")
assert "new TextInput(main, item.label, item.value, item.maxLength" in read("src/ui/dialog.cpp")
assert "messageDialog->close();" in main
assert "Keyboard::edit(" not in read("src/filer/filer.cpp")
assert "Keyboard::edit(" not in read("src/filer/p2play_dialog_workflow.cpp")
assert "Keyboard::edit(" not in read("src/menus/menu_file_editor.cpp")
assert "Keyboard::edit(" not in read("src/menus/menu_main_options_submenu.cpp")
assert "Dialog::routeInput(players)" in main
assert "MessageBox::LEFT" in main and "MessageBox::CANCEL" in message_dialog_impl
assert "messageBox" not in main and "messageBackdrop" not in main and "messageFrame" not in main
assert "bool dismissible" in main_h
assert "setLayer(12000)" in read("src/ui/wait_overlay.cpp")

# A single slider visual / hit geometry is reused by both non-modal Menu and modal Dialog.
slider_header = read("src/ui/slider_control.h")
slider_impl = read("src/ui/slider_control.cpp")
menu_button_impl = read("src/menus/menu_button.cpp")
assert "class SliderControl : public c2d::RectangleShape" in slider_header
assert "SliderControl::valueAt" in slider_impl
assert "sliderControl = new pplay::SliderControl" in menu_button_impl
assert "row.slider = new pplay::SliderControl" in shared_dialog_impl
assert "applySliderValue" in shared_dialog_impl
assert 'action == "policy-budget-slider"' in dialog_workflow
assert 'if (direction == 1)' in dialog_workflow
print("PASS Open file picker, dialog stack and dismissal policy")

workflow_add_file = read("src/filer/p2play_dialog_workflow.cpp")
assert 'main->openFile({".torrent"}, home' in workflow_add_file
torrent_add = workflow_add_file[workflow_add_file.find("void Filer::addP2PlayFile"):workflow_add_file.find("void Filer::showP2PlayCatalogRecord")]
assert "startPick(" not in torrent_add and "closeP2PlayDialog();" not in torrent_add
external_tracks = read("src/media/external_tracks.cpp")
assert "audioTrackExtensions()" in tracks and "subtitleExtensions()" in tracks
assert "audioExtensions()" in external_tracks and "subtitleExtensions()" in external_tracks
print("PASS P2Play .torrent and external-track picking use extension-filtered Open file")

context_header = read("src/filer/context_menu_dialog.h")
context_impl = read("src/filer/context_menu_dialog.cpp")
filer_header = read("src/filer/filer.h")
filer_source = read("src/filer/filer.cpp")
details_header = read("src/filer/details_view.h")
details_source = read("src/filer/details_view.cpp")
key_hints = read("src/filer/key_hints.h")
assert "class FilerContextDialog : public Dialog" in context_header
assert 'Dialog::open("", items)' in context_impl
assert "setTitleVisible(false)" in context_impl
assert "setRightAligned(true)" in context_impl
assert "setSpotlightRect(spotlight)" in context_impl
assert "const c2d::FloatRect &anchor, const c2d::FloatRect &spotlight" in context_header
assert "const c2d::FloatRect rowBounds = selectedRowBounds();" in filer_source
assert "contextMenu->open(rows, menuAnchor, rowBounds," in filer_source
assert "void Filer::openContextMenu()" in filer_source
assert "delete contextMenu;" in filer_source
assert "contextMenu->close();" in filer_source
assert "selectedRowBounds()" in filer_source
pointer_release = filer_source[filer_source.find("if (keys & pplay::InputMap::PointerUp)"):
                               filer_source.find("if (player->isMiniatureSelected())")]
assert "const bool longPressTriggered = pointerLongPressTriggered;" in pointer_release
assert "Long presses are dispatched from onUpdate at the threshold" in pointer_release
assert "if (longPressTriggered) return true;" in pointer_release
assert "const bool longPress = touchGesture &&" not in pointer_release
assert "pointerClock.getElapsedTime().asMilliseconds() >= CONTEXT_MENU_HOLD_MS" not in pointer_release
assert "const bool doubleClick = !touchGesture && pointerClickActive &&" in pointer_release
assert "pointerClickIndex == fileIndex" in pointer_release
assert "FilerPointerActivation::resolve(" in pointer_release
assert "rowWasFocused = fileIndex == selectionAtDown && !detailsFocusedAtDown" in pointer_release
assert "opensImmediately(row)" in pointer_release
assert "FilerPointerActivation::Action::Open" in pointer_release
assert "pointerClickActive = true;" in pointer_release
pointer_update = filer_source[filer_source.find("void Filer::onUpdate()"):]
assert "pointerClock.getElapsedTime().asMilliseconds() >= CONTEXT_MENU_HOLD_MS" in pointer_update
assert "pointerLongPressTriggered = true;" in pointer_update
assert "pplay::InputMap::consumePointerUntilRelease();" in pointer_update
assert "FilerPointerActivation::contextMenu(" in pointer_update
assert "opensImmediately(getSelection())" in pointer_update
assert "DetailsView::Action::ContextMenu" in pointer_update
activation = read("src/filer/pointer_activation.h")
assert "if (serviceEntry) return Action::Open;" in activation
assert "if (source == Source::Touch)" in activation
assert "return rowFocused && !detailsFocused ? Action::Open : Action::Focus;" in activation
assert "return doubleClick ? Action::Open : Action::Focus;" in activation
assert "if (longPress) return Action::ContextMenu;" in activation
service_helper = filer_source[filer_source.find("bool opensImmediately"):filer_source.find("Filer::Filer")]
for helper in ("isServiceEntry", "isSearchPromptPath", "isSearchResultsPath",
               "isTagBrowsePath", "isTorrentBrowsePath",
               "isSearchResultPath", "libraryAction"):
    assert helper in service_helper
assert "isContinueWatchingPath" not in service_helper
assert "opensImmediately(selected)" in filer_source
assert "opensImmediately(selection)" in filer_source

input_map_header = read("src/app/input_map.h")
input_map_impl = read("src/app/input_map.cpp")
mouse_events = input_map_impl[input_map_impl.find("int onEvent"):
                              input_map_impl.find("SDL_MOUSEMOTION && g_pointerDown")]
assert "PointerContext = BIT(0)" in input_map_header
assert "Quit = BIT(21)" in cross2d_input
assert "PointerContext = BIT(21)" not in input_map_header
context_branch_start = filer_source.find("if (keys & pplay::InputMap::PointerContext)")
context_branch_end = filer_source.find("if (keys & Input::Touch)", context_branch_start)
context_branch = filer_source[context_branch_start:context_branch_end]
assert context_branch_start >= 0 and context_branch_end > context_branch_start
assert "fileIndex < 0 || fileIndex >= static_cast<int>(filesSize)) return false;" in context_branch
assert context_branch.rstrip().endswith("return false;\n    }")
assert "SDL_BUTTON_RIGHT" in mouse_events
assert "addPending(pplay::InputMap::PointerContext)" in mouse_events
right_click_start = mouse_events.find("event->type == SDL_MOUSEBUTTONUP && event->button.button == SDL_BUTTON_RIGHT")
assert right_click_start >= 0
right_click = mouse_events[right_click_start:]
assert "#ifdef __LINUX__" in right_click
assert "if (g_linuxMouseTouchEmulation)" in right_click
assert "addPending(Input::Button::B)" in right_click
assert "} else\n#endif\n            if (!g_textInput || g_inlineTextInput) {" in right_click
assert "addPending(pplay::InputMap::PointerContext)" in right_click
assert "bool isPointerTouch()" in input_map_impl
assert "bool takePointerContext(" in input_map_impl
main_source = read("src/main.cpp")
assert "pplay::InputMap::takePointerContext(&players[0].touch)" in main_source
assert "pplay::InputMap::PointerContext" in main_source
assert "Action::ContextMenu" in details_header
assert "getContextActions()" in details_header and "DetailsView::getContextActions()" in details_source
assert "glyphsAreVisible()" in details_header and "glyphsAreVisible()" in details_source
assert "getHints() const" in key_hints
assert "shortcutKeys" in read("src/ui/dialog.h")
dialog_impl = read("src/ui/dialog.cpp")
assert "shortcutIcon" in dialog_impl
assert "row.shortcutIcon->setPosition(x + width - paddingX - shortcutWidth" in dialog_impl
assert "textWidth = halfWidth * 2.0f" in dialog_impl
assert "anchorRect.top + anchorRect.height * 0.5f - dialogHeight * 0.5f" in dialog_impl
assert "std::min(maximumTop, std::round(targetTop))" in dialog_impl
assert "#define CONTEXT_MENU_HOLD_MS 650" in filer_source
assert "#define POINTER_DOUBLE_CLICK_MS 450" in filer_source
assert "pointerClickClock.getElapsedTime().asMilliseconds() <= POINTER_DOUBLE_CLICK_MS" in filer_source
assert "FilerKeyActivation::begin(selectPress)" in filer_source
assert "FilerKeyActivation::update(" in filer_source
assert "InputMap::isButtonDown(Input::A)" in filer_source
assert "InputMap::isButtonHeld(Input::A)" not in filer_source
assert "FilerKeyActivation::cancel(selectPress);" in filer_source
visibility_impl = filer_source[filer_source.find("void Filer::setVisibility"):filer_source.find("void Filer::copyStateFrom")]
assert "FilerKeyActivation::cancel(selectPress);" in visibility_impl
input_map_impl = read("src/app/input_map.cpp")
assert "#define LONG_PRESS_DEBOUNCE_MS 450" in input_map_impl
assert "updateLongPressHeld(currentHeld)" in input_map_impl
assert "bool isButtonHeld(unsigned int buttons)" in input_map_impl
assert "bool isButtonDown(unsigned int buttons)" in input_map_impl
assert "const unsigned int currentHeld = held | mainHeld | keyboardHeld;" in input_map_impl
assert "mainHeld = mapped(mainPad);" in input_map_impl
assert "SDL_GetKeyboardState(nullptr)" in input_map_impl
assert "keyboardHeld |= map.button;" in input_map_impl
assert "row.shortcutIcon->setVisibility(visible ? Visibility::Visible : Visibility::Hidden, false);" in read("src/ui/dialog.cpp")
assert "const unsigned int shortcut = rows[i].item.shortcutKeys;" in read("src/ui/dialog.cpp")
assert "onOptionSelection(&rows[i].item);" in read("src/ui/dialog.cpp")
assert "setSpotlightRect" in read("src/ui/dialog.cpp")
assert "updateBackdrop()" in read("src/ui/dialog.cpp")
assert "hints->setButtons(false)" in details_source
assert "hints->setVisibility(Visibility::Hidden" in details_source
print("PASS Filer context menu uses titleless anchored Dialog, right-side shortcut glyphs and selected-row spotlight")

# Keep the long-filename gradient opaque through the final pixel of the clip.
filer_item_impl = read("src/filer/filer_item.cpp")
assert "const float fadeBleed = 1.0f;" in filer_item_impl
assert "fadeWidth + fadeBleed" in filer_item_impl
assert "textX + width - fade->getSize().x + fadeBleed" in filer_item_impl

# Search history suggestions form one darker popup, with flush rows and subtle dividers.
text_input_impl = read("src/ui/text_input.cpp")
text_input_header = read("src/ui/text_input.h")
assert "suggestionGap" not in text_input_impl + text_input_header
assert "Color(32, 38, 46)" in text_input_impl
assert "Color(255, 255, 255, 42)" in text_input_impl
assert "view.separator" in text_input_impl
assert "const float y = fieldHeight + static_cast<float>(row) * suggestionHeight;" in text_input_impl
assert "const size_t index = suggestionOffset + row;" in text_input_impl
assert "std::floor((local.y - fieldHeight) / suggestionHeight)" in text_input_impl
assert "c2d::RectangleShape *separator" in text_input_header
print("PASS Search suggestions use a distinct flush popup with translucent separators and matching pointer hit-testing")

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
assert "catalogRatingsText" in details_h + details
assert 'pplay::tr("No poster")' in details
assert "posterPlaceholder->setVisibility(Visibility::Visible)" in details
assert 'ratings << "IMDb: "' in details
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


android_ui = read("src/app/safe_area.h")
android_platform = read("src/app/platform.cpp")
android_main = main
android_activity = read("android/app/src/main/java/com/freetushkan/pplay/PPlayActivity.java")
config_header = read("src/app/pplay_config.h")
assert "OPT_ANDROID_SAFE_AREA" not in config_header
assert "OPT_ANDROID_SAFE_MARGIN_LEFT" not in config_header
assert "OPT_ANDROID_SAFE_MARGIN_RIGHT" not in config_header
menu_main = read("src/menus/menu_main.cpp")
assert 'addSubmenu("Safe display area"' not in menu_main
assert 'MenuItem("Safe display area"' not in menu_main
assert 'MenuItem("Touch mode"' in menu_main
assert 'MenuItem("Left screen edge margin"' not in menu_main
assert 'MenuItem("Right screen edge margin"' not in menu_main
assert "SafeArea::horizontal" in android_main and "SafeArea::toLogicalX" in android_main
assert "manualSideMargins" not in android_main
assert "Platform::safeSideInsets(baseSize.x, baseSize.y, true)" in android_main
assert "androidGlobalMarginsApplied = horizontalInsets.x > 0.001f" in android_main
assert "Main::setSize(layout.width, baseSize.y)" in android_main
assert "Main::setPosition(layout.offsetX, 0.0f)" in android_main
assert "getBaseSize()" in android_platform and "insets.x * scale" in android_platform
assert "getDisplayTextEditorSafeInsets" in android_activity
assert "getDisplayCutout()" in android_activity
assert "safeSideInsets" in filer and "androidGlobalMarginsActive()" in filer
player = read("src/player/player.cpp")
assert "Player::Player(Main *_main) : Rectangle(_main->getSize())" in player
assert "Vector2f pos = main->getSize();" in player
assert "Player::setPosition(pos);" in player
assert "texture = new VideoTexture(main, pos);" in player
assert "Rectangle(_main->getBaseSize())" not in player
assert "VideoTexture(main, main->getBaseSize())" not in player
assert "setPosition(main->getHorizontalInsets().x, 0.0f)" not in player
assert "window.clearFlags(WindowManager.LayoutParams.FLAG_FULLSCREEN);" in android_activity
assert "SOFT_INPUT_ADJUST_RESIZE" in android_activity
assert "Math.max(1, usableHeight - padding * 2)" in android_activity
assert "edit.setSelection(0);" in android_activity
assert "horizontal(float fullWidth" in android_ui
print("PASS Android display-cutout insets are applied automatically; manual margin settings are removed")
menu_impl = read("src/menus/menu.cpp")
assert "belongs to the menu's scroll container" in menu_impl
assert "scrollOffset - dy" in menu_impl

input_map = read("src/app/input_map.cpp")
text_input = read("src/ui/text_input.cpp")
assert "bool TextInput::requestKeyboard()" in text_input
assert "pplay::Keyboard::edit(placeholder, edited, false)" in text_input
assert "input->requestKeyboard()" in shared_dialog_impl
assert "onTextInputChange(&rows[inputIndex].item, input->text())" in shared_dialog_impl
assert "SDL_StartTextInput();" in input_map

status_bar = read("src/ui/status_bar.cpp")
platform = read("src/app/platform.cpp")
activity = read("android/app/src/main/java/com/freetushkan/pplay/PPlayActivity.java")
assert "OPT_ANDROID_SHOW_BATTERY" in status_bar
assert "Platform::isAndroidTouchDevice()" in status_bar
assert "FEATURE_LEANBACK" in activity and "UI_MODE_TYPE_TELEVISION" in activity
assert "static const bool touchDevice" in platform
print("PASS slider swipe routing, keyboard reactivation and Android battery device policy")

filer = read("src/filer/filer.cpp")
assert "pointerClock.getElapsedTime().asMilliseconds() >= 500" not in filer
assert "if (pointerDragging && std::fabs(totalDy) > verticalThreshold)" in filer
print("PASS file-list touch scrolling starts as soon as the drag threshold is crossed")

# Linux mouse-touch emulation is intentionally opt-in and shares the normal
# touch dispatch path; right-click becomes the app's standard Back action.
linux_input_header = read("src/app/input_map.h")
linux_input = read("src/app/input_map.cpp")
linux_config_header = read("src/app/pplay_config.h")
linux_config = read("src/app/pplay_config.cpp")
linux_main = read("src/main.cpp")
linux_menu = read("src/menus/menu_main.cpp")
linux_emulation_guard_start = linux_input_header.find("#ifdef __LINUX__")
linux_emulation_guard_end = linux_input_header.find("#endif", linux_emulation_guard_start)
assert linux_emulation_guard_start >= 0 and linux_emulation_guard_end > linux_emulation_guard_start
assert "void setLinuxMouseTouchEmulation(bool enabled);" in linux_input_header[linux_emulation_guard_start:linux_emulation_guard_end]
assert "bool g_linuxMouseTouchEmulation = false;" in linux_input
assert "void setLinuxMouseTouchEmulation(bool enabled)" in linux_input
assert "g_linuxMouseTouchEmulation = enabled;" in linux_input
mouse_down_start = linux_input.find("if (event->type == SDL_MOUSEBUTTONDOWN)")
mouse_down_end = linux_input.find("} else if (event->type == SDL_MOUSEBUTTONUP", mouse_down_start)
mouse_down = linux_input[mouse_down_start:mouse_down_end]
assert "g_pointerGestureTouch = g_linuxMouseTouchEmulation;" in mouse_down
right_click_start = linux_input.find("event->type == SDL_MOUSEBUTTONUP && event->button.button == SDL_BUTTON_RIGHT")
right_click_end = linux_input.find("} else if (event->type == SDL_MOUSEMOTION", right_click_start)
right_click = linux_input[right_click_start:right_click_end]
assert "if (g_linuxMouseTouchEmulation)" in right_click
assert "addPending(Input::Button::B);" in right_click
assert "addPending(pplay::InputMap::PointerContext);" in right_click
assert '#define OPT_LINUX_MOUSE_TOUCH_EMULATION "LINUX_MOUSE_TOUCH_EMULATION"' in linux_config_header
assert "addOption({OPT_LINUX_MOUSE_TOUCH_EMULATION, (int) 0});" in linux_config
linux_interface_group_start = linux_config.find('{"interface", {')
linux_interface_group_end = linux_config.find('{"networks",', linux_interface_group_start)
assert linux_interface_group_start >= 0 and linux_interface_group_end > linux_interface_group_start
assert "OPT_LINUX_MOUSE_TOUCH_EMULATION" in linux_config[linux_interface_group_start:linux_interface_group_end]
assert 'MenuItem("Mouse touch emulation", "interface.png", Pos::Top)' in linux_menu
assert 'addSubmenu("Mouse touch emulation"' in linux_menu
assert "OPT_LINUX_MOUSE_TOUCH_EMULATION" in linux_menu
assert "setLinuxMouseTouchEmulation(" in linux_main
assert "config->getOption(OPT_LINUX_MOUSE_TOUCH_EMULATION)->getInteger() != 0" in linux_main
print("PASS Linux mouse-touch debug mode: LMB follows touch/swipe routing and RMB maps to Back")

assert 'Mouse touch emulation = Mouse touch emulation' in read("data/common/romfs/lang/en.lang")
assert 'Mouse touch emulation = Эмуляция касаний мышью' in read("data/common/romfs/lang/ru.lang")
assert 'Left mouse button follows the touch and swipe input route; right mouse button goes Back = Left mouse button follows the touch and swipe input route; right mouse button goes Back' in read("data/common/romfs/lang/en.lang")
assert 'Left mouse button follows the touch and swipe input route; right mouse button goes Back = ЛКМ использует маршрут сенсорного ввода и свайпов, ПКМ выполняет команду «Назад»' in read("data/common/romfs/lang/ru.lang")


# Constructor-time location/session restoration must not show a modal or flip
# the renderer before its main loop starts. User-initiated module switches retain
# the default true argument.
main_modules = read("src/main_modules.cpp")
filer_header = read("src/filer/filer.h")
assert "showLast(false);" in main and "restoreSession(false);" in main
assert "void Main::showLast(bool showWaitOverlay)" in main_modules
assert "void Main::show(MenuType type, bool showWaitOverlay)" in main_modules
assert "void Main::restoreSession(bool showWaitOverlay)" in main_modules
assert "virtual bool getDir(const std::string &path, bool showWaitOverlay = true);" in filer_header
assert "bool Filer::getDir(const std::string &p, bool showWaitOverlay)" in filer
get_dir = filer[filer.find("bool Filer::getDir("):]
assert "showWaitOverlay && waitForP2PlayCatalog" in get_dir
assert "filer->getDir(dirPath, showWaitOverlay)" in main_modules
restore_start = main_modules.index("void Main::restoreSession(bool showWaitOverlay)")
restore_end = main_modules.index("\n}\n", restore_start)
restore_body = main_modules[restore_start:restore_end]
assert "filer->getDir(resumeDir, showWaitOverlay)" in restore_body
assert "filer->getDir(listPath, showWaitOverlay)" in restore_body
print("PASS startup P2Play restore suppresses the modal; explicit module navigation still enables it")

# The default module restore branch must propagate the constructor opt-out too.
assert "show(currentModuleIndex > 0 ? MenuType::Network : MenuType::Local, showWaitOverlay);" in main_modules


# Built-in P2Play startup is deferred until the embedded worker is ready, so
# construction and the first rendered frame never wait on the network engine.
assert "startupP2PlayRestorePending = true;" in main_modules
assert "if (startupP2PlayRestorePending && !showWaitOverlay) return;" in main_modules
assert "const bool embeddedChanged = pplayIo->updateEmbedded();" in main
assert "if (embeddedChanged && pplayIo->embeddedReady())" in main
assert "show(MenuType::Network, false);" in main
assert "restoreSession(false);" in main
