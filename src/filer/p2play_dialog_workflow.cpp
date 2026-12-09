#include <algorithm>
#include <cctype>
#include <cstdint>
#include <exception>
#include <limits>
#include <sstream>
#include <json.hpp>
#include <utility>

#include "filer.h"
#include "main.h"
#include "p2play_dialog.h"
#include "p2play.h"
#include "p2play_list_ui.h"
#include "io.h"
#include "utility.h"
#include "pplay_config.h"

using namespace c2d;

namespace {
    using Position = DialogItem::Position;

    DialogItem p2playDialogRow(const std::string &key, const std::string &label,
                                     const std::string &value = {}, bool selectable = true,
                                     Position position = Position::Body, const std::string &data = {},
                                     int id = 0, int rowGroup = 0) {
        DialogItem item;
        item.name = key;
        item.label = label;
        item.value = value;
        item.position = position;
        item.payload = data;
        item.id = id;
        item.selectable = selectable;
        item.rowGroup = rowGroup;
        return item;
    }

    std::string trimP2PlayInput(std::string value) {
        const size_t first = value.find_first_not_of(" \t\r\n");
        if (first == std::string::npos) return {};
        return value.substr(first, value.find_last_not_of(" \t\r\n") - first + 1);
    }

    int p2playStableDialogId(const std::string &action, const std::string &key) {
        uint32_t hash = 2166136261u;
        const std::string value = action + "\\n" + key;
        for (unsigned char ch : value) {
            hash ^= ch;
            hash *= 16777619u;
        }
        const int id = static_cast<int>(hash & 0x7fffffffu);
        return id == 0 ? 1 : id;
    }

    bool parseP2PlayMegabytes(const std::string &value, int64_t *bytes) {
        if (bytes == nullptr || value.empty() || value.size() > 5 ||
            value.find_first_not_of("0123456789") != std::string::npos) return false;
        int64_t mib = 0;
        try {
            mib = std::stoll(value);
        } catch (...) {
            return false;
        }
        if (mib < 0 || mib > 16384) return false;
        *bytes = mib * 1024 * 1024;
        return true;
    }

    std::string libraryMarkLabel(const std::string &mark) {
        if (mark.empty()) return pplay::tr("All tags");
        if (mark == "none") return pplay::tr("Untagged");
        return mark;
    }
}

void Filer::ensureP2PlayDialog() {
    if (p2playDialog != nullptr) return;

    const Vector2f screen = main->getSize();
    const float width = std::min(screen.x * 0.84f, 920.0f * main->getScaling().x);
    const float height = screen.y * 0.84f;
    const FloatRect rect{0, 0, width, height};
    p2playDialog = new P2PlayDialog(main, rect,
        [this](const std::string &action, const std::string &data, int id, int direction) {
            handleP2PlayDialogAction(action, data, id, direction);
        });
    main->add(p2playDialog);
}

void Filer::showP2PlayDialog(const std::string &title, const std::vector<DialogItem> &items,
                             const std::string &selection, bool preserveFocus) {
    ensureP2PlayDialog();
    p2playDialog->open(title, items, selection, preserveFocus,
                       p2playDialogMode == P2PlayDialogMode::ManageLists);
    if (p2playDialogMode != P2PlayDialogMode::ManageLists) {
        std::lock_guard<std::mutex> lock(p2playManageListsRefreshMutex);
        p2playManageListsRefreshReady = false;
    }
}

void Filer::closeP2PlayDialog() {
    if (p2playDialog != nullptr) p2playDialog->close();
    p2playDialogMode = P2PlayDialogMode::None;
    p2playDetailsHash.clear();
    p2playDetailsReturnToSearch = false;
}

void Filer::loadP2PlaySearchHistory(const std::string &contextPath) {
    std::string account, ignoredPassword;
    std::string historyContext = contextPath;
    if (pplay::Io::get() != nullptr &&
        pplay::Io::get()->loginOf(contextPath, &account, &ignoredPassword) && !account.empty()) {
        historyContext += "|" + account;
    }
    const std::string key = pplay::Utility::md5hash(historyContext + "|torrent-name");
    if (key == p2playSearchHistoryKey) return;

    p2playSearchHistoryKey = key;
    p2playSearchHistoryFile = pplay::Utility::getDataPath() +
        "p2play_search_" + key + ".json";
    p2playSearchHistory.clear();

    std::string contents;
    if (pplay::Io::get() == nullptr ||
        !pplay::Io::get()->readText(p2playSearchHistoryFile, contents)) {
        return;
    }
    const nlohmann::json document = nlohmann::json::parse(contents, nullptr, false);
    if (document.is_discarded() || !document.is_object() ||
        !document.contains("queries") || !document["queries"].is_array()) {
        pplay::Utility::log(pplay::Utility::LogLevel::Debug,
                            "P2Play: ignoring invalid search history JSON");
        return;
    }

    auto lower = [](const std::string &value) {
        std::string result = value;
        std::transform(result.begin(), result.end(), result.begin(),
            [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
        return result;
    };
    for (const auto &entry : document["queries"]) {
        if (!entry.is_string()) continue;
        const std::string query = trimP2PlayInput(entry.get<std::string>());
        if (query.empty()) continue;
        const std::string normalized = lower(query);
        const bool duplicate = std::any_of(p2playSearchHistory.begin(), p2playSearchHistory.end(),
            [&](const std::string &existing) { return lower(existing) == normalized; });
        if (!duplicate) p2playSearchHistory.push_back(query);
        if (p2playSearchHistory.size() >= 10) break;
    }
}

void Filer::saveP2PlaySearchHistory() {
    if (p2playSearchHistoryFile.empty() || pplay::Io::get() == nullptr) return;
    nlohmann::json document;
    document["version"] = 1;
    document["queries"] = p2playSearchHistory;
    if (!pplay::Io::get()->writeText(p2playSearchHistoryFile, document.dump(2))) {
        pplay::Utility::log(pplay::Utility::LogLevel::Info,
                            "P2Play: failed to save torrent search history");
    }
}

void Filer::rememberP2PlaySearchQuery(const std::string &value) {
    if (p2playSearchHistoryFile.empty()) loadP2PlaySearchHistory(p2playDialogContext);
    const std::string query = trimP2PlayInput(value);
    if (query.empty()) return;

    std::string normalized = query;
    std::transform(normalized.begin(), normalized.end(), normalized.begin(),
        [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    p2playSearchHistory.erase(std::remove_if(p2playSearchHistory.begin(), p2playSearchHistory.end(),
        [&](const std::string &existing) {
            std::string candidate = existing;
            std::transform(candidate.begin(), candidate.end(), candidate.begin(),
                [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
            return candidate == normalized;
        }), p2playSearchHistory.end());
    p2playSearchHistory.insert(p2playSearchHistory.begin(), query);
    if (p2playSearchHistory.size() > 10) p2playSearchHistory.resize(10);
    saveP2PlaySearchHistory();
}

std::vector<std::string> Filer::filteredP2PlaySearchHistory(const std::string &value) const {
    std::string needle = value;
    std::transform(needle.begin(), needle.end(), needle.begin(),
        [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    std::vector<std::string> result;
    for (const auto &query : p2playSearchHistory) {
        std::string candidate = query;
        std::transform(candidate.begin(), candidate.end(), candidate.begin(),
            [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
        if (needle.empty() || candidate.find(needle) != std::string::npos) {
            result.push_back(query);
            if (result.size() == 10) break;
        }
    }
    return result;
}

void Filer::returnFromP2PlayManageLists() {
    if (p2playManageReturnToListSelection) {
        p2playManageReturnToListSelection = false;
        openP2PlayListSelection();
    } else {
        openP2PlaySearchDialog(p2playDialogContext, true);
    }
}

void Filer::openP2PlaySearchDialog(const std::string &contextPath, bool preserveFocus) {
    const std::string root = pplay::P2Play::directoryForRestore(contextPath);
    p2playDialogContext = root.empty() ? contextPath : root;
    loadP2PlaySearchHistory(p2playDialogContext);

    if (p2playSubscribedListCount < 0) {
        std::vector<pplay::P2Play::CatalogList> lists;
        std::string error;
        const int timeout = pplay::Io::get() != nullptr
            ? pplay::Io::get()->networkTimeout(p2playDialogContext) : 15;
        bool loaded = false;
        {
            P2PlayWaitScope wait(main);
            loaded = pplay::P2Play::getCatalogLists(p2playDialogContext, timeout, &lists, &error);
        }
        if (loaded) {
            p2playSubscribedListCount = static_cast<int>(lists.size());
        } else {
            pplay::Utility::log(pplay::Utility::LogLevel::Debug,
                                "P2Play: cannot count subscribed lists: " + error);
        }
    }

    p2playDialogMode = P2PlayDialogMode::Search;
    p2playSearchRestoreFocus = preserveFocus;
    rebuildP2PlaySearchDialog();
}

void Filer::rebuildP2PlaySearchDialog() {
    const bool preserveFocus = p2playSearchRestoreFocus;
    p2playSearchRestoreFocus = false;
    std::vector<DialogItem> items;
    DialogItem input = p2playDialogRow("torrent-name", pplay::tr("Enter a torrent name"),
        p2playSearchQuery, true, Position::Body);
    input.textInput = true;
    input.inputHistory = true;
    input.nextFocused = TextInputNextFocused::Right;
    input.showBackground = false;
    input.inputSuggestions = filteredP2PlaySearchHistory(p2playSearchQuery);
    items.push_back(std::move(input));

    const std::string listCount = !p2playSelectedLists.empty()
        ? std::to_string(p2playSelectedLists.size())
        : p2playSubscribedListCount >= 0
            ? std::to_string(p2playSubscribedListCount)
            : pplay::tr("All");

    // Primary actions are immediately below the input, before any results.
    items.push_back(p2playDialogRow("search-close", pplay::tr("Close"), {},
                                    true, Position::Body, {}, 0, 2));
    items.push_back(p2playDialogRow("search-choose-lists", pplay::tr("Lists"),
                                    listCount, true, Position::Body, {}, 0, 2));
    items.push_back(p2playDialogRow("search-run", pplay::tr("Search"), {},
                                    true, Position::Body, {}, 0, 2));

    if (p2playSearchPerformed) {
        if (p2playDialogResults.empty()) {
            items.push_back(p2playDialogRow("search-no-results", pplay::tr("No results found"), {}, false));
        } else {
            DialogItem heading = p2playDialogRow("search-results-heading", pplay::tr("Results"), {}, false);
            heading.showBackground = false;
            heading.heading = true;
            items.push_back(std::move(heading));
            for (size_t i = 0; i < p2playDialogResults.size(); ++i) {
                const auto &result = p2playDialogResults[i];
                const std::string size = result.size > 0
                    ? pplay::Utility::formatSize(static_cast<uint64_t>(result.size)) : std::string();
                DialogItem row = p2playDialogRow("catalog-result", result.title, size, true,
                    Position::Body, result.hash, static_cast<int>(i));
                row.id = static_cast<int>(i) + 1;
                row.trailingValue = !size.empty();
                row.valueAccent = true;
                row.valueLarge = true;
                items.push_back(std::move(row));
            }
        }
    }

    showP2PlayDialog(pplay::tr("Search torrents"), items,
                     preserveFocus ? std::string() : "torrent-name", preserveFocus);
    if (preserveFocus && p2playDialog != nullptr) {
        if (p2playSearchFocusId >= 0) p2playDialog->selectId(p2playSearchFocusId);
        else p2playDialog->select(p2playSearchFocusName.empty() ? "torrent-name" : p2playSearchFocusName);
        p2playSearchFocusId = -1;
        p2playSearchFocusName.clear();
    }
}

void Filer::openP2PlayListSelection() {
    p2playManageReturnToListSelection = false;
    std::vector<pplay::P2Play::CatalogList> lists;
    std::string error;
    const int timeout = pplay::Io::get() != nullptr
        ? pplay::Io::get()->networkTimeout(p2playDialogContext) : 15;
    bool ok = false;
    {
        P2PlayWaitScope wait(main);
        ok = pplay::P2Play::getCatalogLists(p2playDialogContext, timeout, &lists, &error);
    }
    if (!ok) {
        main->showMessage("P2Play", error, pplay::tr("OK"));
        return;
    }
    p2playSubscribedListCount = static_cast<int>(lists.size());
    p2playDialogLists.clear();
    for (const auto &list : lists) {
        P2PlayDialogList item;
        item.pubkey = list.pubkey;
        item.name = list.name;
        item.description = list.description;
        item.subscribed = true;
        p2playDialogLists.push_back(std::move(item));
    }
    p2playDialogMode = P2PlayDialogMode::SearchLists;
    rebuildP2PlayListSelection();
}

void Filer::rebuildP2PlayListSelection() {
    std::vector<DialogItem> items;
    items.push_back(p2playDialogRow("search-lists-all", pplay::tr("Search all lists"),
        p2playSelectedLists.empty() ? pplay::tr("Selected") : pplay::tr("Use all")));
    if (p2playDialogLists.empty()) {
        items.push_back(p2playDialogRow("search-lists-empty",
            pplay::tr("No subscribed lists. Search all lists is still available."), {}, false));
    } else {
        for (const auto &list : p2playDialogLists) {
            const bool selected = std::find(p2playSelectedLists.begin(), p2playSelectedLists.end(),
                                            list.pubkey) != p2playSelectedLists.end();
            items.push_back(p2playDialogRow("search-list-toggle", list.name,
                selected ? pplay::tr("Selected") : pplay::tr("Not selected"),
                true, Position::Body, list.pubkey));
        }
    }
    items.push_back(p2playDialogRow("search-lists-manage", pplay::tr("Manage lists…")));
    items.push_back(p2playDialogRow("search-lists-done", pplay::tr("Done"), {},
                                    true, Position::Footer));
    showP2PlayDialog(pplay::tr("List selection"), items, "search-lists-done");
}

void Filer::openP2PlayManageLists(bool preserveFocus) {
    // Serialize generation changes with worker completion. A response from an old
    // refresh must not be published after this dialog has been reopened/refreshed.
    {
        std::lock_guard<std::mutex> lock(p2playManageListsRefreshMutex);
        p2playManageListsRefreshGeneration.fetch_add(1);
        p2playManageListsRefreshReady = false;
    }
    p2playDialogMode = P2PlayDialogMode::ManageLists;
    p2playManageListsError.clear();
    std::vector<pplay::P2Play::DiscoveredCatalogList> lists;
    std::string error;
    const int timeout = pplay::Io::get() != nullptr
        ? pplay::Io::get()->networkTimeout(p2playDialogContext) : 15;
    bool ok = false;
    {
        P2PlayWaitScope wait(main);
        ok = pplay::P2Play::getDiscoveredCatalogLists(p2playDialogContext, timeout, &lists, &error);
    }
    if (!ok) {
        p2playDialogLists.clear();
        p2playManageListsError = error.empty() ? pplay::tr("Could not load list inventory") : error;
        rebuildP2PlayManageListsDialog(preserveFocus);
        return;
    }
    p2playManageListsError.clear();
    p2playDialogLists.clear();
    p2playSubscribedListCount = static_cast<int>(std::count_if(lists.begin(), lists.end(),
        [](const pplay::P2Play::DiscoveredCatalogList &entry) { return entry.subscribed; }));
    for (const auto &entry : lists) {
        P2PlayDialogList item;
        item.pubkey = entry.list.pubkey;
        item.name = entry.list.name;
        item.description = entry.list.description;
        item.holders = entry.holders;
        item.subscribed = entry.subscribed;
        p2playDialogLists.push_back(std::move(item));
    }

    p2playDialogMode = P2PlayDialogMode::ManageLists;
    rebuildP2PlayManageListsDialog(preserveFocus);
    startP2PlayManageListsRefresh();
}

void Filer::rebuildP2PlayManageListsDialog(bool preserveFocus) {
    std::vector<DialogItem> items;
    if (!p2playManageListsError.empty()) {
        items.push_back(p2playDialogRow("manage-error",
            pplay::tr("Error: ") + p2playManageListsError, {}, false));
    } else if (p2playDialogLists.empty()) {
        items.push_back(p2playDialogRow("manage-empty", pplay::tr("No lists were discovered"), {}, false));
    }

    int group = 10;
    for (const auto &list : p2playDialogLists) {
        const int rowGroup = group++;
        DialogItem name = p2playDialogRow("manage-list-name", list.name, {}, false,
                                          Position::Body, list.pubkey);
        name.showBackground = false;
        name.column = 0;
        name.rowGroup = rowGroup;
        items.push_back(std::move(name));

        std::string description = list.description;
        if (list.holders > 0) {
            if (!description.empty()) description += " · ";
            description += std::to_string(list.holders) + " " + pplay::tr("holders");
        }
        DialogItem descriptionCell = p2playDialogRow("manage-list-description", description, {}, false,
                                                      Position::Body, list.pubkey);
        descriptionCell.showBackground = false;
        descriptionCell.column = 1;
        descriptionCell.rowGroup = rowGroup;
        descriptionCell.maxWidth = 220.0f;
        descriptionCell.maxLines = 2;
        items.push_back(std::move(descriptionCell));

        DialogItem subscription = p2playDialogRow("manage-list-toggle",
            pplay::tr(list.subscribed ? "Unsubscribe" : "Subscribe"), {}, true,
            Position::Body, list.pubkey, p2playStableDialogId("manage-list-toggle", list.pubkey));
        subscription.column = 2;
        subscription.rowGroup = rowGroup;
        items.push_back(std::move(subscription));

        DialogItem configure = p2playDialogRow("manage-list-configure", list.subscribed ? pplay::tr("Configure") : " ", {},
            list.subscribed, Position::Body, list.pubkey,
            p2playStableDialogId("manage-list-configure", list.pubkey));
        configure.showBackground = list.subscribed;
        configure.column = 3;
        configure.rowGroup = rowGroup;
        items.push_back(std::move(configure));
    }

    items.push_back(p2playDialogRow("manage-done", pplay::tr("Back to search"), {},
                                    true, Position::Footer, {}, 0, 2));
    items.push_back(p2playDialogRow("manage-refresh", pplay::tr("Refresh list inventory"), {},
                                    true, Position::Footer, {}, 0, 2));
    showP2PlayDialog(pplay::tr("Manage lists"), items, "manage-done", preserveFocus);
}

void Filer::rebuildP2PlayManageListActionsDialog() {
    std::vector<DialogItem> items;
    items.push_back(p2playDialogRow("manage-config-refresh", pplay::tr("Refresh list"), {},
                                    true, Position::Body, p2playManageKey));
    items.push_back(p2playDialogRow("manage-config-policy", pplay::tr("Configure policy"), {},
                                    true, Position::Body, p2playManageKey));
    items.push_back(p2playDialogRow("manage-config-back", pplay::tr("Back to lists"), {},
                                    true, Position::Footer));
    showP2PlayDialog(pplay::tr("Configure"), items, "manage-config-refresh");
}

void Filer::startP2PlayManageListsRefresh() {
    if (p2playManageListsRefreshRunning.load()) return;
    if (p2playManageListsThread.joinable()) p2playManageListsThread.join();

    const std::string context = p2playDialogContext;
    const uint64_t generation = p2playManageListsRefreshGeneration.load();
    const int timeout = pplay::Io::get() != nullptr
        ? pplay::Io::get()->networkTimeout(context) : 15;
    p2playManageListsRefreshRunning.store(true);
    try {
        p2playManageListsThread = std::thread([this, context, generation, timeout]() {
            std::vector<pplay::P2Play::DiscoveredCatalogList> discovered;
            std::string error;
            bool ok = false;
            try {
                ok = pplay::P2Play::getDiscoveredCatalogLists(context, timeout, &discovered, &error);
            } catch (const std::exception &exception) {
                error = exception.what();
            } catch (...) {
                error = "Unknown list refresh error";
            }

            std::vector<P2PlayDialogList> converted;
            if (ok) {
                for (const auto &entry : discovered) {
                    P2PlayDialogList item;
                    item.pubkey = entry.list.pubkey;
                    item.name = entry.list.name;
                    item.description = entry.list.description;
                    item.holders = entry.holders;
                    item.subscribed = entry.subscribed;
                    converted.push_back(std::move(item));
                }
            }

            {
                std::lock_guard<std::mutex> lock(p2playManageListsRefreshMutex);
                if (generation == p2playManageListsRefreshGeneration.load()) {
                    p2playManageListsRefreshContext = context;
                    p2playManageListsRefreshError = ok ? std::string() : error;
                    if (ok) p2playManageListsPending = std::move(converted);
                    p2playManageListsRefreshReady = true;
                }
            }
            p2playManageListsRefreshRunning.store(false);
        });
    } catch (const std::exception &exception) {
        p2playManageListsRefreshRunning.store(false);
        pplay::Utility::log(pplay::Utility::LogLevel::Debug,
                            "Filer: cannot start P2Play list refresh: " + std::string(exception.what()));
    }
}

void Filer::applyP2PlayManageListsRefresh() {
    // Do not rebuild MenuButton objects while a mouse/touch press is captured;
    // the queued refresh stays pending until the pointer gesture finishes.
    if (p2playDialogMode == P2PlayDialogMode::ManageLists && p2playDialog != nullptr &&
        p2playDialog->isVisible() && p2playDialog->hasPointerCapture()) return;

    std::vector<P2PlayDialogList> refreshed;
    std::string context, error;
    bool ready = false;
    {
        std::lock_guard<std::mutex> lock(p2playManageListsRefreshMutex);
        if (p2playManageListsRefreshReady) {
            ready = true;
            context = p2playManageListsRefreshContext;
            error = p2playManageListsRefreshError;
            if (error.empty()) refreshed = p2playManageListsPending;
            p2playManageListsRefreshReady = false;
        }
    }
    if (!ready || p2playDialogMode != P2PlayDialogMode::ManageLists ||
        context != p2playDialogContext || p2playDialog == nullptr || !p2playDialog->isVisible()) return;
    if (!error.empty()) {
        pplay::Utility::log(pplay::Utility::LogLevel::Debug,
                            "Filer: P2Play list inventory refresh: " + error);
        p2playManageListsError = error;
        rebuildP2PlayManageListsDialog(true);
        return;
    }

    p2playManageListsError.clear();
    p2playSubscribedListCount = static_cast<int>(std::count_if(refreshed.begin(), refreshed.end(),
        [](const P2PlayDialogList &entry) { return entry.subscribed; }));
    p2playDialogLists = std::move(refreshed);
    // Menu::setItems restores the selected action by its stable (name, id) pair.
    // The row id is derived from action + public key, so discovery reordering or a
    // changing holder count cannot move focus to another list.
    rebuildP2PlayManageListsDialog(true);
}

void Filer::openP2PlayListPolicy(const std::string &key) {
    pplay::P2Play::ListPolicy policy;
    std::string error;
    const int timeout = pplay::Io::get() != nullptr
        ? pplay::Io::get()->networkTimeout(p2playDialogContext) : 15;
    bool ok = false;
    {
        P2PlayWaitScope wait(main);
        ok = pplay::P2Play::getListPolicy(p2playDialogContext, key, timeout, &policy, &error);
    }
    if (!ok) {
        p2playManageListsError = error;
        rebuildP2PlayManageListsDialog(true);
        return;
    }
    p2playManageListsError.clear();
    p2playManageKey = key;
    p2playRecordBudget = policy.recordBytes;
    p2playPolicyShards = policy.requested;
    p2playPolicyShardNames.clear();
    for (const auto &shard : policy.shards) p2playPolicyShardNames.push_back(shard.name);
    p2playDialogMode = P2PlayDialogMode::ManagePolicy;
    rebuildP2PlayPolicyDialog();
}

void Filer::rebuildP2PlayPolicyDialog() {
    const bool all = std::find(p2playPolicyShards.begin(), p2playPolicyShards.end(), "*")
                     != p2playPolicyShards.end();
    std::vector<DialogItem> items;
    DialogItem budget = p2playDialogRow("policy-budget", pplay::tr("Compressed records budget"),
        std::to_string(std::max<int64_t>(0, p2playRecordBudget) / (1024 * 1024)) + " MiB",
        true, Position::Body);
    budget.slider = std::max(0.0f, std::min(1.0f,
        static_cast<float>(p2playRecordBudget / (1024.0 * 1024.0)) / 16384.0f));
    budget.sliderStep = 64.0f / 16384.0f;
    budget.sliderDefault = 0.0f;
    budget.sliderDisplayMax = 16384.0f;
    budget.sliderSuffix = " MiB";
    budget.trailingValue = true;
    items.push_back(std::move(budget));
    items.push_back(p2playDialogRow("policy-all", pplay::tr("All shards"),
        all ? pplay::tr("Included") : pplay::tr("Not selected")));
    for (const auto &name : p2playPolicyShardNames) {
        const bool included = all || std::find(p2playPolicyShards.begin(), p2playPolicyShards.end(), name)
                                      != p2playPolicyShards.end();
        items.push_back(p2playDialogRow("policy-shard", pplay::P2Play::shardLabel(name),
            included ? pplay::tr("Include") : pplay::tr("Skip"),
            true, Position::Body, name));
    }
    items.push_back(p2playDialogRow("policy-save", pplay::tr("Save policy"), {},
                                    true, Position::Footer));
    items.push_back(p2playDialogRow("policy-back", pplay::tr("Back to lists"), {},
                                    true, Position::Footer));
    showP2PlayDialog(pplay::tr("List policy"), items, "policy-budget");
}

void Filer::openP2PlaySortFilter(const std::string &contextPath) {
    const std::string root = pplay::P2Play::directoryForRestore(contextPath);
    p2playDialogContext = root.empty() ? contextPath : root;
    const auto current = pplay::P2Play::getLibraryQuery(p2playDialogContext);
    p2playFilterQuery = current.query;
    p2playFilterMark = current.marks;
    p2playFilterSort = current.sort.empty() ? "date" : current.sort;
    p2playFilterOrder = current.order.empty() ? "desc" : current.order;

    std::string error;
    const int timeout = pplay::Io::get() != nullptr
        ? pplay::Io::get()->networkTimeout(p2playDialogContext) : 15;
    bool ok = false;
    {
        P2PlayWaitScope wait(main);
        ok = pplay::P2Play::getLibraryMarks(p2playDialogContext, timeout,
                                                  &p2playMarks, &error);
    }
    if (!ok) {
        main->showMessage("P2Play", error, pplay::tr("OK"));
        return;
    }
    p2playDialogMode = P2PlayDialogMode::SortFilter;
    rebuildP2PlaySortFilterDialog();
}

void Filer::rebuildP2PlaySortFilterDialog() {
    std::vector<DialogItem> items;
    items.push_back(p2playDialogRow("filter-query", pplay::tr("Search"),
        p2playFilterQuery.empty() ? pplay::tr("Any title") : p2playFilterQuery));
    items.push_back(p2playDialogRow("filter-mark", pplay::tr("Tag"),
        libraryMarkLabel(p2playFilterMark)));
    const std::string sort = p2playFilterSort == "title" ? pplay::tr("Title")
        : p2playFilterSort == "size" ? pplay::tr("Size") : pplay::tr("Date added");
    items.push_back(p2playDialogRow("filter-sort", pplay::tr("Sort by"), sort));
    items.push_back(p2playDialogRow("filter-order", pplay::tr("Order"),
        p2playFilterOrder == "asc" ? pplay::tr("Ascending") : pplay::tr("Descending")));
    // Group the three primary actions into one compact footer row.
    items.push_back(p2playDialogRow("filter-apply", pplay::tr("Apply"), {},
                                    true, Position::Footer, {}, 0, 2));
    items.push_back(p2playDialogRow("filter-reset", pplay::tr("Reset"), {},
                                    true, Position::Footer, {}, 0, 2));
    items.push_back(p2playDialogRow("filter-cancel", pplay::tr("Cancel"), {},
                                    true, Position::Footer, {}, 0, 2));
    showP2PlayDialog(pplay::tr("Sort and filter"), items, "filter-query");
}

void Filer::openP2PlayAddDialog(const std::string &contextPath) {
    const std::string root = pplay::P2Play::directoryForRestore(contextPath);
    p2playDialogContext = root.empty() ? contextPath : root;
    p2playDialogMode = P2PlayDialogMode::Add;

    const int timeout = pplay::Io::get() != nullptr
        ? pplay::Io::get()->networkTimeout(p2playDialogContext) : 15;
    std::string categoryError;
    std::vector<c2d::Io::File> categories;
    const std::string categoriesPath = pplay::P2Play::catalogCategoriesPath(p2playDialogContext);
    if (!categoriesPath.empty()) {
        P2PlayWaitScope wait(main);
        categories = pplay::P2Play::getDirList(categoriesPath, timeout, &categoryError);
    }
    const bool hasCategories = !categories.empty();

    std::vector<DialogItem> items;
    const int quickActionGroup = hasCategories ? 2 : 0;
    items.push_back(p2playDialogRow("add-search", pplay::tr("Search torrents"), {},
                                    true, Position::Body, {}, 0, quickActionGroup));
    if (hasCategories) {
        items.push_back(p2playDialogRow("add-browse-categories", pplay::tr("Browse categories"), {},
                                        true, Position::Body, {}, 0, 2));
    }
    items.push_back(p2playDialogRow("add-link", pplay::tr("Magnet or torrent URL")));
    items.push_back(p2playDialogRow("add-file", pplay::tr("Local .torrent file")));
    items.push_back(p2playDialogRow("add-cancel", pplay::tr("Cancel"), {}, true, Position::Footer));
    showP2PlayDialog(pplay::tr("Add torrent"), items, "add-search");
}

void Filer::searchP2PlayCatalog() {
    if (p2playDialog != nullptr) {
        p2playSearchQuery = p2playDialog->inputValue("torrent-name");
    }
    p2playSearchQuery = trimP2PlayInput(std::move(p2playSearchQuery));
    rememberP2PlaySearchQuery(p2playSearchQuery);
    p2playDialogResults.clear();
    p2playSearchPerformed = false;
    std::vector<pplay::P2Play::CatalogSearchResult> results;
    std::string error;
    const int timeout = pplay::Io::get() != nullptr
        ? pplay::Io::get()->networkTimeout(p2playDialogContext) : 15;
    bool ok = false;
    {
        P2PlayWaitScope wait(main);
        ok = pplay::P2Play::searchCatalogRecords(p2playDialogContext, p2playSearchQuery,
            p2playSelectedLists, timeout, &results, &error);
    }
    if (!ok) {
        rebuildP2PlaySearchDialog();
        main->showMessage("P2Play", error, pplay::tr("OK"));
        return;
    }
    p2playSearchPerformed = true;
    for (const auto &entry : results) {
        P2PlayDialogResult item;
        item.hash = entry.hash;
        item.title = entry.title;
        item.size = entry.size;
        p2playDialogResults.push_back(std::move(item));
    }
    rebuildP2PlaySearchDialog();
}

void Filer::refreshP2PlayLibrarySelect(const std::string &contextPath, const std::string &hash) {
    pplay::P2Play::LibraryQuery unfiltered;
    pplay::P2Play::setLibraryQuery(contextPath, unfiltered);
    const std::string root = pplay::P2Play::libraryPath(contextPath);
    closeP2PlayDialog();
    if (root.empty() || !getDir(root)) return;
    clearHistory();
    const auto snapshot = getFilesSnapshot();
    for (size_t i = 0; i < snapshot.size(); ++i) {
        if (pplay::P2Play::directTorrentPath(contextPath, hash, snapshot[i].name) == snapshot[i].path) {
            setSelection(static_cast<int>(i));
            return;
        }
    }
    setSelection(0);
}

void Filer::addP2PlayLink(const std::string &contextPath) {
    closeP2PlayDialog();
    std::string link;
    if (!main->editText(pplay::tr("Magnet or torrent URL"), link)) return;
    link = trimP2PlayInput(std::move(link));
    if (link.empty()) return;

    pplay::P2Play::TorrentInfo torrent;
    std::string error;
    const int timeout = pplay::Io::get() != nullptr
        ? pplay::Io::get()->networkTimeout(contextPath) : 15;
    bool ok = false;
    {
        P2PlayWaitScope wait(main);
        ok = pplay::P2Play::addTorrentLink(contextPath, link, "", timeout, &torrent, &error);
    }
    if (!ok) {
        main->showMessage("P2Play", error, pplay::tr("OK"));
        return;
    }
    refreshP2PlayLibrarySelect(contextPath, torrent.hash);
}

void Filer::addP2PlayFile(const std::string &contextPath) {
    std::string home = main->getConfig()->getOption(OPT_HOME_PATH)->getString();
    if (home.empty()) home = "/";
    const int timeout = pplay::Io::get() != nullptr
        ? pplay::Io::get()->networkTimeout(contextPath) : 15;
    // Keep the Add dialog underneath the picker. OpenFileDialog is independent
    // of Filer and returns the selected path without changing its directory.
    main->openFile({".torrent"}, home,
        [this, contextPath, timeout](const std::string &selectedPath) {
            pplay::P2Play::TorrentInfo torrent;
            std::string error;
            bool ok = false;
            {
                P2PlayWaitScope wait(main);
                ok = pplay::P2Play::addTorrentFile(contextPath, selectedPath, timeout, &torrent, &error);
            }
            if (!ok) {
                main->showMessage("P2Play", error, pplay::tr("OK"));
                return;
            }
            refreshP2PlayLibrarySelect(contextPath, torrent.hash);
        });
}

void Filer::showP2PlayCatalogRecord(const std::string &contextPath, const std::string &hash) {
    if (hash.empty()) return;
    const bool returnToSearch = p2playDialogMode == P2PlayDialogMode::Search;
    int searchResultId = -1;
    if (returnToSearch) {
        const auto result = std::find_if(p2playDialogResults.begin(), p2playDialogResults.end(),
            [&](const P2PlayDialogResult &item) { return item.hash == hash; });
        if (result != p2playDialogResults.end()) {
            searchResultId = static_cast<int>(result - p2playDialogResults.begin()) + 1;
        }
    }
    const int timeout = pplay::Io::get() != nullptr
        ? pplay::Io::get()->networkTimeout(contextPath) : 15;
    pplay::P2Play::CatalogDetails catalog;
    pplay::P2Play::TorrentInfo torrent;
    std::string error;

    pplay::P2Play::LibraryQuery query;
    query.query = hash;
    query.limit = 20;
    std::vector<pplay::P2Play::LibraryTorrent> existing;
    bool libraryOk = false;
    {
        P2PlayWaitScope wait(main);
        libraryOk = pplay::P2Play::getLibrary(contextPath, timeout, &existing, &error, query);
    }
    if (!libraryOk) {
        main->showMessage("P2Play", error, pplay::tr("OK"));
        return;
    }
    const auto found = std::find_if(existing.begin(), existing.end(), [&](const pplay::P2Play::LibraryTorrent &item) {
        return item.hash == hash;
    });
    if (found != existing.end()) {
        refreshP2PlayLibrarySelect(contextPath, found->hash);
        return;
    }

    bool catalogOk = false;
    {
        P2PlayWaitScope wait(main);
        catalogOk = pplay::P2Play::getCatalogDetails(contextPath, hash, timeout, &catalog, &error);
    }
    if (!catalogOk) {
        main->showMessage("P2Play", error, pplay::tr("OK"));
        return;
    }

    // Catalog preview is granted and probed on the P2Play server only. It remains
    // transient until the user explicitly confirms Add below.
    if (!catalog.torrentLink.empty()) {
        std::string previewError;
        P2PlayWaitScope wait(main);
        if (!pplay::P2Play::previewTorrentLink(contextPath, catalog.torrentLink, catalog.title,
                timeout, &torrent, &previewError, catalog.tags) && !previewError.empty()) {
            pplay::Utility::log(pplay::Utility::LogLevel::Info,
                                "P2Play catalog preview: " + previewError);
        }
    }

    std::vector<DialogContentBlock> content;
    content.push_back({DialogContentBlock::Style::Heading,
        catalog.title.empty() ? pplay::tr("Torrent") : catalog.title});

    std::vector<std::string> metadata;
    if (catalog.size > 0) {
        metadata.push_back(pplay::tr("Size") + ": " +
            pplay::Utility::formatSize(static_cast<uint64_t>(catalog.size)));
    }
    if (catalog.files > 0) {
        metadata.push_back(pplay::tr("Files") + ": " + std::to_string(catalog.files));
    }
    if (!torrent.previewMediaSummary.empty()) {
        std::string preview = pplay::tr("File") + " #" +
            std::to_string(torrent.previewFileIndex + 1);
        if (!torrent.previewFileName.empty()) preview += " — " + torrent.previewFileName;
        preview += ": " + torrent.previewMediaSummary;
        metadata.push_back(std::move(preview));
        if (torrent.previewHasCover) metadata.push_back(pplay::tr("Embedded cover available"));
    }
    if (!catalog.provenance.empty()) {
        metadata.push_back(pplay::tr("Catalog sources") + ": " + catalog.provenance);
    }
    const auto categoryLabels = pplay::P2PlayListUi::visibleCatalogTags(catalog.tags);
    if (!categoryLabels.empty()) {
        std::string tags = pplay::tr("Categories") + ": ";
        for (size_t i = 0; i < categoryLabels.size(); ++i) {
            if (i) tags += ", ";
            tags += pplay::tr(pplay::P2PlayListUi::catalogTagTranslationKey(categoryLabels[i]));
        }
        metadata.push_back(std::move(tags));
    }
    for (auto &line : metadata) {
        content.push_back({DialogContentBlock::Style::Metadata, std::move(line)});
    }

    // Preserve paragraph breaks in the published description while wrapping each
    // paragraph to the dialog's own content width.
    if (!catalog.description.empty()) {
        std::istringstream description(catalog.description);
        std::string paragraph;
        std::string line;
        auto flushParagraph = [&]() {
            if (!paragraph.empty()) {
                content.push_back({DialogContentBlock::Style::Paragraph, paragraph});
                paragraph.clear();
            }
        };
        while (std::getline(description, line)) {
            line = trimP2PlayInput(std::move(line));
            if (line.empty()) {
                flushParagraph();
                continue;
            }
            if (!paragraph.empty()) paragraph += " ";
            paragraph += line;
        }
        flushParagraph();
    }

    if (!torrent.files.empty()) {
        content.push_back({DialogContentBlock::Style::Section, pplay::tr("Files")});
        for (const auto &file : torrent.files) {
            std::string entry = file.path;
            if (file.size > 0) {
                entry += " (" + pplay::Utility::formatSize(static_cast<uint64_t>(file.size)) + ")";
            }
            content.push_back({DialogContentBlock::Style::ListItem, std::move(entry)});
        }
    }

    std::vector<DialogItem> actions;
    actions.push_back(p2playDialogRow("torrent-add", pplay::tr("Add"), {},
                                     true, Position::Footer, {}, 0, 2));
    actions.push_back(p2playDialogRow("torrent-cancel", pplay::tr("Cancel"), {},
                                     true, Position::Footer, {}, 0, 2));
    p2playDialogContext = pplay::P2Play::directoryForRestore(contextPath);
    if (p2playDialogContext.empty()) p2playDialogContext = contextPath;
    p2playDetailsHash = hash;
    p2playDetailsReturnToSearch = returnToSearch;
    if (returnToSearch) {
        p2playSearchFocusName = "catalog-result";
        p2playSearchFocusId = searchResultId;
    }
    p2playDialogMode = P2PlayDialogMode::TorrentDetails;
    ensureP2PlayDialog();
    p2playDialog->openContent(pplay::tr("Torrent details"), actions, content, "torrent-add");
}

void Filer::openP2PlayPosterSearchDialog(const std::string &contextPath, const std::string &hash,
                                            const std::string &initialTitle) {
    const std::string root = pplay::P2Play::directoryForRestore(contextPath);
    p2playDialogContext = root.empty() ? contextPath : root;
    p2playDialogTorrentHash = hash;
    p2playPosterTitle = initialTitle;
    p2playPosterSuggestions.clear();
    p2playDialogMode = P2PlayDialogMode::PosterSearch;
    rebuildP2PlayPosterSearchDialog();
}

void Filer::rebuildP2PlayPosterSearchDialog() {
    std::vector<DialogItem> items;
    DialogItem input = p2playDialogRow("poster-title", pplay::tr("Original title"),
        p2playPosterTitle, true, Position::Body);
    input.textInput = true;
    input.nextFocused = TextInputNextFocused::Right;
    for (const auto &suggestion : p2playPosterSuggestions) input.inputSuggestions.push_back(suggestion.label);
    items.push_back(std::move(input));
    items.push_back(p2playDialogRow("poster-find", pplay::tr("Search titles"), {},
                                    true, Position::Body, {}, 0, 2));
    items.push_back(p2playDialogRow("poster-close", pplay::tr("Cancel"), {},
                                    true, Position::Footer, {}, 0, 2));
    showP2PlayDialog(pplay::tr("Search poster"), items, "poster-title");
}

void Filer::openP2PlayMarkDialog(const std::string &contextPath, const std::string &hash) {
    const std::string root = pplay::P2Play::directoryForRestore(contextPath);
    p2playDialogContext = root.empty() ? contextPath : root;
    p2playDialogTorrentHash = hash;
    p2playMarkValue.clear();
    p2playDialogMarks.clear();
    const int timeout = pplay::Io::get() != nullptr
        ? pplay::Io::get()->networkTimeout(p2playDialogContext) : 15;
    std::string error;
    {
        P2PlayWaitScope wait(main);
        pplay::P2Play::getLibraryMarks(p2playDialogContext, timeout, &p2playDialogMarks, &error);
        pplay::P2Play::LibraryQuery query;
        query.query = hash; query.limit = 20;
        std::vector<pplay::P2Play::LibraryTorrent> torrents;
        if (pplay::P2Play::getLibrary(p2playDialogContext, timeout, &torrents, &error, query)) {
            const auto found = std::find_if(torrents.begin(), torrents.end(),
                [&](const pplay::P2Play::LibraryTorrent &torrent) { return torrent.hash == hash; });
            if (found != torrents.end()) p2playMarkValue = found->marks;
        }
    }
    p2playDialogMode = P2PlayDialogMode::SetMark;
    rebuildP2PlayMarkDialog();
}

void Filer::rebuildP2PlayMarkDialog() {
    std::vector<DialogItem> items;
    DialogItem input = p2playDialogRow("mark-value", pplay::tr("Tag"),
        p2playMarkValue, true, Position::Body);
    input.textInput = true;
    input.nextFocused = TextInputNextFocused::Right;
    input.inputSuggestions = p2playDialogMarks;
    items.push_back(std::move(input));
    items.push_back(p2playDialogRow("mark-save", pplay::tr("Save tag"), {},
                                    true, Position::Body, {}, 0, 2));
    items.push_back(p2playDialogRow("mark-clear", pplay::tr("Clear tag"), {},
                                    true, Position::Body, {}, 0, 2));
    items.push_back(p2playDialogRow("mark-cancel", pplay::tr("Cancel"), {},
                                    true, Position::Footer, {}, 0, 2));
    showP2PlayDialog(pplay::tr("Set tag"), items, "mark-value");
}

void Filer::handleP2PlayDialogAction(const std::string &action, const std::string &data,
                                     int, int direction) {
    const int timeout = pplay::Io::get() != nullptr
        ? pplay::Io::get()->networkTimeout(p2playDialogContext) : 15;
    std::string error;

    if (p2playDialogMode == P2PlayDialogMode::PosterSearch) {
        if (action == "dialog-back" || action == "poster-close") { closeP2PlayDialog(); return; }
        if (action == "poster-title" && direction == -1) { p2playPosterTitle = data; return; }
        if (action == "poster-title" && direction == 0) {
            p2playPosterTitle = p2playDialog != nullptr ? p2playDialog->inputValue("poster-title") : p2playPosterTitle;
            const auto found = std::find_if(p2playPosterSuggestions.begin(), p2playPosterSuggestions.end(),
                [&](const P2PlayPosterSuggestion &item) { return item.label == p2playPosterTitle; });
            if (found == p2playPosterSuggestions.end()) return;
            bool ok = false;
            {
                P2PlayWaitScope wait(main);
                ok = pplay::P2Play::updateTorrentProviderMetadata(p2playDialogContext,
                    p2playDialogTorrentHash, found->title, found->id, timeout, &error);
            }
            if (!ok) { main->showMessage("P2Play", error, pplay::tr("OK")); return; }
            closeP2PlayDialog();
            if (details != nullptr) details->requestCatalogMetadataRefresh();
            main->getStatus()->show("Info", pplay::tr("Poster lookup requested"));
            return;
        }
        if (action == "poster-find") {
            if (p2playDialog != nullptr) p2playPosterTitle = p2playDialog->inputValue("poster-title");
            std::vector<pplay::P2Play::MetadataSuggestion> results;
            bool ok = false;
            {
                P2PlayWaitScope wait(main);
                ok = pplay::P2Play::getMetadataSuggestions(p2playDialogContext, p2playPosterTitle,
                    timeout, &results, &error);
            }
            if (!ok) { main->showMessage("P2Play", error, pplay::tr("OK")); return; }
            p2playPosterSuggestions.clear();
            for (const auto &result : results) {
                P2PlayPosterSuggestion item;
                item.title = result.title; item.id = result.id; item.year = result.year;
                item.label = result.title + (result.year > 0 ? " (" + std::to_string(result.year) + ")" : "");
                p2playPosterSuggestions.push_back(std::move(item));
            }
            rebuildP2PlayPosterSearchDialog();
            if (p2playPosterSuggestions.empty())
                main->getStatus()->show("Info", pplay::tr("No title matches found"));
            return;
        }
        return;
    }
    if (p2playDialogMode == P2PlayDialogMode::SetMark) {
        if (action == "dialog-back" || action == "mark-cancel") { closeP2PlayDialog(); return; }
        if (action == "mark-value" && direction == -1) { p2playMarkValue = data; return; }
        if (action == "mark-save" || action == "mark-clear") {
            if (action == "mark-clear") p2playMarkValue.clear();
            else if (p2playDialog != nullptr) p2playMarkValue = p2playDialog->inputValue("mark-value");
            bool ok = false;
            {
                P2PlayWaitScope wait(main);
                ok = pplay::P2Play::updateTorrent(p2playDialogContext, p2playDialogTorrentHash,
                    "", false, p2playMarkValue, true, timeout, &error);
            }
            if (!ok) { main->showMessage("P2Play", error, pplay::tr("OK")); return; }
            const std::string hash = p2playDialogTorrentHash;
            const std::string context = p2playDialogContext;
            refreshP2PlayLibrarySelect(context, hash);
            main->getStatus()->show("Info", pplay::tr("Tag updated"));
            return;
        }
        return;
    }

    if (action == "dialog-back") {
        switch (p2playDialogMode) {
            case P2PlayDialogMode::SearchLists:
                p2playManageReturnToListSelection = false;
                openP2PlaySearchDialog(p2playDialogContext);
                return;
            case P2PlayDialogMode::ManageLists:
                returnFromP2PlayManageLists();
                return;
            case P2PlayDialogMode::ManageListActions:
                openP2PlayManageLists(true);
                return;
            case P2PlayDialogMode::ManagePolicy:
                openP2PlayManageLists();
                return;
            case P2PlayDialogMode::TorrentDetails:
                if (p2playDetailsReturnToSearch) {
                    p2playDetailsReturnToSearch = false;
                    openP2PlaySearchDialog(p2playDialogContext, true);
                } else {
                    closeP2PlayDialog();
                }
                return;
            default:
                closeP2PlayDialog();
                return;
        }
    }

    if (p2playDialogMode == P2PlayDialogMode::TorrentDetails) {
        if (action == "torrent-cancel") {
            if (p2playDetailsReturnToSearch) {
                p2playDetailsReturnToSearch = false;
                openP2PlaySearchDialog(p2playDialogContext, true);
            } else {
                closeP2PlayDialog();
            }
        } else if (action == "torrent-add") {
            pplay::P2Play::TorrentInfo addedTorrent;
            bool added = false;
            {
                P2PlayWaitScope wait(main);
                added = pplay::P2Play::addCatalogRecord(
                    p2playDialogContext, p2playDetailsHash, timeout, &addedTorrent, &error);
            }
            if (!added) {
                const bool returnToSearch = p2playDetailsReturnToSearch;
                p2playDetailsReturnToSearch = false;
                if (returnToSearch) openP2PlaySearchDialog(p2playDialogContext, true);
                else closeP2PlayDialog();
                main->showMessage("P2Play", error, pplay::tr("OK"));
                return;
            }
            const std::string selectedHash = addedTorrent.hash.empty()
                ? p2playDetailsHash : addedTorrent.hash;
            refreshP2PlayLibrarySelect(p2playDialogContext, selectedHash);
            p2playDetailsHash.clear();
        }
        return;
    }

    if (p2playDialogMode == P2PlayDialogMode::Search) {
        if (action == "torrent-name" && direction == -1) {
            p2playSearchQuery = data;
            if (p2playDialog != nullptr) {
                p2playDialog->setInputSuggestions("torrent-name",
                    filteredP2PlaySearchHistory(p2playSearchQuery));
            }
        } else if (action == "torrent-name" || action == "search-run") {
            searchP2PlayCatalog();
        } else if (action == "search-choose-lists") {
            openP2PlayListSelection();
        } else if (action == "catalog-result") {
            showP2PlayCatalogRecord(p2playDialogContext, data);
        } else if (action == "search-close") {
            closeP2PlayDialog();
        }
        return;
    }

    if (p2playDialogMode == P2PlayDialogMode::SearchLists) {
        if (action == "search-lists-all") {
            p2playSelectedLists.clear();
            openP2PlaySearchDialog(p2playDialogContext);
        } else if (action == "search-list-toggle") {
            const auto found = std::find(p2playSelectedLists.begin(), p2playSelectedLists.end(), data);
            if (found == p2playSelectedLists.end()) p2playSelectedLists.push_back(data);
            else p2playSelectedLists.erase(found);
            rebuildP2PlayListSelection();
        } else if (action == "search-lists-manage") {
            p2playManageReturnToListSelection = true;
            openP2PlayManageLists();
        } else if (action == "search-lists-done") {
            openP2PlaySearchDialog(p2playDialogContext);
        }
        return;
    }

    if (p2playDialogMode == P2PlayDialogMode::ManageLists) {
        if (action == "manage-auto-refresh") {
            startP2PlayManageListsRefresh();
        } else if (action == "manage-refresh") {
            openP2PlayManageLists(true);
        } else if (action == "manage-list-toggle") {
            const auto found = std::find_if(p2playDialogLists.begin(), p2playDialogLists.end(),
                [&](const P2PlayDialogList &list) { return list.pubkey == data; });
            if (found == p2playDialogLists.end()) return;
            std::string operation = found->subscribed ? "unsubscribe" : "subscribe";
            if (operation == "unsubscribe" &&
                main->showMessage(pplay::tr("Unsubscribe?"),
                    pplay::tr("The server will remove this catalog and its locally downloaded data."),
                    pplay::tr("Unsubscribe"), pplay::tr("Cancel")) != MessageBox::LEFT) return;
            pplay::P2Play::ListPolicy policy;
            bool changed = false;
            {
                P2PlayWaitScope wait(main);
                changed = pplay::P2Play::changeList(p2playDialogContext, data, timeout,
                                                     operation, policy, &error);
            }
            if (!changed) {
                p2playManageListsError = error;
                rebuildP2PlayManageListsDialog(true);
                return;
            }
            p2playManageListsError.clear();
            openP2PlayManageLists(true);
        } else if (action == "manage-list-configure") {
            p2playManageKey = data;
            p2playDialogMode = P2PlayDialogMode::ManageListActions;
            rebuildP2PlayManageListActionsDialog();
        } else if (action == "manage-done") {
            returnFromP2PlayManageLists();
        }
        return;
    }

    if (p2playDialogMode == P2PlayDialogMode::ManageListActions) {
        if (action == "manage-config-refresh") {
            pplay::P2Play::ListPolicy policy;
            bool refreshed = false;
            {
                P2PlayWaitScope wait(main);
                refreshed = pplay::P2Play::changeList(p2playDialogContext, p2playManageKey,
                    timeout, "retry-list", policy, &error);
            }
            if (!refreshed) {
                p2playManageListsError = error;
                rebuildP2PlayManageListActionsDialog();
            } else {
                p2playManageListsError.clear();
                openP2PlayManageLists(true);
            }
        } else if (action == "manage-config-policy") {
            openP2PlayListPolicy(p2playManageKey);
        } else if (action == "manage-config-back") {
            openP2PlayManageLists(true);
        }
        return;
    }

    if (p2playDialogMode == P2PlayDialogMode::ManagePolicy) {
        if (action == "policy-budget-slider") {
            if (direction == 1) {
                try {
                    const double normalized = std::max(0.0, std::min(1.0, std::stod(data)));
                    const int64_t megabytes = static_cast<int64_t>(std::llround(normalized * 16384.0));
                    p2playRecordBudget = megabytes * 1024 * 1024;
                } catch (const std::exception &) {
                    // Ignore malformed commit data; the displayed slider value remains authoritative.
                }
            }
        } else if (action == "policy-all") {
            const auto found = std::find(p2playPolicyShards.begin(), p2playPolicyShards.end(), "*");
            if (found == p2playPolicyShards.end()) p2playPolicyShards = {"*"};
            else p2playPolicyShards.clear();
            rebuildP2PlayPolicyDialog();
        } else if (action == "policy-shard") {
            p2playPolicyShards.erase(std::remove(p2playPolicyShards.begin(), p2playPolicyShards.end(), "*"),
                                     p2playPolicyShards.end());
            const auto found = std::find(p2playPolicyShards.begin(), p2playPolicyShards.end(), data);
            if (found == p2playPolicyShards.end()) p2playPolicyShards.push_back(data);
            else p2playPolicyShards.erase(found);
            rebuildP2PlayPolicyDialog();
        } else if (action == "policy-save") {
            pplay::P2Play::ListPolicy policy;
            policy.recordBytes = p2playRecordBudget;
            policy.requested = p2playPolicyShards;
            bool saved = false;
            {
                P2PlayWaitScope wait(main);
                saved = pplay::P2Play::changeList(p2playDialogContext, p2playManageKey, timeout,
                            "catalog-budget", policy, &error) &&
                        pplay::P2Play::changeList(p2playDialogContext, p2playManageKey, timeout,
                            "catalog-shards", policy, &error);
            }
            if (!saved) {
                main->showMessage("P2Play", error, pplay::tr("OK"));
                return;
            }
            openP2PlayManageLists();
        } else if (action == "policy-back") {
            openP2PlayManageLists();
        }
        return;
    }

    if (p2playDialogMode == P2PlayDialogMode::SortFilter) {
        if (action == "filter-query") {
            std::string query = p2playFilterQuery;
            if (main->editText(pplay::tr("Search library"), query)) {
                p2playFilterQuery = trimP2PlayInput(std::move(query));
                rebuildP2PlaySortFilterDialog();
            }
        } else if (action == "filter-mark" || action == "filter-sort" || action == "filter-order") {
            const int step = direction == 0 ? 1 : direction;
            if (action == "filter-mark") {
                std::vector<std::string> values = {"", "none"};
                values.insert(values.end(), p2playMarks.begin(), p2playMarks.end());
                auto it = std::find(values.begin(), values.end(), p2playFilterMark);
                int index = it == values.end() ? 0 : static_cast<int>(it - values.begin());
                index = (index + step + static_cast<int>(values.size())) % static_cast<int>(values.size());
                p2playFilterMark = values[index];
            } else if (action == "filter-sort") {
                const std::vector<std::string> values = {"date", "title", "size"};
                auto it = std::find(values.begin(), values.end(), p2playFilterSort);
                int index = it == values.end() ? 0 : static_cast<int>(it - values.begin());
                index = (index + step + static_cast<int>(values.size())) % static_cast<int>(values.size());
                p2playFilterSort = values[index];
            } else {
                p2playFilterOrder = p2playFilterOrder == "asc" ? "desc" : "asc";
            }
            rebuildP2PlaySortFilterDialog();
        } else if (action == "filter-apply" || action == "filter-reset") {
            pplay::P2Play::LibraryQuery query;
            if (action == "filter-apply") {
                query.query = p2playFilterQuery;
                query.marks = p2playFilterMark;
                query.sort = p2playFilterSort;
                query.order = p2playFilterOrder;
            } else {
                query = pplay::P2Play::LibraryQuery{};
            }
            pplay::P2Play::setLibraryQuery(p2playDialogContext, query);
            const std::string root = pplay::P2Play::libraryPath(p2playDialogContext);
            closeP2PlayDialog();
            if (!root.empty() && getDir(root)) {
                clearHistory();
                setSelection(0);
            }
        } else if (action == "filter-cancel") {
            closeP2PlayDialog();
        }
    }

    if (p2playDialogMode == P2PlayDialogMode::Add) {
        if (action == "add-search") searchP2Play(p2playDialogContext);
        else if (action == "add-browse-categories") {
            const std::string target = pplay::P2Play::catalogCategoriesPath(p2playDialogContext);
            const std::string previousPath = path;
            const int previousIndex = item_index;
            closeP2PlayDialog();
            if (!target.empty() && getDir(target)) {
                if (target != previousPath) {
                    path_prev.push_back(previousPath);
                    item_index_prev.push_back(previousIndex);
                }
                setSelection(0);
            }
        } else if (action == "add-link") addP2PlayLink(p2playDialogContext);
        else if (action == "add-file") addP2PlayFile(p2playDialogContext);
        else if (action == "add-cancel") closeP2PlayDialog();
    }
}

void Filer::searchP2Play(const std::string &entryPath) {
    p2playDialogResults.clear();
    p2playSearchPerformed = false;
    openP2PlaySearchDialog(entryPath);
}

void Filer::showP2PlayRecord(const MediaFile &file) {
    const std::string hash = pplay::P2Play::searchResultHash(file.path);
    if (!hash.empty()) showP2PlayCatalogRecord(file.path, hash);
}
