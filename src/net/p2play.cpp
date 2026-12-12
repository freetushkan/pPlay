//
// P2Play MediaMesh network client. This file owns the complete P2Play API adapter.
//

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cctype>
#include <cmath>
#include <ctime>
#include <fstream>
#include <iterator>
#include <limits>
#include <map>
#include <mutex>
#include <set>
#include <sstream>
#include <thread>
#include <vector>

#include <json.hpp>

#include "io.h"
#include "i18n.h"
#include "net_http.h"
#include "p2play.h"
#include "p2play_activity.h"
#include "p2play_list_ui.h"
#include "p2play_service_help.h"
#include "p2play_metadata_wait.h"
#include "p2play_file_index.h"
#include "p2play_identifier_tag.h"
#include "p2play_marks.h"
#include "pplay_config.h"
#include "utility.h"

namespace {

    using json = nlohmann::json;

    struct Session {
        std::string user;
        std::string password;
        std::string token;
    };

    std::mutex g_mutex;
    std::map<std::string, Session> g_sessions;
    std::set<std::string> g_verifiedServers;
    std::map<std::string, std::string> g_torrents;
    std::map<std::string, std::string> g_catalogListNames;
    std::map<std::string, std::string> g_catalogListDescriptions;
    std::map<std::string, std::string> g_historyLabels;
    std::map<std::string, pplay::P2Play::LibraryQuery> g_libraryQueries;
    // Thread-safe cache, shared by the library request path and lightweight row lookups.
    pplay::P2PlayActivity::LibraryActivityCache g_activeLibraryCache;

    json noBody() {
        return json(json::value_t::discarded);
    }

    std::string cleanRoot(const std::string &root) {
        std::string value = PPLAYConfig::withoutCredentials(root);
        if (!value.empty() && value.back() != '/') {
            value += '/';
        }
        return value;
    }

    std::string rootOf(const std::string &path) {
        auto *io = pplay::Io::get();
        std::string root = io != nullptr ? io->getNetworkRoot(path) : std::string();
        if (root.empty()) {
            const size_t scheme = path.find("://");
            if (scheme == std::string::npos) {
                return {};
            }
            const size_t slash = path.find('/', scheme + 3);
            root = slash == std::string::npos ? path + "/" : path.substr(0, slash + 1);
        }
        if (root.back() != '/') {
            root += '/';
        }
        return root;
    }

    std::string relativeOf(const std::string &root, const std::string &path) {
        if (path.size() <= root.size() || path.compare(0, root.size(), root) != 0) {
            return {};
        }
        std::string relative = path.substr(root.size());
        const size_t query = relative.find_first_of("?#");
        if (query != std::string::npos) {
            relative.erase(query);
        }
        while (!relative.empty() && relative.back() == '/') {
            relative.pop_back();
        }
        return relative;
    }

    std::vector<std::string> splitPath(const std::string &path) {
        std::vector<std::string> parts;
        std::stringstream stream(path);
        std::string part;
        while (std::getline(stream, part, '/')) {
            if (!part.empty()) {
                parts.push_back(pplay::Http::unescape(part));
            }
        }
        return parts;
    }

    std::string virtualPath(const std::string &root, const std::vector<std::string> &parts) {
        std::string path = root;
        for (const auto &part : parts) {
            if (path.back() != '/') {
                path += '/';
            }
            path += pplay::Http::escape(part);
        }
        return path;
    }

    std::string accountKey(const std::string &root, const std::string &context, std::string *userOut = nullptr,
                           std::string *passwordOut = nullptr) {
        std::string user, password;
        const bool hasCredentials = pplay::Io::get() != nullptr &&
                                    pplay::Io::get()->credentialsOf(context, &user, &password);
        if (!hasCredentials) {
            user = "owner";
            password.clear();
        }
        if (userOut != nullptr) {
            *userOut = user;
        }
        if (passwordOut != nullptr) {
            *passwordOut = password;
        }
        const std::string ownerToken = pplay::Io::get() != nullptr
            ? pplay::Io::get()->ownerToken(context) : std::string();
        // Embedded networks share a loopback URL and owner name; the configured API
        // token distinguishes their authentication sessions even with equal passwords.
        return root + '\n' + user + (ownerToken.empty() ? std::string() : '\n' + ownerToken);
    }

    pplay::Http::Response sendRequest(const std::string &root, const std::string &context,
                                      const std::string &route, const std::string &method,
                                      const std::string &body, int timeout, const std::string &token,
                                      size_t maxSize = 32u * 1024u * 1024u,
                                      const std::string &contentType = "application/json") {
        std::string path = route;
        while (!path.empty() && path.front() == '/') {
            path.erase(path.begin());
        }
        pplay::Http::Request request;
        request.url = pplay::Http::normalize(root + path);
        request.method = method;
        request.body = body;
        request.timeout = std::max(1, timeout);
        request.maxSize = maxSize;
        request.context = context;
        request.useNetworkCredentials = false;
        request.headers.emplace_back("Accept: application/json");
        if (!body.empty() || method == "POST" || method == "PUT") {
            request.headers.emplace_back("Content-Type: " + contentType);
        }
        if (!token.empty()) {
            request.headers.emplace_back("Authorization: Bearer " + token);
        }
        return pplay::Http::perform(request);
    }

    bool login(const std::string &root, const std::string &context, int timeout,
               std::string *tokenOut, std::string *error) {
        std::string user, password;
        const std::string key = accountKey(root, context, &user, &password);
        {
            std::lock_guard<std::mutex> lock(g_mutex);
            auto it = g_sessions.find(key);
            if (it != g_sessions.end() && it->second.user == user && it->second.password == password &&
                !it->second.token.empty()) {
                *tokenOut = it->second.token;
                return true;
            }
        }

        json body = {{"username", user}, {"password", password}};
        const auto response = sendRequest(root, context, "/api/v1/auth/login", "POST", body.dump(), timeout, {});
        if (!response.ok()) {
            *error = "P2Play login failed: " +
                     (response.error.empty() ? "HTTP " + std::to_string(response.status) : response.error);
            return false;
        }
        const json result = json::parse(response.body, nullptr, false);
        if (!result.is_object() || !result.value("token", json()).is_string() ||
            result["token"].get<std::string>().empty()) {
            *error = "P2Play login returned no token";
            return false;
        }
        const std::string token = result["token"].get<std::string>();
        {
            std::lock_guard<std::mutex> lock(g_mutex);
            g_sessions[key] = {user, password, token};
        }
        *tokenOut = token;
        return true;
    }

    std::string cachedToken(const std::string &root, const std::string &context) {
        std::string user, password;
        const std::string key = accountKey(root, context, &user, &password);
        std::lock_guard<std::mutex> lock(g_mutex);
        auto it = g_sessions.find(key);
        return it != g_sessions.end() && it->second.user == user && it->second.password == password
                       ? it->second.token
                       : std::string();
    }

    bool verifyServer(const std::string &root, const std::string &context, int timeout, std::string *error) {
        {
            std::lock_guard<std::mutex> lock(g_mutex);
            if (g_verifiedServers.count(root) != 0) {
                return true;
            }
        }
        const auto response = sendRequest(root, context, "/api/v1/system/version", "GET", {}, timeout, {});
        if (!response.ok()) {
            *error = response.status == 404
                             ? "This server does not expose the native P2Play version endpoint"
                             : "P2Play version check failed: " +
                                       (response.error.empty() ? "HTTP " + std::to_string(response.status) : response.error);
            return false;
        }
        const json version = json::parse(response.body, nullptr, false);
        if (!version.is_object() || version.value("name", std::string()) != "P2Play" ||
            !version.value("version", json()).is_string()) {
            *error = "The endpoint did not identify a native P2Play server";
            return false;
        }
        std::lock_guard<std::mutex> lock(g_mutex);
        g_verifiedServers.insert(root);
        return true;
    }

    bool apiBody(const std::string &root, const std::string &context, const std::string &route,
                 const std::string &method, const std::string &requestBody, const std::string &contentType,
                 int timeout, json *out, std::string *error, size_t maxSize = 32u * 1024u * 1024u,
                 int *httpStatus = nullptr) {
        if (httpStatus != nullptr) *httpStatus = 0;
        if (!out || !error) return false;
        if (!verifyServer(root, context, timeout, error)) return false;
        std::string token = cachedToken(root, context);
        auto response = sendRequest(root, context, route, method, requestBody, timeout, token, maxSize, contentType);
        if (response.status == 401) {
            token.clear();
            if (!login(root, context, timeout, &token, error)) return false;
            response = sendRequest(root, context, route, method, requestBody, timeout, token, maxSize, contentType);
        }
        if (httpStatus != nullptr) *httpStatus = response.status;
        if (!response.ok()) {
            *error = "P2Play " + method + " " + route + " failed: " +
                     (response.error.empty() ? "HTTP " + std::to_string(response.status) : response.error);
            if (!response.body.empty()) {
                const json detail = json::parse(response.body, nullptr, false);
                if (detail.is_object() && detail.value("error", json()).is_string()) {
                    *error += ": " + detail["error"].get<std::string>();
                }
            }
            return false;
        }
        *out = response.body.empty() ? json::object() : json::parse(response.body, nullptr, false);
        if (out->is_discarded()) {
            *error = "P2Play returned invalid JSON for " + route;
            return false;
        }
        return true;
    }

    bool apiJson(const std::string &root, const std::string &context, const std::string &route,
                 const std::string &method, const json &body, int timeout, json *out, std::string *error,
                 int *httpStatus = nullptr) {
        const std::string requestBody = body.is_discarded() ? std::string() : body.dump();
        return apiBody(root, context, route, method, requestBody, "application/json", timeout, out, error,
                       32u * 1024u * 1024u, httpStatus);
    }

    bool arrayAt(const json &object, const char *key, const json **array) {
        auto it = object.find(key);
        if (it == object.end() || !it->is_array()) return false;
        *array = &*it;
        return true;
    }

    // Native API file routes require the original torrent's zero-based index.
    // There is deliberately no fallback to another identifier.
    int fileIndexFromApi(const json &file) {
        if (!file.is_object()) return -1;
        const auto index = file.find("index");
        if (index == file.end() || !index->is_number_integer()) return -1;
        return pplay::P2PlayFileIndex::fromApi(index->get<int>());
    }

    bool fileAddressOf(const std::string &filePath, std::string *context, std::string *root,
                        std::string *hash, int *index, std::string *error) {
        if (!context || !root || !hash || !index || !error) return false;
        *error = "";
        const std::string &original = filePath;
        const std::string networkRoot = rootOf(original);
        if (networkRoot.empty()) { *error = "P2Play file path has no network root"; return false; }
        const auto parts = splitPath(relativeOf(networkRoot, original));
        auto isIndex = [](const std::string &value) {
            return !value.empty() && value.size() <= 9 &&
                   std::all_of(value.begin(), value.end(), [](unsigned char c) { return std::isdigit(c) != 0; });
        };
        size_t hashPart = 2, indexPart = 3;
        if (parts.size() >= 7 && (parts[2] == "library" || parts[2] == "progress")) {
            hashPart = 3;
            indexPart = 4;
        } else if (parts.size() >= 6 && parts[2] == "direct") {
            hashPart = 3;
            indexPart = 4;
        }
        if (parts.size() < 6 || parts[0] != ".p2play" || parts[1] != "file" ||
            parts[hashPart].empty() || !isIndex(parts[indexPart])) {
            *error = "P2Play path is not a playable torrent file"; return false;
        }
        int parsed = 0;
        for (unsigned char c : parts[indexPart]) parsed = parsed * 10 + (c - '0');
        *context = original; *root = cleanRoot(networkRoot); *hash = parts[hashPart]; *index = parsed;
        return true;
    }

    std::string baseName(const std::string &path) {
        const size_t slash = path.find_last_of("/\\");
        return slash == std::string::npos ? path : path.substr(slash + 1);
    }

    std::string progressTime(double value) {
        const long total = static_cast<long>(std::max(0.0, value));
        const long seconds = total % 60;
        const long minutes = (total / 60) % 60;
        const long hours = total / 3600;
        const std::string mm = (minutes < 10 && hours > 0 ? "0" : "") + std::to_string(minutes);
        const std::string ss = (seconds < 10 ? "0" : "") + std::to_string(seconds);
        return hours > 0 ? std::to_string(hours) + ":" + mm + ":" + ss
                         : std::to_string(total / 60) + ":" + ss;
    }

    c2d::Io::File directory(const std::string &name, const std::string &path, uint64_t size = 0) {
        return c2d::Io::File(name, path, c2d::Io::Type::Directory, size);
    }

    bool containsList(const json &record, const std::string &pubkey) {
        const json *lists = nullptr;
        if (!arrayAt(record, "lists", &lists)) {
            return false;
        }
        return std::any_of(lists->begin(), lists->end(), [&](const json &value) {
            return value.is_string() && value.get<std::string>() == pubkey;
        });
    }

    bool searchResults(const std::string &root, const std::string &context, const std::string &query,
                       const std::string &tag, int timeout, json *records, std::string *error,
                       const std::vector<std::string> &selectedLists = {}, int limit = 500) {
        limit = std::max(1, std::min(limit, 500));
        std::string route = "/api/v1/catalog/search?limit=" + std::to_string(limit);
        if (!query.empty()) {
            route += "&q=" + pplay::Http::escape(query);
        }
        if (!tag.empty()) {
            route += "&tag=" + pplay::Http::escape(tag);
        }
        if (!selectedLists.empty()) {
            route += "&lists=";
            for (size_t i = 0; i < selectedLists.size(); ++i) {
                if (i) route += ",";
                route += selectedLists[i];
            }
        }
        json answer;
        if (!apiJson(root, context, route, "GET", noBody(), timeout, &answer, error)) {
            return false;
        }
        const json *results = nullptr;
        if (!answer.is_object() || !arrayAt(answer, "results", &results)) {
            *error = "P2Play catalog search returned no results array";
            return false;
        }
        *records = *results;
        return true;
    }

    void addRecordDirectories(const std::string &pathRoot, const json &records,
                              const std::string &listFilter, std::vector<c2d::Io::File> *files) {
        for (const auto &record : records) {
            if (!record.is_object()) continue;
            const json hashValue = record.value("hash", record.value("ih", json()));
            if (!hashValue.is_string()) continue;
            const std::string hash = pplay::P2PlayListUi::catalogRecordHash(
                record.value("hash", std::string()), record.value("ih", std::string()));
            if (hash.empty() || (!listFilter.empty() && !containsList(record, listFilter))) {
                continue;
            }
            const std::string title = record.value("title", std::string("Untitled"));
            files->push_back(directory(title, virtualPath(pathRoot, {".p2play", "result", hash})));
        }
    }

    bool listKey(const std::string &key) {
        return key.size() == 64 && std::all_of(key.begin(), key.end(), [](unsigned char c) {
            return std::isxdigit(c) != 0;
        });
    }

    std::string listNameCacheKey(const std::string &, const std::string &pubkey) {
        // A 64-digit public key is the global identity of a signed list. Keying the
        // cache by the path being browsed was fragile: Filer may call through either
        // the configured URL, its credential-free root, or an embedded alias.
        if (!listKey(pubkey)) return {};
        std::string normalized = pubkey;
        std::transform(normalized.begin(), normalized.end(), normalized.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return normalized;
    }

    void rememberListName(const std::string &contextPath, const std::string &pubkey, const std::string &name) {
        if (name.empty()) return;
        const std::string key = listNameCacheKey(contextPath, pubkey);
        if (key.empty()) return;
        std::lock_guard<std::mutex> lock(g_mutex);
        if (g_catalogListNames.find(key) == g_catalogListNames.end() && g_catalogListNames.size() >= 128) {
            g_catalogListNames.erase(g_catalogListNames.begin());
        }
        g_catalogListNames[key] = name;
    }

    std::string findListName(const std::string &contextPath, const std::string &pubkey) {
        const std::string key = listNameCacheKey(contextPath, pubkey);
        if (key.empty()) return {};
        std::lock_guard<std::mutex> lock(g_mutex);
        const auto found = g_catalogListNames.find(key);
        return found == g_catalogListNames.end() ? std::string() : found->second;
    }

    void rememberListDescription(const std::string &contextPath, const std::string &pubkey,
                                 const std::string &description) {
        const std::string key = listNameCacheKey(contextPath, pubkey);
        if (key.empty()) return;
        constexpr size_t maxDescriptionBytes = 16u * 1024u;
        std::lock_guard<std::mutex> lock(g_mutex);
        if (description.size() > maxDescriptionBytes) {
            g_catalogListDescriptions.erase(key);
            return;
        }
        if (g_catalogListDescriptions.find(key) == g_catalogListDescriptions.end() &&
            g_catalogListDescriptions.size() >= 64) {
            g_catalogListDescriptions.erase(g_catalogListDescriptions.begin());
        }
        g_catalogListDescriptions[key] = description;
    }

    bool hasListDescription(const std::string &contextPath, const std::string &pubkey) {
        const std::string key = listNameCacheKey(contextPath, pubkey);
        if (key.empty()) return false;
        std::lock_guard<std::mutex> lock(g_mutex);
        return g_catalogListDescriptions.find(key) != g_catalogListDescriptions.end();
    }

    std::string findListDescription(const std::string &contextPath, const std::string &pubkey) {
        const std::string key = listNameCacheKey(contextPath, pubkey);
        if (key.empty()) return {};
        std::lock_guard<std::mutex> lock(g_mutex);
        const auto found = g_catalogListDescriptions.find(key);
        return found == g_catalogListDescriptions.end() ? std::string() : found->second;
    }

    bool rememberListNameFromDiscovery(const std::string &root, const std::string &contextPath,
                                        const std::string &pubkey, int timeout) {
        if (!listKey(pubkey)) return false;
        json answer;
        std::string error;
        if (!apiJson(root, contextPath, "/api/v1/lists/discover", "GET",
                     noBody(), timeout, &answer, &error) || !answer.is_object()) return false;
        const json lists = answer.value("lists", json::array());
        if (!lists.is_array()) return false;
        std::string wanted = pubkey;
        std::transform(wanted.begin(), wanted.end(), wanted.begin(),
                       [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
        for (const auto &item : lists) {
            if (!item.is_object() || !item.value("pubkey", json()).is_string()) continue;
            std::string candidate = item["pubkey"].get<std::string>();
            std::transform(candidate.begin(), candidate.end(), candidate.begin(),
                           [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
            if (candidate != wanted) continue;

            const json nameValue = item.value("name", json());
            const bool hasName = nameValue.is_string() && !nameValue.get<std::string>().empty();
            if (hasName) rememberListName(contextPath, pubkey, nameValue.get<std::string>());
            const json descriptionValue = item.value("description", json());
            if (descriptionValue.is_string() && !descriptionValue.get<std::string>().empty()) {
                rememberListDescription(contextPath, pubkey, descriptionValue.get<std::string>());
            }
            return hasName;
        }
        return false;
    }

    int catalogFileCount(const json &record) {
        const auto count = record.find("files");
        if (count == record.end() || !count->is_number_integer()) return 0;
        if (count->is_number_unsigned()) {
            const auto value = count->get<uint64_t>();
            return value <= std::numeric_limits<int>::max() ? static_cast<int>(value) : 0;
        }
        const auto value = count->get<int64_t>();
        return value > 0 && value <= std::numeric_limits<int>::max() ? static_cast<int>(value) : 0;
    }

    using ListNames = std::map<std::string, std::string>;

    std::string catalogProvenance(const json &record, const ListNames &names = {},
                                  const std::vector<std::string> &scope = {}) {
        struct Source { std::string name, shard; };
        std::map<std::string, Source> sources;
        const json *items = nullptr;
        if (arrayAt(record, "lists", &items)) {
            for (const auto &key : *items) {
                if (!key.is_string()) continue;
                const auto id = key.get<std::string>();
                if (listKey(id)) sources.try_emplace(id);
            }
        }
        // Record details already return source cards. A core can also include these
        // in search, with an optional raw shard ID on each card.
        if (arrayAt(record, "sources", &items)) {
            for (const auto &item : *items) {
                if (!item.is_object() || !item.value("pubkey", json()).is_string()) continue;
                const auto id = item["pubkey"].get<std::string>();
                if (!listKey(id)) continue;
                auto &source = sources[id];
                if (item.value("name", json()).is_string()) source.name = item["name"].get<std::string>();
                if (item.value("shard", json()).is_string()) source.shard = item["shard"].get<std::string>();
            }
        }
        // The legacy top-level shard is ambiguous for a merged hit, even if the
        // UI filters that hit down to a single source afterward.
        if (sources.size() == 1 && sources.begin()->second.shard.empty() &&
            record.value("shard", json()).is_string()) {
            sources.begin()->second.shard = record["shard"].get<std::string>();
        }
        std::string label;
        for (const auto &[id, source] : sources) {
            if (!scope.empty() && std::find(scope.begin(), scope.end(), id) == scope.end()) continue;
            if (!label.empty()) label += "; ";
            const auto name = names.find(id);
            label += !source.name.empty() ? source.name :
                     name != names.end() && !name->second.empty() ? name->second : id.substr(0, 12);
            if (!source.shard.empty()) label += " / " + pplay::P2Play::shardLabel(source.shard);
        }
        return label;
    }

    bool previewVideoFile(const std::string &path) {
        const size_t dot = path.find_last_of('.');
        if (dot == std::string::npos) return false;
        std::string ext = path.substr(dot + 1);
        std::transform(ext.begin(), ext.end(), ext.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return ext == "mkv" || ext == "mp4" || ext == "m4v" || ext == "avi" ||
               ext == "mov" || ext == "ts" || ext == "mts" || ext == "m2ts" ||
               ext == "webm" || ext == "mpg" || ext == "mpeg" || ext == "wmv" ||
               ext == "flv" || ext == "ogv" || ext == "3gp" || ext == "mxf" ||
               ext == "m2v" || ext == "vob" || ext == "asf" || ext == "rmvb" ||
               ext == "f4v" || ext == "divx" || ext == "y4m";
    }

    bool previewAudioFile(const std::string &path) {
        const size_t dot = path.find_last_of('.');
        if (dot == std::string::npos) return false;
        std::string ext = path.substr(dot + 1);
        std::transform(ext.begin(), ext.end(), ext.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return ext == "mp3" || ext == "mp2" || ext == "mpa" || ext == "aac" ||
               ext == "adts" || ext == "m4a" || ext == "m4b" || ext == "m4p" ||
               ext == "flac" || ext == "ogg" || ext == "oga" || ext == "opus" ||
               ext == "wav" || ext == "wave" || ext == "wma" || ext == "ape" ||
               ext == "mpc" || ext == "tak" || ext == "tta" || ext == "wv" ||
               ext == "alac" || ext == "amr" || ext == "ac3" || ext == "eac3" ||
               ext == "dts" || ext == "aif" || ext == "aiff" || ext == "caf" ||
               ext == "au" || ext == "ra" || ext == "rm" || ext == "spx" || ext == "mka";
    }

    const pplay::P2Play::TorrentFile *previewMediaFile(
            const std::vector<pplay::P2Play::TorrentFile> &files) {
        const pplay::P2Play::TorrentFile *video = nullptr;
        const pplay::P2Play::TorrentFile *audio = nullptr;
        for (const auto &file : files) {
            if (file.size <= 0) continue;
            if (previewVideoFile(file.path)) {
                if (video == nullptr || file.size > video->size ||
                    (file.size == video->size && file.index < video->index)) video = &file;
            } else if (previewAudioFile(file.path)) {
                if (audio == nullptr || file.size > audio->size ||
                    (file.size == audio->size && file.index < audio->index)) audio = &file;
            }
        }
        return video != nullptr ? video : audio;
    }

    std::string previewMediaSummary(const json &media) {
        if (!media.is_object() || !media.value("known", false)) return {};
        std::ostringstream summary;
        bool hasPart = false;
        auto append = [&](const std::string &part) {
            if (part.empty()) return;
            if (hasPart) summary << " / ";
            summary << part;
            hasPart = true;
        };
        append(media.value("format", std::string()));
        const int64_t duration = media.value("duration", int64_t(0));
        if (duration > 0) append(progressTime(static_cast<double>(duration)));
        const json videos = media.value("videos", json::array());
        if (videos.is_array()) {
            for (const auto &track : videos) {
                if (!track.is_object() || track.value("albumart", false)) continue;
                const int width = track.value("width", 0);
                const int height = track.value("height", 0);
                std::ostringstream video;
                if (width > 0 && height > 0) video << width << "x" << height;
                const std::string codec = track.value("codec", std::string());
                if (!codec.empty()) {
                    if (!video.str().empty()) video << " ";
                    video << codec;
                }
                append(video.str());
                break;
            }
        }
        const json audios = media.value("audios", json::array());
        if (audios.is_array()) {
            for (const auto &track : audios) {
                if (!track.is_object()) continue;
                std::ostringstream audio;
                const std::string codec = track.value("codec", std::string());
                if (!codec.empty()) audio << codec;
                const int channels = track.value("channels", 0);
                if (channels > 0) {
                    if (!audio.str().empty()) audio << " ";
                    audio << channels << "ch";
                }
                append(audio.str());
                break;
            }
        }
        return summary.str();
    }

    void loadPreviewFileMedia(const std::string &root, const std::string &context, int timeout,
                              pplay::P2Play::TorrentInfo *torrent) {
        if (torrent == nullptr) return;
        const auto *selected = previewMediaFile(torrent->files);
        if (selected == nullptr || selected->index < 0) return;
        torrent->previewFileIndex = selected->index;
        torrent->previewFileName = selected->path;
        const std::string route = "/api/v1/torrents/" + pplay::Http::escape(torrent->hash) +
                                  "/files/" + std::to_string(selected->index) + "/metadata";
        json response;
        std::string ignoredError;
        // The metadata GET is server-owned: a cache miss runs ffprobe/cover extraction
        // inside P2Play and returns the cached file summary to this transient preview.
        if (!apiJson(root, context, route, "GET", noBody(), std::max(timeout, 100),
                     &response, &ignoredError)) return;
        const json media = response.value("media", json::object());
        torrent->previewHasCover = response.value("cover", false);
        torrent->previewMediaSummary = previewMediaSummary(media);
    }

    bool parseTorrentInfo(const json &status, pplay::P2Play::TorrentInfo *out) {
        if (!out || !status.is_object()) return false;
        json stats = status.value("file_stats", json::array());
        if (!stats.is_array() || stats.empty()) stats = status.value("files", json::array());
        if (!stats.is_array() || stats.empty()) return false;
        pplay::P2Play::TorrentInfo info;
        info.hash = status.value("hash", std::string());
        info.title = status.value("title", std::string());
        info.size = status.value("size", status.value("torrent_size", int64_t(0)));
        int64_t measuredSize = 0;
        for (const auto &file : stats) {
            if (!file.is_object() || !file.value("path", json()).is_string()) continue;
            const int index = fileIndexFromApi(file);
            if (index < 0) continue;
            pplay::P2Play::TorrentFile item;
            item.index = index;
            item.path = file["path"].get<std::string>();
            item.size = file.value("length", int64_t(0));
            measuredSize += std::max<int64_t>(0, item.size);
            info.files.push_back(std::move(item));
        }
        if (info.size <= 0) info.size = measuredSize;
        if (info.hash.empty() || info.files.empty()) return false;
        *out = std::move(info);
        return true;
    }

    bool addTorrent(const std::string &root, const std::string &context, const std::string &link,
                    const std::string &title, const std::string &poster, const std::string &marks,
                    const std::vector<std::string> &tags, bool save, int timeout,
                    pplay::P2Play::TorrentInfo *torrent, std::string *error) {
        if (link.empty() || !torrent || !error) return false;
        json added;
        std::string hash;
        if (save) {
            // The new native route always adds the torrent to this user's library.
            // Poster remains a catalog-media concern and is not part of this API contract.
            json body = {{"link", link}, {"title", title}, {"marks", pplay::P2PlayMarks::toJsonArray<json>(marks)}, {"tags", tags}};
            if (!apiJson(root, context, "/api/v1/torrents", "POST", body, timeout, &added, error)) return false;
            const json torrentCard = added.value("torrent", json::object());
            hash = torrentCard.value("hash", std::string());
        } else {
            // Preview torrents are held in memory and scoped to this user; they are not
            // written to the persistent library.
            json body = {{"link", link}, {"title", title}, {"poster", poster}, {"marks", pplay::P2PlayMarks::toJsonArray<json>(marks)}, {"tags", tags}};
            if (!apiJson(root, context, "/api/v1/torrents/preview", "POST", body, timeout, &added, error)) return false;
            const json torrentCard = added.value("torrent", json::object());
            hash = torrentCard.value("hash", std::string());
        }
        if (hash.empty()) { *error = "P2Play did not return a torrent hash after adding the link"; return false; }
        if (save) {
            // Adding a magnet/info-hash is asynchronous on the server: DHT/trackers
            // may discover the first metadata peer well after POST /torrents returns.
            // Use the server's bounded /files?wait= endpoint and retry its 504 response;
            // a single immediate GET of the library card races metadata_received.
            const std::string route = "/api/v1/torrents/" + pplay::Http::escape(hash) + "/files";
            auto fetchMetadata = [&](int requestTimeout, int serverWait, int *httpStatus,
                                     std::string *fetchError) {
                json response;
                const std::string waitRoute = route + "?wait=" + std::to_string(serverWait);
                if (!apiJson(root, context, waitRoute, "GET", noBody(), requestTimeout,
                             &response, fetchError, httpStatus)) return false;
                if (parseTorrentInfo(response, torrent)) return true;
                *fetchError = "P2Play returned a file list without usable torrent metadata";
                return false;
            };
            return pplay::P2PlayMetadataWait::waitForMetadata(fetchMetadata, timeout, error);
        }

        // Preview is a server-owned, expiring grant. Fetch the selected torrent's
        // file list once with a bounded wait; the client never performs cleanup.
        const int waitSeconds = std::max(0, std::min(15, timeout - 1));
        json filesResponse;
        const std::string filesRoute = "/api/v1/torrents/" + pplay::Http::escape(hash) +
                                       "/files?wait=" + std::to_string(waitSeconds);
        if (!apiJson(root, context, filesRoute, "GET", noBody(), timeout, &filesResponse, error)) return false;
        if (!parseTorrentInfo(filesResponse, torrent)) {
            *error = "P2Play torrent metadata is not ready yet";
            return false;
        }
        // Probe at most one playable file: largest video, or largest audio for audio-only torrents.
        // The actual ffprobe/cover extraction remains exclusively on the P2Play server.
        loadPreviewFileMedia(root, context, timeout, torrent);
        return true;
    }

    bool getCatalogRecord(const std::string &root, const std::string &context, const std::string &hash,
                          int timeout, json *record, std::string *error) {
        return apiJson(root, context, "/api/v1/catalog/" + pplay::Http::escape(hash),
                       "GET", noBody(), timeout, record, error);
    }

    bool getCatalogMedia(const std::string &root, const std::string &context, const std::string &hash,
                         const std::string &kind, int timeout, std::string *bytes, std::string *error) {
        if (bytes == nullptr || error == nullptr || (kind != "description" && kind != "poster")) {
            if (error) *error = "invalid catalog media request";
            return false;
        }
        const size_t maxSize = kind == "description" ? (64u << 10) : (2u << 20);
        const std::string route = "/api/v1/catalog/" + pplay::Http::escape(hash) + "/" + kind;
        std::string token = cachedToken(root, context);
        for (int attempt = 0; attempt < 4; ++attempt) {
            auto response = sendRequest(root, context, route, "GET", {}, timeout, token, maxSize);
            if (response.status == 401) {
                token.clear();
                if (!login(root, context, timeout, &token, error)) return false;
                response = sendRequest(root, context, route, "GET", {}, timeout, token, maxSize);
            }
            if (response.status == 503 && attempt < 3) {
                // The daemon queues the lazy media-pack request and advertises Retry-After: 2.
                std::this_thread::sleep_for(std::chrono::seconds(2));
                continue;
            }
            if (!response.ok()) {
                *error = response.status == 404 ? "catalog media is not published"
                                                : "catalog " + kind + " request failed (HTTP " +
                                                      std::to_string(response.status) + ")";
                if (!response.error.empty()) *error += ": " + response.error;
                return false;
            }
            if (response.body.empty()) {
                *error = "catalog " + kind + " is empty";
                return false;
            }
            *bytes = std::move(response.body);
            return true;
        }
        *error = "catalog " + kind + " is still being fetched by the daemon";
        return false;
    }

    std::string recordLink(const json &record) {
        std::string link = record.value("torrs", std::string());
        if (!link.empty()) return link;
        const std::string hash = record.value("hash", std::string());
        if (hash.size() == 40) link = "magnet:?xt=urn:btih:" + hash;
        else if (hash.size() == 64) link = "magnet:?xt=urn:btmh:1220" + hash;
        const json trackers = record.value("trackers", json::array());
        if (trackers.is_array()) for (const auto &tracker : trackers) {
            if (tracker.is_string()) {
                link += (link.find('?') == std::string::npos ? "?" : "&") +
                        std::string("tr=") + pplay::Http::escape(tracker.get<std::string>());
            }
        }
        return link;
    }

    std::vector<std::string> pathParts(const std::string &path) {
        const std::string context = rootOf(path);
        return context.empty() ? std::vector<std::string>() : splitPath(relativeOf(context, path));
    }

    std::string streamToken(const std::string &root, const std::string &context, int timeout) {
        std::string token = cachedToken(root, context);
        if (!token.empty()) {
            return token;
        }
        std::string failure;
        if (!login(root, context, timeout, &token, &failure)) {
            return {};
        }
        return token;
    }

} // namespace

namespace pplay::P2Play {

    std::string shardLabel(const std::string &id) {
        static const std::map<std::string, const char *> labels = {
            {"default", "Default shard"}, {"movies", "Movies"}, {"series", "TV series"},
            {"movies-uhd", "UHD movies"}, {"anime", "Anime"}, {"cartoons", "Cartoons"}, {"documentaries", "Documentaries"},
            {"tv", "TV shows"}, {"video", "Video"}, {"other", "Other"},
            {"music-lossless", "Lossless music"}, {"music-lossy", "Lossy music"},
            {"music-other", "Other music"}, {"music", "Music"},
        };
        const auto label = labels.find(id);
        return label == labels.end() ? id : pplay::tr(label->second);
    }

    DetailsDirectoryType::Kind directoryDetails(const std::string &path) {
        auto *io = pplay::Io::get();
        if (io == nullptr || io->getDeviceType(path) != pplay::Io::DeviceType::P2Play) {
            return DetailsDirectoryType::Kind::Unrelated;
        }
        const std::string context = rootOf(path);
        if (context.empty()) return DetailsDirectoryType::Kind::Service;
        return DetailsDirectoryType::p2playDirectory(splitPath(relativeOf(context, path)));
    }

    std::string directoryForRestore(const std::string &path) {
        const std::string root = rootOf(path);
        if (root.empty()) return {};
        const auto parts = splitPath(relativeOf(root, path));
        if (pplay::P2PlayListUi::isP2PlayRootSentinel(parts)) return root;
        if (parts[0] != ".p2play") return root;
        if (parts.size() < 2) return root;
        if (parts[1] == "file") {
            const std::string folder = libraryDirectoryForFile(path);
            return folder.empty() ? parentDirectory(path) : folder;
        }
        if (parts[1] == "action") {
            const std::string parent = parentDirectory(path);
            return parent.empty() ? root : parent;
        }
        return pplay::P2PlayListUi::isP2PlayVirtualDirectory(parts) ? path : root;
    }

    std::string directoryIcon(const std::string &path) {
        auto *io = pplay::Io::get();
        if (io == nullptr || io->getDeviceType(path) != pplay::Io::DeviceType::P2Play) return {};
        const std::string root = rootOf(path);
        if (root.empty()) return {};
        return pplay::P2PlayListUi::directoryIcon(splitPath(relativeOf(root, path)));
    }

    bool isServiceEntry(const std::string &path) {
        return P2PlayServiceHelp::isServiceEntry(pathParts(path));
    }

    std::string serviceEntryHelp(const std::string &path) {
        const char *key = P2PlayServiceHelp::translationKey(pathParts(path));
        return key != nullptr ? pplay::tr(key) : std::string();
    }

    bool keepsDirectoryOrder(const std::string &path) {
        const auto p = pathParts(path);
        return p.empty() || (p.size() == 2 && p[0] == ".p2play" &&
            (p[1] == "add" || p[1] == "catalogs"));
    }

    std::string parentDirectory(const std::string &path) {
        const auto root = rootOf(path);
        auto p = pathParts(path);
        if (root.empty() || p.empty() || p[0] != ".p2play") return {};
        if (p.size() == 1) return root;
        const auto section = p[1];
        auto target = [&](const std::string &page) { return virtualPath(root, {".p2play", page}); };
        if (section == "library") {
            if (p.size() == 2) return root;
            if (p.size() <= 4 || p[2].rfind("q-", 0) == 0) return target("library");
            p.pop_back();
            return virtualPath(root, p);
        }
        if (section == "file") return libraryDirectoryForFile(path);
        if (section == "discover" && p.size() > 2) return target("discover");
        if (section == "discover" || section == "lists" || section == "tags") return target("catalogs");
        if (section == "disabled") return target("lists");
        if (section == "list") {
            return p.size() > 3 ? virtualPath(root, {".p2play", "list", p[2]}) : target("lists");
        }
        if (section == "search" && p.size() > 2) return target("tags");
        if (section == "results" && p.size() == 4 && listKey(p[3])) return catalogPath(path, p[3]);
        if (section == "direct") return target("library");
        if (section == "action" && p.size() >= 3 && (p[2] == "add-file" || p[2] == "add-link")) return target("add");
        return root;
    }

    std::string removeTorrentAction(const std::string &path) {
        // Management belongs to the Details panel of the torrent root only.
        const auto p = pathParts(path);
        if (p.size() != 4 || p[0] != ".p2play" || p[1] != "library" ||
            !pplay::P2PlayListUi::isTorrentHash(p[2])) return {};
        return virtualPath(rootOf(path), {".p2play", "action", "remove", p[2]});
    }

    bool isSearchPromptPath(const std::string &path) {
        const auto p = pathParts(path);
        return p.size() == 2 && p[0] == ".p2play" && p[1] == "search";
    }
    bool isSearchResultsPath(const std::string &path) {
        const auto p = pathParts(path);
        return (p.size() == 3 || p.size() == 4) && p[0] == ".p2play" && p[1] == "results";
    }
    bool isTagBrowsePath(const std::string &path) {
        return pplay::P2PlayListUi::isTagBrowsePath(pathParts(path));
    }
    bool isTorrentBrowsePath(const std::string &path) {
        return pplay::P2PlayListUi::isTorrentBrowsePath(pathParts(path));
    }
    bool isHistoryPath(const std::string &path) {
        const auto p = pathParts(path);
        return pplay::P2PlayActivity::isHistoryRoot(p);
    }
    std::string historyLabel(const std::string &path) {
        std::lock_guard<std::mutex> lock(g_mutex);
        const auto it = g_historyLabels.find(path);
        return it == g_historyLabels.end() ? std::string() : it->second;
    }
    bool isSearchResultPath(const std::string &path) {
        const auto p = pathParts(path);
        return p.size() == 3 && p[0] == ".p2play" && p[1] == "result";
    }
    std::string searchResultsPath(const std::string &contextPath, const std::string &query,
                                  const std::vector<std::string> &selectedLists) {
        const auto root = rootOf(contextPath);
        if (root.empty() || query.empty()) return {};
        std::vector<std::string> parts = {".p2play", "results", query};
        std::set<std::string> unique;
        for (const auto &key : selectedLists) {
            if (key.size() == 64 && std::all_of(key.begin(), key.end(), [](unsigned char c) {
                    return std::isxdigit(c) != 0;
                })) unique.insert(key);
        }
        if (!unique.empty()) {
            std::string filter;
            for (const auto &key : unique) {
                if (!filter.empty()) filter += ',';
                filter += key;
            }
            parts.push_back(filter);
        }
        return virtualPath(root, parts);
    }

    std::string libraryPath(const std::string &contextPath, const LibraryQuery &query) {
        const std::string root = rootOf(contextPath);
        if (root.empty()) return {};
        if (query.query.empty() && query.marks.empty() &&
            (query.sort.empty() || query.sort == "date") &&
            (query.order.empty() || query.order == "desc")) {
            return root;
        }
        const std::vector<std::string> parts = {
            ".p2play", "library", "q-" + query.query,
            query.marks.empty() ? "all" : "mark-" + query.marks,
            query.sort.empty() ? "date" : query.sort,
            query.order.empty() ? "desc" : query.order
        };
        return virtualPath(root, parts);
    }

    void setLibraryQuery(const std::string &contextPath, const LibraryQuery &query) {
        const std::string root = rootOf(contextPath);
        if (root.empty()) return;
        LibraryQuery saved = query;
        saved.offset = 0;
        saved.limit = 1000;
        if (saved.sort.empty()) saved.sort = "date";
        if (saved.order.empty()) saved.order = "desc";
        std::lock_guard<std::mutex> lock(g_mutex);
        g_libraryQueries[cleanRoot(root)] = std::move(saved);
    }

    LibraryQuery getLibraryQuery(const std::string &contextPath) {
        const std::string root = rootOf(contextPath);
        if (root.empty()) return {};
        std::lock_guard<std::mutex> lock(g_mutex);
        const auto it = g_libraryQueries.find(cleanRoot(root));
        return it == g_libraryQueries.end() ? LibraryQuery{} : it->second;
    }

    void clearLibraryQuery(const std::string &contextPath) {
        const std::string root = rootOf(contextPath);
        if (root.empty()) return;
        std::lock_guard<std::mutex> lock(g_mutex);
        g_libraryQueries.erase(cleanRoot(root));
    }

    bool libraryAction(const std::string &path, std::string *action, std::string *hash) {
        if (!action) return false;
        const auto parts = pathParts(path);
        if (parts.size() < 3 || parts[0] != ".p2play" || parts[1] != "action") return false;
        *action = parts[2];
        if (hash) *hash = parts.size() >= 4 ? parts[3] : std::string();
        return true;
    }

    std::string discoverPath(const std::string &contextPath, const std::string &query) {
        const auto root = rootOf(contextPath);
        if (root.empty()) return {};
        return query.empty() ? virtualPath(root, {".p2play", "discover"})
                             : virtualPath(root, {".p2play", "discover", query});
    }

    std::string catalogCategoriesPath(const std::string &contextPath) {
        const auto root = rootOf(contextPath);
        if (root.empty()) return {};
        return virtualPath(root, {".p2play", "tags"});
    }

    std::string catalogPath(const std::string &contextPath, const std::string &key) {
        const auto root = rootOf(contextPath);
        if (root.empty() || !listKey(key)) return {};
        std::string normalized = key;
        std::transform(normalized.begin(), normalized.end(), normalized.begin(),
                       [](unsigned char c) { return std::tolower(c); });
        return virtualPath(root, {".p2play", "list", normalized});
    }

    bool getListPolicy(const std::string &contextPath, const std::string &key, int timeout,
                       ListPolicy *policy, std::string *error) {
        const auto context = rootOf(contextPath);
        if (context.empty() || !listKey(key)) { *error = "Invalid list key or network"; return false; }
        json answer;
        if (!apiJson(cleanRoot(context), context, "/api/v1/lists/" + key + "/policy", "GET",
                     noBody(), timeout, &answer, error)) return false;
        const auto settings = answer.is_object() ? answer.value("policy", json()) : json();
        const json *files = nullptr;
        if (!settings.is_object() || !settings.value("record_bytes", json()).is_number_integer() ||
            !settings.value("shards", json()).is_array() || !arrayAt(answer, "files", &files)) {
            *error = "Invalid P2Play list policy response";
            return false;
        }
        *policy = ListPolicy{};
        policy->recordBytes = settings["record_bytes"].get<int64_t>();
        for (const auto &name : settings["shards"]) if (name.is_string()) policy->requested.push_back(name.get<std::string>());
        std::map<std::string, ShardInfo> byName;
        for (const auto &file : *files) {
            if (!file.is_object() || file.value("kind", json()) != "records" ||
                !file.value("shard", json()).is_string() || !file.value("bytes", json()).is_number_integer() ||
                !file.value("selected", json()).is_boolean() || !file.value("present", json()).is_boolean()) continue;
            auto &shard = byName[file["shard"].get<std::string>()];
            shard.name = file["shard"].get<std::string>();
            const auto bytes = file["bytes"].get<int64_t>();
            if (bytes < 0 || bytes > INT64_MAX - shard.bytes) continue;
            shard.bytes += bytes;
            if (file["present"].get<bool>()) shard.presentBytes += bytes;
            else shard.present = false;
            shard.selected = shard.selected && file["selected"].get<bool>();
        }
        for (const auto &entry : byName) policy->shards.push_back(entry.second);
        return true;
    }

    bool changeList(const std::string &contextPath, const std::string &key, int timeout,
                    const std::string &action, const ListPolicy &policy, std::string *error) {
        const auto context = rootOf(contextPath);
        if (context.empty() || !listKey(key)) { *error = "Invalid list key or network"; return false; }
        const auto root = cleanRoot(context);
        const auto route = "/api/v1/lists/" + key;
        json answer;
        if (action == "unsubscribe") return apiJson(root, context, route, "DELETE", noBody(), timeout, &answer, error);
        if (action == "retry-list") return apiJson(root, context, route, "POST", json::object(), timeout, &answer, error);
        if (action == "subscribe") {
            if (!apiJson(root, context, route + "/policy", "POST", {{"shards", policy.requested}},
                         timeout, &answer, error)) return false;
            return apiJson(root, context, route, "POST", json::object(), timeout, &answer, error);
        }
        if (action == "catalog-budget") return apiJson(root, context, route + "/policy", "POST",
            {{"record_bytes", policy.recordBytes}}, timeout, &answer, error);
        if (action == "catalog-shards") return apiJson(root, context, route + "/policy", "POST",
            {{"shards", policy.requested}}, timeout, &answer, error);
        *error = "Unknown list action";
        return false;
    }

    bool getCatalogLists(const std::string &contextPath, int timeout,
                         std::vector<CatalogList> *lists, std::string *error) {
        if (lists == nullptr || error == nullptr) return false;
        lists->clear();
        const std::string context = rootOf(contextPath);
        if (context.empty()) {
            *error = "P2Play network path is invalid";
            return false;
        }
        json answer;
        if (!apiJson(cleanRoot(context), context, "/api/v1/lists", "GET", noBody(), timeout, &answer, error)) return false;
        const json *items = nullptr;
        if (!answer.is_object() || !arrayAt(answer, "lists", &items)) {
            *error = "P2Play list response has no lists array";
            return false;
        }
        for (const auto &item : *items) {
            if (!item.is_object() || !item.value("pubkey", json()).is_string()) continue;
            CatalogList list;
            list.pubkey = item["pubkey"].get<std::string>();
            if (list.pubkey.size() != 64 ||
                !std::all_of(list.pubkey.begin(), list.pubkey.end(), [](unsigned char c) {
                    return std::isxdigit(c) != 0;
                })) continue;
            const auto name = item.find("name");
            const bool hasListName = name != item.end() && name->is_string() &&
                                     !name->get<std::string>().empty();
            list.name = hasListName ? name->get<std::string>() : list.pubkey.substr(0, 12);
            // The shortened public key is only a display fallback, never a cached name.
            if (hasListName) rememberListName(context, list.pubkey, list.name);
            if (item.value("description", json()).is_string()) list.description = item["description"].get<std::string>();
            rememberListDescription(context, list.pubkey, list.description);
            list.meta = item.value("type", json()) == "meta";
            if (list.meta) {
                const json children = item.value("items", json::array());
                if (children.is_array()) for (const auto &child : children) {
                    if (!child.is_object()) continue;
                    const json enabled = child.value("enabled", json(true));
                    if (!enabled.is_boolean() || !enabled.get<bool>() ||
                        !child.value("pubkey", json()).is_string()) continue;
                    const std::string key = child["pubkey"].get<std::string>();
                    if (key.size() == 64 && std::all_of(key.begin(), key.end(), [](unsigned char c) {
                            return std::isxdigit(c) != 0;
                        })) list.includes.push_back(key);
                }
            } else {
                list.includes.push_back(list.pubkey);
            }
            lists->push_back(std::move(list));
        }
        std::stable_sort(lists->begin(), lists->end(), [](const CatalogList &a, const CatalogList &b) {
            if (a.meta != b.meta) return !a.meta;
            return a.name < b.name;
        });
        return true;
    }
    bool getDiscoveredCatalogLists(const std::string &contextPath, int timeout,
                                   std::vector<DiscoveredCatalogList> *lists, std::string *error) {
        if (lists == nullptr || error == nullptr) return false;
        lists->clear();
        error->clear();
        const std::string context = rootOf(contextPath);
        if (context.empty()) {
            *error = "P2Play network path is invalid";
            return false;
        }

        // Preserve subscribed inventory even if public discovery temporarily omits it.
        std::vector<CatalogList> subscribed;
        if (!getCatalogLists(contextPath, timeout, &subscribed, error)) return false;
        std::map<std::string, DiscoveredCatalogList> byKey;
        for (auto &entry : subscribed) {
            DiscoveredCatalogList item;
            item.list = std::move(entry);
            item.subscribed = true;
            byKey[item.list.pubkey] = std::move(item);
        }

        json answer;
        if (!apiJson(cleanRoot(context), context, "/api/v1/lists/discover", "GET",
                     noBody(), timeout, &answer, error)) return false;
        const json *items = nullptr;
        if (!answer.is_object() || !arrayAt(answer, "lists", &items)) {
            *error = "P2Play discovery response has no lists array";
            return false;
        }
        for (const auto &value : *items) {
            if (!value.is_object() || !value.value("pubkey", json()).is_string()) continue;
            const std::string key = value["pubkey"].get<std::string>();
            if (!listKey(key)) continue;
            auto &item = byKey[key];
            item.list.pubkey = key;
            const auto name = value.value("name", json());
            if (name.is_string() && !name.get<std::string>().empty()) {
                item.list.name = name.get<std::string>();
                rememberListName(context, key, item.list.name);
            } else if (item.list.name.empty()) {
                item.list.name = key.substr(0, 12);
            }
            const auto description = value.value("description", json());
            if (description.is_string()) item.list.description = description.get<std::string>();
            const auto holders = value.value("holders", json(0));
            if (holders.is_number_integer()) {
                const int64_t count = holders.get<int64_t>();
                item.holders = static_cast<int>(std::max<int64_t>(0, std::min<int64_t>(
                    count, std::numeric_limits<int>::max())));
            } else if (holders.is_array()) {
                item.holders = static_cast<int>(std::min<size_t>(
                    holders.size(), static_cast<size_t>(std::numeric_limits<int>::max())));
            }
            const auto isSubscribed = value.value("subscribed", json(item.subscribed));
            if (isSubscribed.is_boolean() && isSubscribed.get<bool>()) item.subscribed = true;
            item.list.meta = value.value("type", json()) == "meta";
        }
        for (auto &entry : byKey) lists->push_back(std::move(entry.second));
        std::stable_sort(lists->begin(), lists->end(), [](const DiscoveredCatalogList &a,
                                                          const DiscoveredCatalogList &b) {
            if (a.subscribed != b.subscribed) return a.subscribed > b.subscribed;
            if (a.list.meta != b.list.meta) return !a.list.meta;
            return a.list.name < b.list.name;
        });
        return true;
    }

    bool getCatalogListStatus(const std::string &contextPath, const std::string &key, int timeout,
                              std::string *status, std::string *error) {
        if (status == nullptr || error == nullptr) return false;
        status->clear();
        error->clear();
        const std::string context = rootOf(contextPath);
        if (context.empty() || !listKey(key)) {
            *error = "Invalid list key or network";
            return false;
        }
        json answer;
        if (!apiJson(cleanRoot(context), context, "/api/v1/lists/" + key + "/status",
                     "GET", noBody(), timeout, &answer, error)) return false;
        if (!answer.is_object()) {
            *error = "P2Play list status response is invalid";
            return false;
        }
        for (const char *field : {"status", "state", "phase", "message", "error"}) {
            const auto value = answer.find(field);
            if (value != answer.end() && value->is_string() && !value->get<std::string>().empty()) {
                *status = value->get<std::string>();
                return true;
            }
        }
        *status = "Status available";
        return true;
    }

    bool searchCatalogRecords(const std::string &contextPath, const std::string &query,
                              const std::vector<std::string> &selectedLists, int timeout,
                              std::vector<CatalogSearchResult> *records, std::string *error, int limit) {
        if (records == nullptr || error == nullptr) return false;
        records->clear();
        error->clear();
        const std::string context = rootOf(contextPath);
        if (context.empty()) {
            *error = "P2Play network path is invalid";
            return false;
        }
        json values;
        if (!searchResults(cleanRoot(context), context, query, "", timeout,
                           &values, error, selectedLists, limit)) return false;
        for (const auto &value : values) {
            if (!value.is_object()) continue;
            const std::string hash = pplay::P2PlayListUi::catalogRecordHash(
                value.value("hash", std::string()), value.value("ih", std::string()));
            if (hash.empty()) continue;
            CatalogSearchResult record;
            record.hash = hash;
            const auto title = value.value("title", json());
            record.title = title.is_string() && !title.get<std::string>().empty()
                ? title.get<std::string>() : hash;
            const auto size = value.value("size", json());
            if (size.is_number_integer()) record.size = std::max<int64_t>(0, size.get<int64_t>());
            else if (size.is_number_unsigned()) {
                const auto n = size.get<uint64_t>();
                record.size = static_cast<int64_t>(std::min<uint64_t>(n, std::numeric_limits<int64_t>::max()));
            }
            const auto tags = value.value("tags", json());
            if (tags.is_array()) {
                for (const auto &tag : tags) if (tag.is_string()) record.tags.push_back(tag.get<std::string>());
            }
            records->push_back(std::move(record));
        }
        return true;
    }

    std::string cachedCatalogListName(const std::string &contextPath, const std::string &pubkey) {
        return findListName(contextPath, pubkey);
    }

    std::string cachedCatalogListDescription(const std::string &listPath) {
        const std::string root = rootOf(listPath);
        if (root.empty()) return {};
        const auto parts = splitPath(relativeOf(root, listPath));
        if (parts.size() != 3 || parts[0] != ".p2play" || parts[1] != "list" || !listKey(parts[2])) {
            return {};
        }
        return findListDescription(root, parts[2]);
    }

    void rememberCatalogListNameFromPath(const std::string &entryPath, const std::string &name) {
        if (name.empty()) return;
        const std::string root = rootOf(entryPath);
        if (root.empty()) return;
        const auto parts = splitPath(relativeOf(root, entryPath));
        const std::string key = pplay::P2PlayListUi::catalogListKeyForName(parts);
        if (!key.empty()) rememberListName(entryPath, key, name);
    }

    bool getCatalogDetails(const std::string &contextPath, const std::string &recordHash, int timeout,
                           CatalogDetails *details, std::string *error) {
        if (details == nullptr || error == nullptr) return false;
        *details = CatalogDetails();
        const std::string context = rootOf(contextPath);
        if (context.empty()) {
            *error = "P2Play network path is invalid";
            return false;
        }
        const std::string root = cleanRoot(context);
        json source;
        if (!getCatalogRecord(root, context, recordHash, timeout, &source, error) || !source.is_object()) return false;

        details->title = source.value("title", std::string("Untitled"));
        details->torrentLink = recordLink(source);
        details->size = source.value("size", int64_t(0));
        details->date = source.value("date", int64_t(0));
        details->files = catalogFileCount(source);
        details->provenance = catalogProvenance(source);
        const json tags = source.value("tags", json::array());
        if (tags.is_array()) {
            for (const auto &tag : tags) {
                if (tag.is_string()) details->tags.push_back(tag.get<std::string>());
            }
        }

        // The API resolves the signed media reference across the record's source lists.
        // Pack and slice hashes are verified by the native daemon before these bytes are served.
        const auto descriptionRef = source.find("description_ref");
        if (descriptionRef != source.end() && descriptionRef->is_object()) {
            if (!getCatalogMedia(root, context, recordHash, "description", timeout,
                                 &details->description, &details->descriptionError)) {
                details->description.clear();
            }
        }
        const auto posterRef = source.find("poster_ref");
        if (posterRef != source.end() && posterRef->is_object()) {
            if (getCatalogMedia(root, context, recordHash, "poster", timeout,
                                &details->posterBytes, &details->posterError)) {
                // A stable local cache key, with credentials removed from the network origin.
                details->posterCacheKey = "p2play-media:" + root + recordHash + "/poster";
                        details->posterSource = "catalog";
            } else {
                details->posterBytes.clear();
            }
        }

        // Provider metadata is lazy: only the selected search-result details request
        // reaches this endpoint. It reads the published record's typed IDs and never
        // creates/activates a torrent or probes its files.
        bool hasProviderId = false;
        for (const std::string &tag : details->tags) {
            pplay::P2PlayIdentifierTag::Identifier identifier;
            if (pplay::P2PlayIdentifierTag::parseIdentifierTag(tag, &identifier) &&
                (identifier.provider == "imdb" || identifier.provider == "kinopoisk")) {
                hasProviderId = true;
                break;
            }
        }
        if (isSearchResultPath(contextPath) && hasProviderId) {
            json provider;
            std::string providerError;
            const std::string route = "/api/v1/catalog/" + pplay::Http::escape(recordHash) + "/metadata";
            const bool requestOk = apiJson(root, context, route, "GET", noBody(), std::max(timeout, 45),
                                           &provider, &providerError);
            const bool providerAvailable = requestOk && provider.is_object() &&
                                           provider.value("available", false);
            if (providerAvailable) {
                details->imdbRating = provider.value("imdb_rating", 0.0);
                details->imdbVotes = provider.value("imdb_votes", int64_t(0));
                details->kinopoiskRating = provider.value("kinopoisk_rating", 0.0);
                details->kinopoiskVotes = provider.value("kinopoisk_votes", int64_t(0));
                details->metadataUpdated = provider.value("metadata_updated", int64_t(0));

                // Provider image bytes are fetched by P2Play. The client only follows
                // the same-instance API path and never contacts IMDb/Cinemeta directly.
                const std::string posterPath = provider.value("poster_path", std::string());
                const std::string expectedPosterPath =
                    "/api/v1/catalog/" + pplay::Http::escape(recordHash) + "/metadata/poster";
                if (details->posterBytes.empty() && posterPath == expectedPosterPath) {
                    std::string posterError;
                    std::string token = cachedToken(root, context);
                    auto posterResponse = sendRequest(root, context, posterPath, "GET", {}, std::max(timeout, 45),
                                                       token, 2u * 1024u * 1024u);
                    if (posterResponse.status == 401) {
                        token.clear();
                        if (login(root, context, std::max(timeout, 45), &token, &posterError)) {
                            posterResponse = sendRequest(root, context, posterPath, "GET", {}, std::max(timeout, 45),
                                                          token, 2u * 1024u * 1024u);
                        }
                    }
                    if (posterResponse.ok() && !posterResponse.body.empty()) {
                        details->posterBytes = std::move(posterResponse.body);
                        const std::string version = provider.value("poster_version", std::string());
                        details->posterCacheKey = "p2play-provider:" + root + recordHash + "/" +
                                                  (version.empty() ? std::to_string(details->metadataUpdated) : version);
                        details->posterSource = "provider";
                    } else if (posterError.empty()) {
                        posterError = posterResponse.error.empty()
                            ? "P2Play provider poster endpoint returned HTTP " + std::to_string(posterResponse.status)
                            : posterResponse.error;
                    }
                    if (!posterError.empty()) details->posterError = posterError;
                }
            }
        }
        return true;
    }

    bool getLibraryTorrentDetails(const std::string &contextPath, const std::string &recordHash, int timeout,
                                  CatalogDetails *details, std::string *error) {
        if (details == nullptr || error == nullptr || !pplay::P2PlayListUi::isTorrentHash(recordHash)) {
            if (error) *error = "a valid P2Play library infohash is required";
            return false;
        }
        *details = CatalogDetails();
        error->clear();
        const std::string context = rootOf(contextPath);
        if (context.empty()) { *error = "P2Play network path is invalid"; return false; }
        const std::string hash = [&] {
            std::string value = recordHash;
            std::transform(value.begin(), value.end(), value.begin(),
                           [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
            return value;
        }();
        json answer;
        if (!apiJson(cleanRoot(context), context, "/api/v1/torrents/" + pplay::Http::escape(hash),
                     "GET", noBody(), timeout, &answer, error)) return false;
        const json torrent = answer.value("torrent", json::object());
        details->canDeleteTorrentPoster = answer.value("can_delete_poster", false);
        if (!torrent.is_object() || torrent.value("hash", std::string()) != hash) {
            *error = "P2Play library response has no matching torrent";
            return false;
        }
        details->title = torrent.value("title", std::string());
        details->posterSource = torrent.value("cover_source", std::string());
        const std::string account = accountKey(cleanRoot(context), contextPath);
        const auto downloadRate = torrent.find("download_speed");
        if (downloadRate != torrent.end() && downloadRate->is_number()) {
            const double bytesPerSecond = downloadRate->get<double>();
            if (std::isfinite(bytesPerSecond) && bytesPerSecond >= 0) {
                g_activeLibraryCache.observeRates(account, {{hash, bytesPerSecond}}, false);
            }
        }
        const auto uploadRate = torrent.find("upload_speed");
        if (uploadRate != torrent.end() && uploadRate->is_number()) {
            const double bytesPerSecond = uploadRate->get<double>();
            if (std::isfinite(bytesPerSecond) && bytesPerSecond >= 0) {
                g_activeLibraryCache.observeUploadRates(account, {{hash, bytesPerSecond}}, false);
            }
        }
        details->size = torrent.value("size", int64_t(0));
        details->date = torrent.value("timestamp", int64_t(0));
        details->imdbRating = torrent.value("imdb_rating", 0.0);
        details->imdbVotes = torrent.value("imdb_votes", int64_t(0));
        details->kinopoiskRating = torrent.value("kinopoisk_rating", 0.0);
        details->kinopoiskVotes = torrent.value("kinopoisk_votes", int64_t(0));
        details->metadataUpdated = torrent.value("metadata_updated", int64_t(0));
        const json tags = torrent.value("tags", json::array());
        if (tags.is_array()) for (const auto &tag : tags)
            if (tag.is_string()) details->tags.push_back(tag.get<std::string>());

        // Cover bytes are loaded lazily when Details is opened and stored in the shared
        // PosterCache, not fetched again for each nested file in the same torrent.
        std::string mediaRoute;
        const std::string selectedPoster = torrent.value("poster", std::string());
        if (selectedPoster.find("/api/v1/torrents/") != std::string::npos &&
            selectedPoster.size() >= 7 && selectedPoster.compare(selectedPoster.size() - 7, 7, "/poster") == 0) {
            mediaRoute = "/api/v1/torrents/" + pplay::Http::escape(hash) + "/poster";
            details->posterSource = "client";
        } else if (torrent.value("cover", false)) {
            mediaRoute = "/api/v1/torrents/" + pplay::Http::escape(hash) + "/cover";
        }
        if (!mediaRoute.empty()) {
            std::string token = cachedToken(cleanRoot(context), context);
            for (int attempt = 0; attempt < 2; ++attempt) {
                auto response = sendRequest(cleanRoot(context), context, mediaRoute, "GET", {}, timeout, token, 2u << 20);
                if (response.status == 401) {
                    token.clear();
                    if (!login(cleanRoot(context), context, timeout, &token, error)) return false;
                    continue;
                }
                if (response.ok() && !response.body.empty()) {
                    const std::string imageFingerprint = pplay::Utility::md5hash(response.body);
                    details->posterBytes = std::move(response.body);
                    details->posterCacheKey = "p2play-library:" + cleanRoot(context) + hash + "/" + imageFingerprint;
                } else if (response.status != 404) {
                    details->posterError = "P2Play poster request failed (HTTP " +
                                           std::to_string(response.status) + ")";
                }
                break;
            }
        }

        // Library details should expose the same published metadata as a search result.
        CatalogDetails catalog;
        std::string catalogError;
        if (getCatalogDetails(context, hash, timeout, &catalog, &catalogError)) {
            if (details->description.empty()) details->description = catalog.description;
            if (details->provenance.empty()) details->provenance = catalog.provenance;
            if (details->torrentLink.empty()) details->torrentLink = catalog.torrentLink;
            if (details->files <= 0) details->files = catalog.files;
            if (details->date <= 0) details->date = catalog.date;
            if (details->tags.empty()) details->tags = catalog.tags;
            if (details->imdbRating <= 0) details->imdbRating = catalog.imdbRating;
            if (details->imdbVotes <= 0) details->imdbVotes = catalog.imdbVotes;
            if (details->kinopoiskRating <= 0) details->kinopoiskRating = catalog.kinopoiskRating;
            if (details->kinopoiskVotes <= 0) details->kinopoiskVotes = catalog.kinopoiskVotes;
            if (details->posterBytes.empty() && !catalog.posterBytes.empty()) {
                details->posterBytes = std::move(catalog.posterBytes);
                details->posterCacheKey = std::move(catalog.posterCacheKey);
                details->posterSource = std::move(catalog.posterSource);
            }
        }
        return true;
    }

    bool requestMetadataRefresh(const std::string &contextPath, int timeout, std::string *error) {
        if (error == nullptr) return false;
        error->clear();
        const std::string hash = catalogRecordHashForDetails(contextPath);
        const std::string context = rootOf(contextPath);
        if (hash.empty() || context.empty()) {
            *error = "select a torrent in the P2Play library first";
            return false;
        }
        const std::string route = "/api/v1/torrents/" + pplay::Http::escape(hash) + "/metadata";
        json answer;
        if (!apiJson(cleanRoot(context), context, route, "POST", json::object(), timeout, &answer, error))
            return false;

        // The POST queues the torrent-level worker. Wait for the server's own
        // largest-video / embedded-art decision; never choose a file in the client.
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(90);
        const int pollTimeout = std::max(1, std::min(timeout, 5));
        do {
            json status;
            if (!apiJson(cleanRoot(context), context, route, "GET", noBody(), pollTimeout,
                         &status, error)) return false;
            if (!status.value("updating", true)) return true;
            std::this_thread::sleep_for(std::chrono::seconds(1));
        } while (std::chrono::steady_clock::now() < deadline);

        *error = "P2Play torrent metadata refresh timed out";
        return false;
    }

    bool getCatalogTags(const std::string &contextPath, const std::string &recordHash, int timeout,
                        std::vector<std::string> *tags, std::string *error) {
        if (tags == nullptr || error == nullptr) return false;
        tags->clear();
        const std::string context = rootOf(contextPath);
        if (context.empty()) {
            *error = "P2Play network path is invalid";
            return false;
        }
        if (!isSearchResultPath(contextPath)) {
            LibraryQuery query;
            query.query = recordHash;
            query.limit = 20;
            std::vector<LibraryTorrent> library;
            if (!getLibrary(contextPath, timeout, &library, error, query)) return false;
            std::string wanted = recordHash;
            std::transform(wanted.begin(), wanted.end(), wanted.begin(),
                           [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
            for (const auto &torrent : library) {
                std::string candidate = torrent.hash;
                std::transform(candidate.begin(), candidate.end(), candidate.begin(),
                               [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
                if (candidate == wanted) {
                    *tags = torrent.tags;
                    return true;
                }
            }
            *error = "Torrent tags are not available in the P2Play library";
            return false;
        }
        json source;
        if (!getCatalogRecord(cleanRoot(context), context, recordHash, timeout, &source, error) ||
            !source.is_object()) return false;
        const json values = source.value("tags", json::array());
        if (!values.is_array()) return true;
        for (const auto &value : values) {
            if (value.is_string()) tags->push_back(value.get<std::string>());
        }
        return true;
    }

    std::string catalogRecordHashForDetails(const std::string &path) {
        const std::string root = rootOf(path);
        if (root.empty()) return {};
        return pplay::P2PlayListUi::catalogHashForDetails(splitPath(relativeOf(root, path)));
    }

    std::string catalogDetailsCacheKey(const std::string &contextPath, const std::string &recordHash) {
        const std::string root = rootOf(contextPath);
        if (root.empty() || !pplay::P2PlayListUi::isTorrentHash(recordHash)) return {};
        std::string hash = recordHash;
        std::transform(hash.begin(), hash.end(), hash.begin(),
                       [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
        // Details include account-scoped library fields. Keep accounts on the
        // same server isolated while leaving the actual image bytes in the shared
        // infohash-based PosterCache.
        return accountKey(cleanRoot(root), contextPath) + "\n" + hash;
    }

    std::string searchResultHash(const std::string &path) {
        const auto p = pathParts(path);
        return p.size() == 3 && p[0] == ".p2play" && p[1] == "result" ? p[2] : std::string();
    }
    std::string directTorrentPath(const std::string &contextPath, const std::string &hash,
                                  const std::string &title) {
        const auto root = rootOf(contextPath);
        if (root.empty()) return {};
        return virtualPath(root, {".p2play", "library", hash, title.empty() ? hash : title});
    }

    // Directory to restore when the last selection was a P2Play virtual file.
    // The virtual file path itself is not a directory and must not be passed to extractDirPath().
    std::string libraryDirectoryForFile(const std::string &filePath) {
        const std::string context = rootOf(filePath);
        if (context.empty()) return {};
        const auto parts = splitPath(relativeOf(context, filePath));
        if (parts.size() < 6 || parts[0] != ".p2play" || parts[1] != "file") return {};
        if (parts[2] == "progress") return virtualPath(context, {".p2play", "history"});
        if (parts[2] == "library") {
            const std::string &hash = parts[3];
            if ((hash.size() != 40 && hash.size() != 64) ||
                !std::all_of(hash.begin(), hash.end(), [](unsigned char ch) { return std::isxdigit(ch) != 0; })) return {};
            const std::string &title = parts[5];
            return virtualPath(context, {".p2play", "library", hash, title.empty() ? hash : title});
        }
        if (parts[2] == "direct" && !parts[3].empty()) {
            return virtualPath(context, {".p2play", "direct", parts[3]});
        }
        const std::string &hash = parts[2];
        if ((hash.size() != 40 && hash.size() != 64) ||
            !std::all_of(hash.begin(), hash.end(), [](unsigned char c) { return std::isxdigit(c) != 0; })) {
            return {};
        }
        const std::string &title = parts[4];
        return virtualPath(context, {".p2play", "library", hash, title.empty() ? hash : title});
    }

    bool isLibraryListingPath(const std::string &path) {
        const std::string context = rootOf(path);
        if (context.empty()) return false;
        return pplay::P2PlayActivity::isLibraryListing(splitPath(relativeOf(context, path)));
    }

    bool refreshLibraryActivity(const std::string &contextPath, int timeout, std::string *error) {
        if (!isLibraryListingPath(contextPath)) {
            if (error != nullptr) *error = "P2Play library root path is invalid";
            return false;
        }
        std::vector<LibraryTorrent> ignored;
        std::string localError;
        return getLibrary(contextPath, timeout, &ignored, error != nullptr ? error : &localError);
    }

    bool libraryDownloadSpeed(const std::string &path, double *bytesPerSecond) {
        if (bytesPerSecond == nullptr) return false;
        const std::string context = rootOf(path);
        if (context.empty()) return false;
        const std::string hash = catalogRecordHashForDetails(path);
        if (hash.empty()) return false;
        const std::string key = accountKey(cleanRoot(context), path);
        return g_activeLibraryCache.downloadRate(key, hash, bytesPerSecond);
    }

    bool libraryUploadSpeed(const std::string &path, double *bytesPerSecond) {
        if (bytesPerSecond == nullptr) return false;
        const std::string context = rootOf(path);
        if (context.empty()) return false;
        const std::string hash = catalogRecordHashForDetails(path);
        if (hash.empty()) return false;
        const std::string key = accountKey(cleanRoot(context), path);
        return g_activeLibraryCache.uploadRate(key, hash, bytesPerSecond);
    }

    bool isActiveLibraryTorrentDirectory(const std::string &path) {
        const std::string context = rootOf(path);
        if (context.empty()) return false;
        const auto parts = splitPath(relativeOf(context, path));
        if (!pplay::P2PlayActivity::isLibraryTorrentDirectory(parts)) return false;
        const std::string key = accountKey(cleanRoot(context), path);
        return g_activeLibraryCache.isActive(key, parts[2]);
    }

    unsigned int libraryActivityGeneration(const std::string &path) {
        const std::string context = rootOf(path);
        if (context.empty()) return 0;
        const auto parts = splitPath(relativeOf(context, path));
        if (!pplay::P2PlayActivity::isLibraryTorrentDirectory(parts)) return 0;
        const std::string key = accountKey(cleanRoot(context), path);
        return g_activeLibraryCache.generation(key);
    }

    bool isLibraryDirectoryPath(const std::string &path) {
        const std::string root = rootOf(path);
        if (root.empty()) return false;
        const auto parts = splitPath(relativeOf(root, path));
        return pplay::P2PlayActivity::isLibraryContentsDirectory(parts);
    }

    bool libraryFileIdentity(const std::string &filePath, std::string *hash, int *index) {
        if (!hash || !index) return false;
        const std::string root = rootOf(filePath);
        if (root.empty()) return false;
        const auto parts = splitPath(relativeOf(root, filePath));
        if (parts.size() < 7 || parts[0] != ".p2play" || parts[1] != "file" ||
            (parts[2] != "library" && parts[2] != "progress")) return false;
        const std::string &candidate = parts[3];
        const std::string &number = parts[4];
        if ((candidate.size() != 40 && candidate.size() != 64) ||
            !std::all_of(candidate.begin(), candidate.end(), [](unsigned char ch) { return std::isxdigit(ch) != 0; }) ||
            number.empty() || number.size() > 9 ||
            !std::all_of(number.begin(), number.end(), [](unsigned char ch) { return std::isdigit(ch) != 0; })) return false;
        int parsed = 0;
        for (unsigned char ch : number) parsed = parsed * 10 + (ch - '0');
        *hash = candidate;
        *index = parsed;
        return true;
    }

    bool isLibraryFilePath(const std::string &filePath) {
        std::string hash;
        int index = -1;
        return libraryFileIdentity(filePath, &hash, &index);
    }

    bool getPlaybackStats(const std::string &filePath, int timeout,
                          PlaybackStats *stats, std::string *error) {
        if (stats == nullptr || error == nullptr) return false;
        *stats = PlaybackStats{};
        error->clear();
        std::string context, root, hash;
        int index = -1;
        if (!fileAddressOf(filePath, &context, &root, &hash, &index, error)) return false;
        json response;
        if (!apiJson(root, context, "/api/v1/torrents/" + pplay::Http::escape(hash),
                     "GET", noBody(), timeout, &response, error)) return false;
        const json details = response.value("details", json::object());
        if (!details.is_object()) {
            *error = "P2Play torrent response has no status object";
            return false;
        }
        const auto seeders = details.find("connected_seeders");
        if (seeders != details.end() && seeders->is_number_integer()) {
            stats->connectedSeeders = seeders->get<int>();
        }
        const auto speed = details.find("download_speed");
        if (speed != details.end() && speed->is_number()) {
            stats->downloadBytesPerSecond = speed->get<double>();
        }

        // Cache diagnostics are independent of torrent status: keep the playback
        // stats even when an older external server does not expose this endpoint.
        json cache;
        std::string cacheError;
        if (apiJson(root, context, "/api/v1/torrents/" + pplay::Http::escape(hash) + "/cache",
                    "GET", noBody(), timeout, &cache, &cacheError) && cache.is_object()) {
            const auto filled = cache.find("filled");
            const auto capacity = cache.find("capacity");
            if (filled != cache.end() && filled->is_number_integer()) {
                stats->cacheFilledBytes = filled->get<int64_t>();
            }
            if (capacity != cache.end() && capacity->is_number_integer()) {
                stats->cacheCapacityBytes = capacity->get<int64_t>();
            }
            stats->cacheDetailsAvailable = true;
            const auto active = cache.find("active");
            if (active != cache.end() && active->is_boolean()) {
                stats->cacheActive = active->get<bool>();
            }
            const auto storage = cache.find("storage");
            if (storage != cache.end() && storage->is_string()) {
                stats->cacheStorage = storage->get<std::string>();
            }
            const auto pieceLength = cache.find("piece_length");
            if (pieceLength != cache.end() && pieceLength->is_number_integer()) {
                stats->cachePieceLength = pieceLength->get<int64_t>();
            }
            const auto pieceCount = cache.find("piece_count");
            if (pieceCount != cache.end() && pieceCount->is_number_integer()) {
                stats->cachePieceCount = pieceCount->get<int64_t>();
            }

            const auto global = cache.find("global_cache");
            if (global != cache.end() && global->is_object()) {
                stats->globalCacheStatsAvailable = true;
                const auto bytes = global->find("bytes");
                if (bytes != global->end() && bytes->is_number_integer()) {
                    stats->globalCacheBytes = bytes->get<int64_t>();
                }
                const auto globalCapacity = global->find("capacity");
                if (globalCapacity != global->end() && globalCapacity->is_number_integer()) {
                    stats->globalCacheCapacityBytes = globalCapacity->get<int64_t>();
                }
                const auto pieces = global->find("pieces");
                if (pieces != global->end() && pieces->is_number_integer()) {
                    stats->globalCachePieces = pieces->get<int64_t>();
                }
                const auto evicted = global->find("evicted");
                if (evicted != global->end() && evicted->is_number_integer()) {
                    stats->globalCacheEvicted = evicted->get<int64_t>();
                }
            }

            const auto readers = cache.find("readers");
            if (readers != cache.end() && readers->is_array()) {
                for (const auto &entry : *readers) {
                    if (!entry.is_object()) continue;
                    PlaybackCacheReader reader;
                    const auto id = entry.find("reader");
                    if (id != entry.end() && id->is_string()) reader.id = id->get<std::string>();
                    const auto start = entry.find("start");
                    if (start != entry.end() && start->is_number_integer()) reader.start = start->get<int64_t>();
                    const auto end = entry.find("end");
                    if (end != entry.end() && end->is_number_integer()) reader.end = end->get<int64_t>();
                    stats->cacheReaders.push_back(std::move(reader));
                }
            }
        }
        return true;
    }

    bool getTorrentFileProgress(const std::string &filePath, int timeout,
                                std::map<int, PlaybackProgress> *progress, std::string *error) {
        if (!progress || !error) return false;
        progress->clear();
        error->clear();
        if (!isLibraryFilePath(filePath)) {
            *error = "P2Play progress is available only for library files";
            return false;
        }
        std::string context, root, hash;
        int index = -1;
        if (!fileAddressOf(filePath, &context, &root, &hash, &index, error)) return false;
        json response;
        if (!apiJson(root, context, "/api/v1/torrents/" + pplay::Http::escape(hash),
                     "GET", noBody(), timeout, &response, error)) return false;
        const json details = response.value("details", json::object());
        const json *items = nullptr;
        if (!details.is_object() || !arrayAt(details, "file_progress", &items)) {
            *error = "P2Play torrent response has no file progress array";
            return false;
        }
        for (const auto &item : *items) {
            if (!item.is_object() || !item.value("index", json()).is_number_integer()) continue;
            const int fileIndex = item["index"].get<int>();
            PlaybackProgress value;
            if (item.value("position", json()).is_number()) value.position = item["position"].get<double>();
            if (item.value("duration", json()).is_number()) value.duration = item["duration"].get<double>();
            value.viewed = item.value("viewed", false);
            if (!std::isfinite(value.position) || !std::isfinite(value.duration) ||
                value.position < 0 || value.duration < 0) continue;
            (*progress)[fileIndex] = value;
        }
        return true;
    }

    namespace {
        class TorrentFileProgressCache {
        public:
            ~TorrentFileProgressCache() {
                { std::lock_guard<std::mutex> lock(mutex); stopping = true; }
                ready.notify_one();
                if (worker.joinable()) worker.join();
            }
            void request(const std::string &path, int timeout) {
                std::string hash; int index = -1;
                if (!libraryFileIdentity(path, &hash, &index)) return;
                const std::string root = rootOf(path);
                if (root.empty()) return;
                const std::string key = accountKey(cleanRoot(root), path) + "\n" + hash;
                const auto now = std::chrono::steady_clock::now();
                {
                    std::lock_guard<std::mutex> lock(mutex);
                    if (cachedKey == key && now - fetchedAt < std::chrono::seconds(8)) return;
                    if ((pending && pendingKey == key) || (running && runningKey == key)) return;
                    if (lastAttemptKey == key && now - lastAttemptAt < std::chrono::seconds(8)) return;
                    pendingPath = path; pendingKey = key; pendingTimeout = std::max(1, timeout); pending = true;
                    if (!worker.joinable()) worker = std::thread([this] { run(); });
                }
                ready.notify_one();
            }
            bool get(const std::string &path, PlaybackProgress *progress) {
                if (!progress) return false;
                std::string hash; int index = -1;
                if (!libraryFileIdentity(path, &hash, &index)) return false;
                const std::string root = rootOf(path);
                if (root.empty()) return false;
                const std::string key = accountKey(cleanRoot(root), path) + "\n" + hash;
                std::lock_guard<std::mutex> lock(mutex);
                if (cachedKey != key) return false;
                const auto found = values.find(index);
                if (found == values.end()) return false;
                *progress = found->second;
                return true;
            }
            unsigned int generationValue() {
                std::lock_guard<std::mutex> lock(mutex);
                return generation;
            }
        private:
            void run() {
                for (;;) {
                    std::string path, key; int timeout = 15;
                    {
                        std::unique_lock<std::mutex> lock(mutex);
                        ready.wait(lock, [this] { return stopping || pending; });
                        if (stopping) return;
                        path = std::move(pendingPath); key = std::move(pendingKey);
                        timeout = pendingTimeout; pending = false; running = true; runningKey = key;
                        lastAttemptKey = key; lastAttemptAt = std::chrono::steady_clock::now();
                        if (cachedKey != key) { cachedKey.clear(); values.clear(); }
                    }
                    std::map<int, PlaybackProgress> snapshot; std::string error;
                    const bool ok = getTorrentFileProgress(path, timeout, &snapshot, &error);
                    {
                        std::lock_guard<std::mutex> lock(mutex);
                        if (ok && runningKey == key) {
                            values = std::move(snapshot); cachedKey = key;
                            fetchedAt = std::chrono::steady_clock::now(); ++generation;
                        }
                        running = false; runningKey.clear();
                    }
                }
            }
            std::mutex mutex; std::condition_variable ready; std::thread worker;
            bool stopping = false, pending = false, running = false;
            std::string pendingPath, pendingKey, runningKey, cachedKey, lastAttemptKey;
            int pendingTimeout = 15;
            std::map<int, PlaybackProgress> values;
            std::chrono::steady_clock::time_point fetchedAt{}, lastAttemptAt{};
            unsigned int generation = 0;
        };
        TorrentFileProgressCache &torrentFileProgressCache() {
            static TorrentFileProgressCache cache; return cache;
        }
    }
    void requestTorrentFileProgress(const std::string &filePath, int timeout) {
        torrentFileProgressCache().request(filePath, timeout);
    }
    bool cachedTorrentFileProgress(const std::string &filePath, PlaybackProgress *progress) {
        return torrentFileProgressCache().get(filePath, progress);
    }
    unsigned int torrentFileProgressGeneration() {
        return torrentFileProgressCache().generationValue();
    }

    bool getFileMediaInfo(const std::string &filePath, int timeout, FileMediaInfo *media,
                          std::string *error) {
        if (!media || !error) return false;
        *media = FileMediaInfo();
        error->clear();
        if (!isLibraryFilePath(filePath)) {
            *error = "P2Play media probing is available only for library files";
            return false;
        }
        std::string context, root, hash;
        int index = -1;
        if (!fileAddressOf(filePath, &context, &root, &hash, &index, error)) return false;
        json response;
        const std::string route = "/api/v1/torrents/" + pplay::Http::escape(hash) +
                                  "/files/" + std::to_string(index) + "/metadata";
        // GET returns cached media or makes the P2Play server probe on cache miss.
        // This request deliberately waits long enough for the server-owned probe.
        if (!apiJson(root, context, route, "GET", noBody(), std::max(timeout, 100),
                     &response, error)) return false;
        const json value = response.value("media", json::object());
        if (!value.is_object() || !value.value("known", false)) {
            *error = "P2Play returned no media information for this file";
            return false;
        }
        media->known = true;
        media->duration = value.value("duration", 0L);
        media->format = value.value("format", std::string());
        media->title = value.value("title", std::string());
        media->artist = value.value("artist", std::string());
        media->album = value.value("album", std::string());
        media->date = value.value("date", std::string());
        media->genre = value.value("genre", std::string());
        media->hasCover = response.value("cover", false);
        media->canSetTorrentPoster = response.value("can_set_poster", false);
        media->coverUrl = response.value("cover_url", std::string());
        auto tracks = [&](const char *key, std::vector<MediaTrack> *out) {
            const json values = value.value(key, json::array());
            if (!values.is_array()) return;
            for (const auto &item : values) {
                if (!item.is_object()) continue;
                MediaTrack track;
                track.id = item.value("id", 0);
                track.type = item.value("type", std::string());
                track.title = item.value("title", std::string());
                track.language = item.value("language", std::string());
                track.codec = item.value("codec", std::string());
                track.layout = item.value("layout", std::string());
                track.channels = item.value("channels", 0);
                track.width = item.value("width", 0);
                track.height = item.value("height", 0);
                track.sampleRate = item.value("sample_rate", 0);
                track.bitRate = item.value("bit_rate", 0L);
                track.fps = item.value("fps", 0.0);
                track.isDefault = item.value("default", false);
                track.forced = item.value("forced", false);
                track.albumArt = item.value("albumart", false);
                out->push_back(std::move(track));
            }
        };
        tracks("videos", &media->videos);
        tracks("audios", &media->audios);
        tracks("subtitles", &media->subtitles);
        return true;
    }

    bool setFileAsTorrentPoster(const std::string &filePath, int timeout, std::string *error) {
        if (error == nullptr) return false;
        std::string context, root, hash;
        int index = -1;
        if (!fileAddressOf(filePath, &context, &root, &hash, &index, error)) return false;
        json response;
        return apiJson(root, context, "/api/v1/torrents/" + pplay::Http::escape(hash) +
                       "/files/" + std::to_string(index) + "/poster",
                       "POST", json::object(), timeout, &response, error);
    }

    std::string fileCoverPath(const std::string &filePath) {
        std::string context, root, hash, error;
        int index = -1;
        if (!fileAddressOf(filePath, &context, &root, &hash, &index, &error)) return {};
        // This is called by the details panel on the UI thread: use only the already
        // authenticated session cache, never perform login/version I/O here.
        const std::string token = cachedToken(root, context);
        if (token.empty()) return {};
        std::string url = root + "api/v1/torrents/" + pplay::Http::escape(hash) +
                          "/files/" + std::to_string(index) + "/cover?token=" + pplay::Http::escape(token);
        return pplay::Http::normalize(url);
    }

    std::string coverPath(const std::string &filePath) {
        auto *io = pplay::Io::get();
        if (io == nullptr || !io->isEmbeddedNetwork(filePath)) return {};
        const std::string root = rootOf(filePath);
        if (root.empty()) return {};
        const auto parts = splitPath(relativeOf(root, filePath));
        if (parts.size() < 3 || parts[0] != ".p2play") return {};
        std::string hash;
        if (parts[1] == "library") {
            hash = parts[2];
        } else if (parts[1] == "file" && parts.size() >= 7 && (parts[2] == "library" || parts[2] == "progress")) {
            hash = parts[3];
        } else {
            return {};
        }
        if ((hash.size() != 40 && hash.size() != 64) ||
            !std::all_of(hash.begin(), hash.end(), [](unsigned char ch) { return std::isxdigit(ch) != 0; })) return {};
        return "dir:" + io->getDataPath() + "p2play_embedded/covers/" + hash + ".img";
    }

    bool addCatalogRecord(const std::string &contextPath, const std::string &recordHash, int timeout,
                          TorrentInfo *torrent, std::string *error) {
        const std::string context = rootOf(contextPath);
        if (context.empty()) { if (error) *error = "P2Play network path is invalid"; return false; }
        const std::string root = cleanRoot(context);
        json source;
        if (!getCatalogRecord(root, context, recordHash, timeout, &source, error)) return false;
        const std::string link = recordLink(source);
        if (link.empty()) { if (error) *error = "Catalog record has no playable torrent link"; return false; }
        const json values = source.value("tags", json::array());
        std::vector<std::string> tags;
        if (values.is_array()) {
            for (const auto &value : values) if (value.is_string()) tags.push_back(value.get<std::string>());
        }
        const std::string marks = pplay::P2PlayIdentifierTag::firstCategoryTag(tags);
        return addTorrent(root, context, link, source.value("title", std::string()),
                          source.value("poster", std::string()), marks, tags, true, timeout, torrent, error);
    }

    bool previewTorrentLink(const std::string &contextPath, const std::string &link, const std::string &title,
                            int timeout, TorrentInfo *torrent, std::string *error,
                            const std::vector<std::string> &tags) {
        const std::string context = rootOf(contextPath);
        if (context.empty()) { if (error) *error = "P2Play network path is invalid"; return false; }
        if (!addTorrent(cleanRoot(context), context, link, title, "", "", tags, false, timeout, torrent, error))
            return false;

        return true;
    }

    bool addTorrentLink(const std::string &contextPath, const std::string &link, const std::string &title,
                        int timeout, TorrentInfo *torrent, std::string *error) {
        const std::string context = rootOf(contextPath);
        if (context.empty()) { if (error) *error = "P2Play network path is invalid"; return false; }
        return addTorrent(cleanRoot(context), context, link, title, "", "", {}, true, timeout, torrent, error);
    }

    std::vector<c2d::Io::File> getDirList(const std::string &path, int timeout, std::string *error) {
        std::vector<c2d::Io::File> files;
        const std::string context = rootOf(path);
        if (context.empty()) {
            if (error != nullptr) {
                *error = "P2Play network URL must be HTTP or HTTPS";
            }
            return files;
        }
        const std::string root = cleanRoot(context);
        std::string failure;
        if (!verifyServer(root, context, timeout, &failure)) {
            if (error != nullptr) {
                *error = failure;
            }
            return files;
        }
        const std::string relative = relativeOf(context, path);
        std::vector<std::string> parts = splitPath(relative);
        auto fail = [&](const std::string &message) {
            if (error != nullptr) {
                *error = message;
            }
        };

        if (parts.empty()) {
            // Put the common add action first; search and catalog category browsing
            // are grouped into its dialog instead of occupying permanent root rows.
            files.emplace_back(pplay::tr("Add torrent"),
                virtualPath(context, {".p2play", "action", "add-torrent"}), c2d::Io::Type::File, 0);
            files.push_back(directory(pplay::tr("History"),
                virtualPath(context, {".p2play", "history"})));
            files.emplace_back(pplay::tr("Sort and filter"),
                virtualPath(context, {".p2play", "action", "filter-library"}), c2d::Io::Type::File, 0);
        }
        if (parts.size() == 2 && parts[0] == ".p2play") {
            if (parts[1] == "catalogs") {
                files.emplace_back(pplay::tr("Search lists…"),
                    virtualPath(context, {".p2play", "action", "find-lists"}), c2d::Io::Type::File, 0);
                files.emplace_back(pplay::tr("Open list by key…"),
                    virtualPath(context, {".p2play", "action", "list-key"}), c2d::Io::Type::File, 0);

                std::vector<CatalogList> catalogs;
                if (!getCatalogLists(context, timeout, &catalogs, &failure)) {
                    fail(failure);
                    return files;
                }
                for (const auto &list : catalogs) {
                    if (list.pubkey.empty()) continue;
                    const std::string name = list.name.empty() ? list.pubkey.substr(0, 12) : list.name;
                    files.push_back(directory(name,
                        virtualPath(context, {".p2play", "list", list.pubkey})));
                }

                return files;
            }
            if (parts[1] == "add") {
                files.emplace_back(pplay::tr("Add magnet or link…"),
                    virtualPath(context, {".p2play", "action", "add-link"}), c2d::Io::Type::File, 0);
                files.emplace_back(pplay::tr("Add .torrent file…"),
                    virtualPath(context, {".p2play", "action", "add-file"}), c2d::Io::Type::File, 0);
                return files;
            }
            if (parts[1] == "search") {
                files.push_back(directory(pplay::tr("Search torrents"), virtualPath(context, {".p2play", "search"})));
                return files;
            }
        }
        if (!parts.empty() && parts[0] != ".p2play") {
            fail("Unknown P2Play virtual path");
            return files;
        }
        if (parts.empty() || (parts.size() >= 2 && parts[1] == "library")) {
            const bool torrentFolder = !parts.empty() && parts.size() >= 3 &&
                (parts[2].size() == 40 || parts[2].size() == 64) &&
                std::all_of(parts[2].begin(), parts[2].end(), [](unsigned char c) { return std::isxdigit(c) != 0; });
            if (torrentFolder) {
                const std::string &hash = parts[2];
                const std::string requestedTitle = parts.size() > 3 ? parts[3] : std::string();
                json response;
                // Opening a saved torrent can race metadata_received just like the
                // initial add flow. Retry only the API's explicit 504, using the same
                // bounded wait policy; authentication and transport errors stay final.
                auto fetchMetadata = [&](int requestTimeout, int serverWait, int *httpStatus,
                                         std::string *fetchError) {
                    const std::string filesRoute = "/api/v1/torrents/" + pplay::Http::escape(hash) +
                                                   "/files?wait=" + std::to_string(serverWait);
                    return apiJson(root, context, filesRoute, "GET", noBody(), requestTimeout,
                                   &response, fetchError, httpStatus);
                };
                if (!pplay::P2PlayMetadataWait::waitForMetadata(fetchMetadata, timeout, &failure)) {
                    fail(failure);
                    return files;
                }
                const std::string title = requestedTitle.empty() ? hash : requestedTitle;
                const json stats = response.value("files", json::array());
                if (!stats.is_array()) {
                    fail("P2Play torrent response has no file list");
                    return files;
                }
                const bool allFiles = parts.size() == 5 && parts[4] == "[all files]";
                std::vector<std::string> prefix;
                if (!allFiles && parts.size() > 4) prefix.assign(parts.begin() + 4, parts.end());
                std::set<std::string> directories;
                for (const auto &file : stats) {
                    if (!file.is_object() || !file.value("path", json()).is_string()) continue;
                    const int index = fileIndexFromApi(file);
                    if (index < 0) continue;
                    const std::string filePath = file["path"].get<std::string>();
                    const auto fileParts = splitPath(filePath);
                    if (fileParts.size() <= prefix.size() ||
                        !std::equal(prefix.begin(), prefix.end(), fileParts.begin())) continue;
                    const std::string next = fileParts[prefix.size()];
                    if (!allFiles && fileParts.size() > prefix.size() + 1) {
                        if (directories.insert(next).second) {
                            std::vector<std::string> dirPath = {".p2play", "library", hash, title};
                            dirPath.insert(dirPath.end(), prefix.begin(), prefix.end());
                            dirPath.push_back(next);
                            files.push_back(directory(next, virtualPath(context, dirPath)));
                        }
                        continue;
                    }
                    std::vector<std::string> itemPath = {".p2play", "file", "library", hash,
                                                         std::to_string(index), title};
                    itemPath.insert(itemPath.end(), fileParts.begin(), fileParts.end());
                    files.emplace_back(baseName(filePath), virtualPath(context, itemPath),
                                       c2d::Io::Type::File,
                                       static_cast<uint64_t>(std::max<int64_t>(0, file.value("length", int64_t(0)))));
                }
                if (!allFiles && prefix.empty() && !directories.empty()) {
                    files.push_back(directory(pplay::tr("[all files]"),
                        virtualPath(context, {".p2play", "library", hash, title, "[all files]"})));
                }
                return files;
            }

            LibraryQuery query;
            const bool filtered = parts.size() == 6 && parts[2].rfind("q-", 0) == 0;
            if (filtered) {
                if (parts[3] != "all" && parts[3].rfind("mark-", 0) != 0 && parts[3].rfind("category-", 0) != 0) {
                    fail("Invalid P2Play library filter path");
                    return files;
                }
                query.query = parts[2].substr(2);
                query.marks = parts[3] == "all" ? std::string() : parts[3].substr(parts[3].rfind("mark-", 0) == 0 ? 5 : 9);
                query.sort = parts[4];
                query.order = parts[5];
            } else if (parts.empty() || parts.size() == 2) {
                query = getLibraryQuery(context);
            } else {
                fail("Invalid P2Play library filter path");
                return files;
            }
            // The API caps each page at 1000 rows. Reconstruct the complete library
            // from total/offset/limit instead of silently truncating large accounts.
            query.offset = 0;
            query.limit = 1000;
            int total = 0;
            std::vector<LibraryTorrent> library;
            if (!getLibrary(context, timeout, &library, &failure, query, &total)) {
                fail(failure);
                return files;
            }
            while (library.size() < static_cast<size_t>(total)) {
                query.offset = static_cast<int>(library.size());
                std::vector<LibraryTorrent> page;
                int pageTotal = total;
                if (!getLibrary(context, timeout, &page, &failure, query, &pageTotal)) {
                    fail(failure);
                    return files;
                }
                if (page.empty()) {
                    fail("P2Play library pagination stopped before the reported total");
                    return files;
                }
                library.insert(library.end(), page.begin(), page.end());
                total = pageTotal;
            }
            if (!parts.empty() && pplay::P2PlayActivity::isLibraryListing(parts)) {
                files.emplace_back(pplay::tr("Search / filter / sort…"),
                    virtualPath(context, {".p2play", "action", "filter-library"}), c2d::Io::Type::File, 0);
            }
            for (const auto &torrent : library) {
                const std::string title = torrent.title.empty() ? torrent.hash : torrent.title;
                std::string label = title;
                if (!torrent.marks.empty()) label += "  [" + pplay::tr(torrent.marks) + "]";
                files.push_back(directory(label,
                    virtualPath(context, {".p2play", "library", torrent.hash, title}),
                    static_cast<uint64_t>(std::max<int64_t>(0, torrent.size))));
            }
            return files;
        }
        if (parts.size() == 2 && parts[1] == "history") {
            std::vector<HistoryEntry> history;
            if (!getHistory(context, timeout, &history, &failure)) {
                fail(failure);
                return files;
            }
            for (const auto &entry : history) {
                if (entry.hash.empty() || entry.fileIndex < 0 || entry.fileName.empty()) continue;
                const std::string labelBase = entry.title.empty() || entry.title == entry.fileName
                                                  ? entry.fileName : entry.title + " — " + entry.fileName;
                std::string label = labelBase + "  (" + progressTime(entry.position);
                if (entry.duration > 0) label += " / " + progressTime(entry.duration);
                label += ")";
                const std::string title = entry.title.empty() ? entry.hash : entry.title;
                const std::string filePath = virtualPath(context, {".p2play", "file", "progress", entry.hash,
                                                                    std::to_string(entry.fileIndex), title, entry.fileName});
                c2d::Io::File file(entry.fileName, filePath, c2d::Io::Type::File, 0);
                {
                    std::lock_guard<std::mutex> lock(g_mutex);
                    g_historyLabels[filePath] = label;
                }
                files.push_back(std::move(file));
            }
            return files;
        }
        if ((parts.size() == 3 || parts.size() == 4) && parts[1] == "results") {
            json records;
            std::vector<std::string> selectedLists;
            if (parts.size() == 4) {
                std::stringstream filter(parts[3]);
                std::string key;
                while (std::getline(filter, key, ',')) {
                    if (key.size() == 64) selectedLists.push_back(key);
                }
            }
            if (!searchResults(root, context, parts[2], {}, timeout, &records, &failure, selectedLists)) {
                fail(failure);
                return files;
            }
            std::vector<json> ordered;
            for (const auto &record : records) if (record.is_object()) ordered.push_back(record);
            std::stable_sort(ordered.begin(), ordered.end(), [](const json &a, const json &b) {
                return a.value("date", int64_t(0)) > b.value("date", int64_t(0));
            });
            ListNames names;
            if (std::any_of(ordered.begin(), ordered.end(), [](const json &record) {
                    const json *lists = nullptr;
                    return arrayAt(record, "lists", &lists) && !lists->empty();
                })) {
                // One best-effort lookup for the whole result set, never one request per hit.
                std::vector<CatalogList> catalogs;
                std::string listError;
                if (getCatalogLists(context, timeout, &catalogs, &listError)) {
                    for (const auto &catalog : catalogs) names.emplace(catalog.pubkey, catalog.name);
                }
            }
            for (const auto &record : ordered) {
                const std::string hash = record.value("hash", std::string());
                if (hash.empty()) continue;
                const auto provenance = catalogProvenance(record, names, selectedLists);
                auto label = record.value("title", std::string("Untitled"));
                if (!provenance.empty()) label += "  |  " + provenance;
                const int64_t size = std::max<int64_t>(0, record.value("size", int64_t(0)));
                files.push_back(directory(label, virtualPath(context, {".p2play", "result", hash}),
                                           static_cast<uint64_t>(size)));
            }
            return files;
        }
        if (parts.size() == 3 && parts[1] == "direct") {
            json response;
            if (!apiJson(root, context, "/api/v1/torrents/" + pplay::Http::escape(parts[2]),
                         "GET", noBody(), timeout, &response, &failure)) {
                fail(failure);
                return files;
            }
            // Native v1 intentionally wraps the current user's detailed status separately
            // from the compact library card returned by GET /library/torrents.
            const json status = response.value("details", json::object());
            const json stats = status.value("file_stats", json::array());
            if (!stats.is_array()) { fail("P2Play torrent response has no file list"); return files; }
            for (const auto &file : stats) {
                if (!file.is_object() || !file.value("path", json()).is_string()) continue;
                const int index = fileIndexFromApi(file);
                if (index < 0) continue;
                const std::string filePath = file["path"].get<std::string>();
                files.emplace_back(baseName(filePath),
                    virtualPath(context, {".p2play", "file", "direct", parts[2],
                                          std::to_string(index), baseName(filePath)}),
                    c2d::Io::Type::File,
                    static_cast<uint64_t>(std::max<int64_t>(0, file.value("length", int64_t(0)))));
            }
            return files;
        }
        if ((parts.size() == 2 && parts[1] == "tags") ||
            (parts.size() == 3 && parts[1] == "discover" && parts[2] == "__tags__")) {
            json answer;
            std::vector<std::string> rawTags;
            if (!apiJson(root, context, "/api/v1/catalog/tags", "GET", noBody(), timeout, &answer, &failure)) {
                fail(failure);
                return files;
            }
            const json values = answer.value("tags", json::array());
            if (!values.is_array()) {
                fail("P2Play catalog tags returned no tags array");
                return files;
            }
            for (const auto &tag : values) {
                if (tag.is_string()) rawTags.push_back(tag.get<std::string>());
            }
            const auto tags = pplay::P2PlayListUi::visibleCatalogTags(rawTags);
            for (const auto &tag : tags) {
                files.push_back(directory(pplay::tr(pplay::P2PlayListUi::catalogTagTranslationKey(tag)), virtualPath(context, {".p2play", "search", "tag", tag})));
            }
            return files;
        }
        if ((parts.size() == 2 || parts.size() == 3) && parts[1] == "discover") {
            json answer;
            if (!apiJson(root, context, "/api/v1/lists/discover", "GET", noBody(),
                         timeout, &answer, &failure)) {
                fail(failure);
                return files;
            }
            const json list = answer.value("lists", json::array());
            if (!list.is_array()) {
                fail("P2Play discovery response is invalid");
                return files;
            }
            files.emplace_back(pplay::tr("Search lists…"), virtualPath(context, {".p2play", "action", "find-lists"}),
                               c2d::Io::Type::File, 0);
            files.emplace_back(pplay::tr("Open list by key…"), virtualPath(context, {".p2play", "action", "list-key"}),
                               c2d::Io::Type::File, 0);
            auto fold = [](std::string text) {
                std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return std::tolower(c); });
                return text;
            };
            const auto query = parts.size() == 3 ? fold(parts[2]) : std::string();
            for (const auto &item : list) {
                if (!item.is_object() || !item.value("pubkey", json()).is_string()) {
                    continue;
                }
                const std::string key = item["pubkey"].get<std::string>();
                if (!listKey(key)) continue;
                const json holdersValue = item.value("holders", json(0));
                int holders = 0;
                if (holdersValue.is_number_integer()) {
                    holders = holdersValue.get<int>();
                } else if (holdersValue.is_array()) {
                    holders = static_cast<int>(std::min<size_t>(
                        holdersValue.size(), static_cast<size_t>(std::numeric_limits<int>::max())));
                }
                const json subscribedValue = item.value("subscribed", json(false));
                const bool subscribed = subscribedValue.is_boolean() && subscribedValue.get<bool>();
                const auto nameValue = item.value("name", json());
                const std::string name = nameValue.is_string() && !nameValue.get<std::string>().empty()
                                             ? nameValue.get<std::string>() : key.substr(0, 12);
                if (nameValue.is_string() && !name.empty()) rememberListName(path, key, name);
                const json descriptionValue = item.value("description", json());
                if (descriptionValue.is_string() && !descriptionValue.get<std::string>().empty()) {
                    rememberListDescription(path, key, descriptionValue.get<std::string>());
                }
                if (!query.empty() && fold(name).find(query) == std::string::npos &&
                    fold(key).find(query) == std::string::npos) continue;
                const std::string label = pplay::P2PlayListUi::formatListLabel(
                    name, holders, subscribed, pplay::tr("holders"));
                files.push_back(directory(label, virtualPath(context, {".p2play", "list", key})));
            }
            return files;
        }
        if (parts.size() == 2 && parts[1] == "lists") {
            json answer;
            if (!apiJson(root, context, "/api/v1/lists", "GET", noBody(), timeout, &answer, &failure)) {
                fail(failure);
                return files;
            }
            const json list = answer.value("lists", json::array());
            if (!list.is_array()) {
                fail("P2Play list response is invalid");
                return files;
            }
            for (const auto &item : list) {
                if (!item.is_object() || !item.value("pubkey", json()).is_string()) {
                    continue;
                }
                const std::string key = item["pubkey"].get<std::string>();
                const json nameValue = item.value("name", json());
                const std::string name = nameValue.is_string() && !nameValue.get<std::string>().empty()
                                             ? nameValue.get<std::string>() : key.substr(0, 12);
                if (nameValue.is_string() && !name.empty()) rememberListName(path, key, name);
                const json descriptionValue = item.value("description", json());
                if (descriptionValue.is_string()) {
                    rememberListDescription(path, key, descriptionValue.get<std::string>());
                }
                files.push_back(directory(name, virtualPath(context, {".p2play", "list", key})));
            }
            return files;
        }
        if (pplay::P2PlayListUi::isAllRecordsPath(parts)) {
            // The unfiltered 500-record catalog dump is redundant with Search torrents
            // and can be expensive on large nodes. Preserve old bookmarks by routing
            // them to the normal interactive search prompt instead of scanning the catalog.
            files.push_back(directory(pplay::tr("Search torrents"),
                                      virtualPath(context, {".p2play", "search"})));
            return files;
        }
        if (parts.size() >= 3 && parts[1] == "search") {
            std::string tag;
            if (pplay::P2PlayListUi::isTagSearchPath(parts)) {
                tag = parts[3];
            } else {
                fail("Invalid P2Play tag search path");
                return files;
            }
            json records;
            if (!searchResults(root, context, {}, tag, timeout, &records, &failure)) {
                fail(failure);
                return files;
            }
            addRecordDirectories(context, records, {}, &files);
            return files;
        }
        if (pplay::P2PlayListUi::isTorrentBrowsePath(parts)) {
            const std::string &pubkey = parts[2];
            // A restored deep link may open Browse torrents before the list card
            // has populated the process-local name cache. Resolve its name here,
            // in the directory worker, never synchronously from Breadcrumb::split().
            if (findListName(path, pubkey).empty()) {
                json listStatus;
                std::string ignored;
                if (apiJson(root, context, "/api/v1/lists/" + pubkey + "/status",
                            "GET", noBody(), timeout, &listStatus, &ignored) &&
                    listStatus.is_object()) {
                    const auto name = listStatus.find("name");
                    if (name != listStatus.end() && name->is_string() &&
                        !name->get<std::string>().empty()) {
                        rememberListName(path, pubkey, name->get<std::string>());
                    }
                }
                if (findListName(path, pubkey).empty()) {
                    rememberListNameFromDiscovery(root, path, pubkey, timeout);
                }
            }
            json records;
            if (!searchResults(root, context, {}, {}, timeout, &records, &failure,
                               {pubkey}, pplay::P2PlayListUi::kTorrentBrowseLimit)) {
                fail(failure);
                return files;
            }
            addRecordDirectories(context, records, pubkey, &files);
            return files;
        }
        if (parts.size() == 3 && parts[1] == "disabled") {
            fail("This item is disabled in its parent meta-list");
            return files;
        }
        if (parts.size() == 3 && parts[1] == "list") {
            const std::string pubkey = parts[2];
            json status;
            if (!listKey(pubkey) || !apiJson(root, context, "/api/v1/lists/" + pubkey + "/status", "GET",
                                           noBody(), timeout, &status, &failure) || !status.is_object()) {
                fail(failure.empty() ? "Invalid list status" : failure);
                return files;
            }
            const auto listName = status.find("name");
            if (listName != status.end() && listName->is_string() && !listName->get<std::string>().empty()) {
                rememberListName(path, pubkey, listName->get<std::string>());
            }
            const auto listDescription = status.find("description");
            if (listDescription != status.end() && listDescription->is_string() &&
                !listDescription->get<std::string>().empty()) {
                rememberListDescription(path, pubkey, listDescription->get<std::string>());
            }
            if (findListName(path, pubkey).empty()) {
                rememberListNameFromDiscovery(root, path, pubkey, timeout);
            }
            // Restored deep links may bypass the Lists index. Rehydrate public metadata
            // in the directory worker so the breadcrumb and Details panel stay network-free.
            if (findListName(path, pubkey).empty() || !hasListDescription(path, pubkey)) {
                std::vector<CatalogList> publishedLists;
                std::string ignored;
                if (getCatalogLists(context, timeout, &publishedLists, &ignored)) {
                    const auto selected = std::find_if(publishedLists.begin(), publishedLists.end(),
                        [&](const CatalogList &list) { return list.pubkey == pubkey; });
                    if (selected != publishedLists.end()) {
                        if (!selected->name.empty()) rememberListName(path, pubkey, selected->name);
                        rememberListDescription(path, pubkey, selected->description);
                    }
                }
            }
            auto action = [&](const std::string &label, const std::string &id) {
                files.emplace_back(label, virtualPath(context, {".p2play", "action", id, pubkey}),
                                   c2d::Io::Type::File, 0);
            };
            action(pplay::tr("Refresh list"), "refresh-list");
            if (!status.contains("name")) {
                const auto net = status.value("net", json::object());
                const bool pending = net.is_object() && net.value("wanted", json(false)) == true;
                const auto error = net.is_object() ? net.value("error", json()) : json();
                const int peerHints = net.is_object() ? net.value("peer_hints", 0) : 0;
                const std::string peerHintSummary =
                    pplay::tr("Peer hints") + ": " + std::to_string(peerHints);
                if (error.is_string() && !error.get<std::string>().empty()) {
                    action(pplay::tr("Retry subscription") + ": " + error.get<std::string>() +
                           " · " + peerHintSummary, "retry-list");
                } else if (pending) {
                    action(pplay::tr("Waiting for list manifest…") + " · " + peerHintSummary, "refresh-list");
                } else {
                    action(pplay::tr("Subscribe (manifest first)") + " · " + peerHintSummary, "subscribe");
                }
                return files;
            }
            const bool meta = status.value("type", std::string("catalog")) == "meta";
            if (!status.value("own", false)) {
                if (!meta) {
                    action(pplay::tr("Choose shards…"), "catalog-shards");
                    action(pplay::tr("Catalog download limit…"), "catalog-budget");
                }
                action(pplay::tr("Unsubscribe…"), "unsubscribe");
            }
            if (!meta) {
                action(pplay::tr("Search this list…"), "search-list");
                files.push_back(directory(pplay::tr("Browse torrents"),
                    virtualPath(context, {".p2play", "list", pubkey, "torrents"})));
            }
            if (status.value("type", std::string("catalog")) == "meta") {
                const json items = status.value("items", json::array());
                if (!items.is_array()) {
                    fail("P2Play meta-list response is invalid");
                    return files;
                }
                for (const auto &item : items) {
                    if (!item.is_object() || !item.value("pubkey", json()).is_string()) {
                        continue;
                    }
                    const std::string child = item["pubkey"].get<std::string>();
                    const std::string annotation = item.value("annotation", child.substr(0, 12));
                    const bool enabled = item.value("enabled", false);
                    files.push_back(directory((enabled ? "" : "[disabled] ") + annotation,
                                              virtualPath(context, {".p2play", enabled ? "list" : "disabled", child})));
                }
                return files;
            }
            return files;
        }
        fail("Unknown P2Play virtual path");
        return files;
    }

    std::string toStreamUrl(const std::string &input) {
        const std::string &path = input;
        const std::string context = rootOf(path);
        if (context.empty()) {
            return input;
        }
        const std::string relative = relativeOf(context, path);
        const auto parts = splitPath(relative);
        if (parts.size() < 6 || parts[0] != ".p2play" || parts[1] != "file") {
            return input;
        }
        const std::string root = cleanRoot(context);
        std::string torrentHash, index;
        auto isIndex = [](const std::string &value) {
            return !value.empty() && value.size() <= 9 &&
                   std::all_of(value.begin(), value.end(), [](unsigned char c) { return std::isdigit(c) != 0; });
        };
        if ((parts[2] == "library" || parts[2] == "progress" || parts[2] == "direct") && isIndex(parts[4])) {
            torrentHash = parts[3];
            index = parts[4];
        } else if (isIndex(parts[3])) {
            torrentHash = parts[2];
            index = parts[3];
        } else {
            torrentHash = parts[3];
            index = parts[4];
        }
        if (torrentHash.empty() || index.empty()) {
            return input;
        }
        const int timeout = pplay::Io::get() != nullptr ? pplay::Io::get()->networkTimeout(path) : 15;
        std::string failure;
        if (!verifyServer(root, context, timeout, &failure)) {
            pplay::Utility::log(pplay::Utility::LogLevel::Error, failure);
            return input;
        }
        const std::string token = streamToken(root, context, timeout);
        std::string url = root + "api/v1/torrents/" + pplay::Http::escape(torrentHash) +
                          "/files/" + index + "/stream";
        if (!token.empty()) url += "?token=" + pplay::Http::escape(token);
        return pplay::Http::normalize(url);
    }

    bool getLibrary(const std::string &contextPath, int timeout, std::vector<LibraryTorrent> *torrents,
                    std::string *error, const LibraryQuery &query, int *total) {
        if (!torrents || !error) return false;
        torrents->clear(); error->clear();
        if (total != nullptr) *total = 0;
        const std::string context = rootOf(contextPath);
        if (context.empty()) { *error = "P2Play network path is invalid"; return false; }
        if (query.sort != "date" && query.sort != "title" && query.sort != "size") {
            *error = "P2Play library sort must be date, title or size";
            return false;
        }
        if (query.order != "asc" && query.order != "desc") {
            *error = "P2Play library order must be asc or desc";
            return false;
        }
        if (query.offset < 0 || query.limit < 1 || query.limit > 1000) {
            *error = "P2Play library paging values are out of range";
            return false;
        }
        std::string route = "/api/v1/library/torrents?sort=" + pplay::Http::escape(query.sort) +
                            "&order=" + pplay::Http::escape(query.order) +
                            "&offset=" + std::to_string(query.offset) +
                            "&limit=" + std::to_string(query.limit);
        if (!query.query.empty()) route += "&q=" + pplay::Http::escape(query.query);
        if (!query.marks.empty()) route += "&mark=" + pplay::Http::escape(query.marks);
        json answer;
        if (!apiJson(cleanRoot(context), context, route, "GET", noBody(), timeout, &answer, error)) return false;
        const json *items = nullptr;
        if (!answer.is_object() || !arrayAt(answer, "items", &items)) {
            *error = "P2Play v1 library response has no items array";
            return false;
        }
        if (total != nullptr) {
            const auto count = answer.find("total");
            if (count == answer.end() || !count->is_number_integer()) {
                *error = "P2Play v1 library response has no valid total";
                return false;
            }
            const int64_t value = count->get<int64_t>();
            if (value < 0 || value > std::numeric_limits<int>::max()) {
                *error = "P2Play v1 library total is out of range";
                return false;
            }
            *total = static_cast<int>(value);
        }
        std::map<std::string, bool> observedStates;
        std::map<std::string, double> observedRates, observedUploadRates;
        for (const auto &item : *items) {
            if (!item.is_object() || !item.value("hash", json()).is_string()) continue;
            LibraryTorrent t;
            t.hash = item["hash"].get<std::string>();
            t.title = item.value("title", std::string("Untitled"));
            const auto marksField = item.find("marks");
            if (marksField != item.end() && (marksField->is_array() || marksField->is_string())) {
                t.marks = pplay::P2PlayMarks::fromJson<json>(*marksField);
            } else {
                t.marks = pplay::P2PlayMarks::fromJson<json>(item.value("category", json()));
            }
            t.imdbRating = item.value("imdb_rating", 0.0);
            t.imdbVotes = item.value("imdb_votes", int64_t(0));
            t.kinopoiskRating = item.value("kinopoisk_rating", 0.0);
            t.kinopoiskVotes = item.value("kinopoisk_votes", int64_t(0));
            t.metadataUpdated = item.value("metadata_updated", int64_t(0));
            const json tags = item.value("tags", json::array());
            if (tags.is_array()) {
                for (const auto &tag : tags) if (tag.is_string()) t.tags.push_back(tag.get<std::string>());
            }
            t.size = item.value("size", int64_t(0));
            if (item.value("added_at", json()).is_number_integer()) t.addedAt = item["added_at"].get<int64_t>();
            const auto state = item.find("state");
            t.active = state != item.end() && state->is_number_integer() &&
                       pplay::P2PlayActivity::isActiveState(state->get<int>());
            if (!t.hash.empty()) {
                std::string normalized = t.hash;
                std::transform(normalized.begin(), normalized.end(), normalized.begin(),
                               [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
                observedStates[normalized] = t.active;
                const auto rate = item.find("download_speed");
                if (rate != item.end() && rate->is_number()) {
                    const double bytesPerSecond = rate->get<double>();
                    if (std::isfinite(bytesPerSecond) && bytesPerSecond >= 0) {
                        observedRates[normalized] = bytesPerSecond;
                    }
                }
                const auto uploadRate = item.find("upload_speed");
                if (uploadRate != item.end() && uploadRate->is_number()) {
                    const double bytesPerSecond = uploadRate->get<double>();
                    if (std::isfinite(bytesPerSecond) && bytesPerSecond >= 0) {
                        observedUploadRates[normalized] = bytesPerSecond;
                    }
                }
                torrents->push_back(std::move(t));
            }
        }

        // A complete, unfiltered first page is authoritative. Filtered/paged views
        // only update the hashes they returned, so they cannot erase unseen active rows.
        bool completeSnapshot = query.query.empty() && query.marks.empty() &&
                                query.offset == 0 && query.limit >= 1000;
        const auto totalField = answer.find("total");
        completeSnapshot = completeSnapshot && totalField != answer.end() &&
                           totalField->is_number_integer() && totalField->get<size_t>() == items->size();
        const std::string cacheKey = accountKey(cleanRoot(context), contextPath);
        g_activeLibraryCache.observe(cacheKey, observedStates, completeSnapshot);
        g_activeLibraryCache.observeRates(cacheKey, observedRates, completeSnapshot);
        g_activeLibraryCache.observeUploadRates(cacheKey, observedUploadRates, completeSnapshot);
        return true;
    }

    bool getLibraryMarks(const std::string &contextPath, int timeout, std::vector<std::string> *marks,
                              std::string *error) {
        if (!marks || !error) return false;
        marks->clear(); error->clear();
        const std::string context = rootOf(contextPath);
        if (context.empty()) { *error = "P2Play network path is invalid"; return false; }
        json answer;
        if (!apiJson(cleanRoot(context), context, "/api/v1/library/marks", "GET", noBody(),
                     timeout, &answer, error)) return false;
        const json *values = nullptr;
        if (!answer.is_object() || (!arrayAt(answer, "marks", &values) && !arrayAt(answer, "categories", &values))) {
            *error = "P2Play v1 library marks response has no marks array";
            return false;
        }
        for (const auto &value : *values) {
            if (value.is_string() && !value.get<std::string>().empty()) marks->push_back(value.get<std::string>());
        }
        return true;
    }

    bool updateTorrent(const std::string &contextPath, const std::string &hash,
                       const std::string &title, bool updateTitle,
                       const std::string &marks, bool updateMarks,
                       int timeout, std::string *error) {
        if (!error || hash.empty() || (!updateTitle && !updateMarks)) return false;
        error->clear();
        const std::string context = rootOf(contextPath);
        if (context.empty()) { *error = "P2Play network path is invalid"; return false; }
        json body = json::object();
        if (updateTitle) body["title"] = title;
        if (updateMarks) body["marks"] = pplay::P2PlayMarks::toJsonArray<json>(marks);
        json answer;
        return apiJson(cleanRoot(context), context, "/api/v1/torrents/" + pplay::Http::escape(hash),
                       "PUT", body, timeout, &answer, error);
    }

    bool getMetadataSuggestions(const std::string &contextPath, const std::string &title,
                                int timeout, std::vector<MetadataSuggestion> *suggestions,
                                std::string *error) {
        if (!suggestions || !error) return false;
        suggestions->clear(); error->clear();
        if (title.size() < 2 || title.size() > 160) {
            *error = "Original title must contain between 2 and 160 characters";
            return false;
        }
        const std::string context = rootOf(contextPath);
        if (context.empty()) { *error = "P2Play network path is invalid"; return false; }
        json answer;
        if (!apiJson(cleanRoot(context), context, "/api/v1/metadata/suggest", "POST",
                     json{{"title", title}}, timeout, &answer, error)) return false;
        const json values = answer.value("results", json::array());
        if (!values.is_array()) { *error = "P2Play returned an invalid suggestion list"; return false; }
        for (const auto &value : values) {
            if (!value.is_object() || !value.value("title", json()).is_string() ||
                !value.value("id", json()).is_string()) continue;
            MetadataSuggestion item;
            item.title = value["title"].get<std::string>();
            item.id = value["id"].get<std::string>();
            if (value.value("year", json()).is_number_integer()) item.year = value["year"].get<int>();
            if (!item.title.empty() && item.id.rfind("tt", 0) == 0) suggestions->push_back(std::move(item));
        }
        return true;
    }

    bool updateTorrentProviderMetadata(const std::string &contextPath, const std::string &hash,
                                       const std::string &originalTitle, const std::string &imdbId,
                                       int timeout, std::string *error) {
        if (!error) return false;
        error->clear();
        if (hash.empty() || originalTitle.empty() || originalTitle.size() > 256 ||
            imdbId.size() < 3 || imdbId.size() > 96 || imdbId.rfind("tt", 0) != 0 ||
            !std::all_of(imdbId.begin() + 2, imdbId.end(),
                         [](unsigned char ch) { return std::isdigit(ch) != 0; })) {
            *error = "A valid original title and IMDb ID are required";
            return false;
        }
        const std::string context = rootOf(contextPath);
        if (context.empty()) { *error = "P2Play network path is invalid"; return false; }
        const std::string route = "/api/v1/torrents/" + pplay::Http::escape(hash);
        json current;
        if (!apiJson(cleanRoot(context), context, route, "GET", noBody(), timeout, &current, error)) return false;
        const json torrent = current.value("torrent", json::object());
        const json sourceTags = torrent.value("tags", json::array());
        if (!sourceTags.is_array()) { *error = "P2Play returned invalid torrent tags"; return false; }
        json tags = json::array();
        for (const auto &tag : sourceTags) {
            if (!tag.is_string()) continue;
            P2PlayIdentifierTag::Identifier identifier;
            if (P2PlayIdentifierTag::parseIdentifierTag(tag.get<std::string>(), &identifier) &&
                identifier.provider == "imdb") continue;
            tags.push_back(tag);
        }
        std::string normalizedId = imdbId;
        std::transform(normalizedId.begin(), normalizedId.end(), normalizedId.begin(),
                       [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
        tags.push_back("id:imdb:" + normalizedId);
        json updated;
        if (!apiJson(cleanRoot(context), context, route, "PUT",
                     json{{"original_title", originalTitle}, {"tags", tags}},
                     timeout, &updated, error)) return false;
        return true;
    }

    bool deleteTorrent(const std::string &contextPath, const std::string &hash, int timeout, std::string *error) {
        if (!error) return false;
        error->clear();
        const std::string context = rootOf(contextPath);
        if (context.empty()) { *error = "P2Play network path is invalid"; return false; }
        json answer;
        return apiJson(cleanRoot(context), context, "/api/v1/torrents/" + pplay::Http::escape(hash),
                       "DELETE", json::object(), timeout, &answer, error);
    }

    bool deleteTorrentPoster(const std::string &contextPath, const std::string &hash,
                             int timeout, std::string *error) {
        if (error == nullptr) return false;
        error->clear();
        const std::string context = rootOf(contextPath);
        if (context.empty() || !pplay::P2PlayListUi::isTorrentHash(hash)) {
            *error = "P2Play torrent path or infohash is invalid";
            return false;
        }
        json answer;
        return apiJson(cleanRoot(context), context,
                       "/api/v1/torrents/" + pplay::Http::escape(hash) + "/poster",
                       "DELETE", json::object(), timeout, &answer, error);
    }

    bool addTorrentFile(const std::string &contextPath, const std::string &localFilePath, int timeout,
                        TorrentInfo *torrent, std::string *error) {
        if (!torrent || !error || localFilePath.empty()) return false;
        error->clear();
        const std::string context = rootOf(contextPath);
        if (context.empty()) { *error = "P2Play network path is invalid"; return false; }

        std::ifstream input(localFilePath, std::ios::binary);
        if (!input) { *error = "Could not open the selected .torrent file"; return false; }
        input.seekg(0, std::ios::end);
        const std::streamoff size = input.tellg();
        if (size <= 0) { *error = "The selected .torrent file is empty or unreadable"; return false; }
        // Leave room for multipart headers and fields under the core's 16 MiB HTTP body limit.
        if (size > 15 * 1024 * 1024) { *error = "The .torrent file must be smaller than 15 MiB"; return false; }
        input.seekg(0, std::ios::beg);
        std::string bytes((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
        if (bytes.size() != static_cast<size_t>(size)) { *error = "Could not read the complete .torrent file"; return false; }

        std::string filename = localFilePath.substr(localFilePath.find_last_of("/\\") == std::string::npos
                                                         ? 0 : localFilePath.find_last_of("/\\") + 1);
        for (char &ch : filename) {
            const unsigned char value = static_cast<unsigned char>(ch);
            if (ch == '"' || ch == '\\' || value < 0x20 || value == 0x7f) ch = '_';
        }
        if (filename.empty()) filename = "upload.torrent";

        const std::string boundary = "pplay-" +
            std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
        std::string body;
        body.reserve(bytes.size() + 512);
        body += "--" + boundary + "\r\n";
        body += "Content-Disposition: form-data; name=\"file\"; filename=\"" + filename + "\"\r\n";
        body += "Content-Type: application/x-bittorrent\r\n\r\n";
        body.append(bytes);
        body += "\r\n--" + boundary + "--\r\n";

        json answer;
        if (!apiBody(cleanRoot(context), context, "/api/v1/torrents", "POST", body,
                     "multipart/form-data; boundary=" + boundary, timeout, &answer, error,
                     16u * 1024u * 1024u)) return false;
        const json card = answer.value("torrent", json::object());
        const std::string hash = card.value("hash", std::string());
        if (hash.empty()) { *error = "P2Play did not return a torrent hash after the file upload"; return false; }

        const std::string route = "/api/v1/torrents/" + pplay::Http::escape(hash);
        for (int attempt = 0; attempt < 40; ++attempt) {
            json response;
            if (!apiJson(cleanRoot(context), context, route, "GET", noBody(), timeout, &response, error)) return false;
            const json details = response.value("details", json::object());
            if (parseTorrentInfo(details, torrent)) return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(500));
        }
        *error = "P2Play torrent metadata did not become available after upload";
        return false;
    }

    bool setFileViewed(const std::string &filePath, bool viewed, int timeout, std::string *error) {
        if (!error) return false;
        if (!isLibraryFilePath(filePath)) { *error = "P2Play viewed state is available only for library files"; return false; }
        std::string context, root, hash; int index = -1;
        if (!fileAddressOf(filePath, &context, &root, &hash, &index, error)) return false;
        json answer; const json body = {{"viewed", viewed}};
        return apiJson(root, context, "/api/v1/torrents/" + pplay::Http::escape(hash) + "/files/" + std::to_string(index) + "/viewed", "PUT", body, timeout, &answer, error);
    }

    bool getFileProgress(const std::string &filePath, int timeout, PlaybackProgress *progress, std::string *error) {
        if (!progress || !error) return false;
        if (!isLibraryFilePath(filePath)) { *error = "P2Play progress is available only for library files"; return false; }
        *progress = PlaybackProgress();
        std::string hash; int index = -1;
        if (!libraryFileIdentity(filePath, &hash, &index)) {
            *error = "P2Play progress is available only for library files";
            return false;
        }
        std::map<int, PlaybackProgress> all;
        if (!getTorrentFileProgress(filePath, timeout, &all, error)) return false;
        const auto found = all.find(index);
        if (found != all.end()) *progress = found->second;
        return true;
    }

    bool resetFileProgress(const std::string &filePath, int timeout, std::string *error) {
        if (!error) return false;
        if (!isLibraryFilePath(filePath)) { *error = "P2Play progress is available only for library files"; return false; }
        std::string context, root, hash; int index = -1;
        if (!fileAddressOf(filePath, &context, &root, &hash, &index, error)) return false;
        json answer;
        return apiJson(root, context, "/api/v1/torrents/" + pplay::Http::escape(hash) + "/files/" +
                       std::to_string(index) + "/progress", "DELETE", json::object(), timeout, &answer, error);
    }

    bool setFileProgress(const std::string &filePath, double position, double duration, int timeout, std::string *error) {
        if (!error) return false;
        if (!isLibraryFilePath(filePath)) { *error = "P2Play progress is available only for library files"; return false; }
        std::string context, root, hash; int index = -1;
        if (!fileAddressOf(filePath, &context, &root, &hash, &index, error)) return false;
        if (position < 0 || duration < 0) { *error = "P2Play progress values must not be negative"; return false; }
        json answer;
        const json body = {{"position", position}, {"duration", duration}};
        return apiJson(root, context, "/api/v1/torrents/" + pplay::Http::escape(hash) + "/files/" +
                       std::to_string(index) + "/progress", "PUT", body, timeout, &answer, error);
    }

    bool getHistory(const std::string &contextPath, int timeout, std::vector<HistoryEntry> *history,
                    std::string *error) {
        if (history == nullptr || error == nullptr) return false;
        history->clear();
        error->clear();
        const std::string context = rootOf(contextPath);
        if (context.empty()) {
            *error = "P2Play network path is invalid";
            return false;
        }
        json answer;
        if (!apiJson(cleanRoot(context), context, "/api/v1/history", "GET", noBody(), timeout, &answer, error)) {
            return false;
        }
        const json *items = nullptr;
        if (!answer.is_object() || !arrayAt(answer, "history", &items)) {
            *error = "P2Play history response has no history array";
            return false;
        }
        for (const auto &item : *items) {
            if (!item.is_object() || !item.value("hash", json()).is_string() ||
                !item.value("file_index", json()).is_number_integer() ||
                !item.value("file_name", json()).is_string()) continue;
            HistoryEntry entry;
            entry.hash = item["hash"].get<std::string>();
            entry.fileIndex = item["file_index"].get<int>();
            entry.fileName = item["file_name"].get<std::string>();
            if (entry.hash.empty() || entry.fileIndex < 0 || entry.fileName.empty()) continue;
            if (item.value("title", json()).is_string()) entry.title = item["title"].get<std::string>();
            if (item.value("updated_at", json()).is_string()) entry.updatedAt = item["updated_at"].get<std::string>();
            if (item.value("position", json()).is_number()) entry.position = item["position"].get<double>();
            if (item.value("duration", json()).is_number()) entry.duration = item["duration"].get<double>();
            if (!std::isfinite(entry.position) || !std::isfinite(entry.duration) ||
                entry.position < 0 || entry.duration < 0) continue;
            entry.viewed = item.value("viewed", false);
            history->push_back(std::move(entry));
        }
        return true;
    }

    bool getCurrentUserRank(const std::string &contextPath, int timeout, int *rank, std::string *error) {
        if (rank == nullptr || error == nullptr) return false;
        *rank = 0;
        error->clear();
        const std::string context = rootOf(contextPath);
        if (context.empty()) {
            *error = "P2Play network path is invalid";
            return false;
        }
        json current;
        if (!apiJson(cleanRoot(context), context, "/api/v1/auth/me", "GET", noBody(), timeout, &current, error))
            return false;
        if (!current.is_object() || !current.value("rank", json()).is_number_integer()) {
            *error = "P2Play current-user response has no rank";
            return false;
        }
        *rank = current["rank"].get<int>();
        return true;
    }

    bool getUsers(const std::string &contextPath, int timeout, std::vector<ServerUser> *users,
                  int *actorRank, std::string *error) {
        if (users == nullptr || actorRank == nullptr || error == nullptr) return false;
        users->clear();
        *actorRank = 0;
        error->clear();
        const std::string context = rootOf(contextPath);
        if (context.empty()) {
            *error = "P2Play network path is invalid";
            return false;
        }
        const std::string root = cleanRoot(context);
        if (!getCurrentUserRank(contextPath, timeout, actorRank, error)) return false;

        json answer;
        if (!apiJson(root, context, "/api/v1/users", "GET", noBody(), timeout, &answer, error)) return false;
        const json *items = nullptr;
        if (!answer.is_object() || !arrayAt(answer, "users", &items)) {
            *error = "P2Play user response has no users array";
            return false;
        }
        for (const auto &item : *items) {
            if (!item.is_object() || !item.value("id", json()).is_string() ||
                !item.value("username", json()).is_string() ||
                !item.value("rank", json()).is_number_integer()) continue;
            ServerUser user;
            user.id = item["id"].get<std::string>();
            user.username = item["username"].get<std::string>();
            user.rank = item["rank"].get<int>();
            user.banned = item.value("is_banned", false);
            if (!user.id.empty() && !user.username.empty()) users->push_back(std::move(user));
        }
        return true;
    }

    bool getEngineSettings(const std::string &contextPath, int timeout, EngineSettings *settings,
                           std::string *error) {
        if (!settings || !error) return false;
        *settings = EngineSettings();
        error->clear();
        const std::string context = rootOf(contextPath);
        if (context.empty()) { *error = "P2Play network path is invalid"; return false; }
        json answer;
        if (!apiJson(cleanRoot(context), context, "/api/v1/settings", "GET", noBody(), timeout, &answer, error)) return false;
        const json values = answer.value("settings", json::object());
        if (!values.is_object()) { *error = "P2Play settings response is invalid"; return false; }
        auto integer64 = [&](const char *key, int64_t &target) {
            if (values.contains(key) && values[key].is_number_integer()) target = values[key].get<int64_t>();
        };
        auto integer = [&](const char *key, int &target) {
            if (values.contains(key) && values[key].is_number_integer()) {
                const int64_t value = values[key].get<int64_t>();
                if (value >= std::numeric_limits<int>::min() && value <= std::numeric_limits<int>::max())
                    target = static_cast<int>(value);
            }
        };
        auto boolean = [&](const char *key, bool &target) {
            if (values.contains(key) && values[key].is_boolean()) target = values[key].get<bool>();
        };
        integer64("CacheSize", settings->cacheSize);
        integer("CacheTtlDays", settings->cacheTtlDays);
        integer("ReaderReadAHead", settings->readAhead);
        integer("PreloadCache", settings->preloadCache);
        integer64("DiskCacheSize", settings->diskCacheSize);
        integer("TorrentDisconnectTimeout", settings->disconnectTimeout);
        integer("ConnectionsLimit", settings->connectionsLimit);
        integer("DownloadRateLimit", settings->downloadRateLimit);
        integer("UploadRateLimit", settings->uploadRateLimit);
        integer("PeersListenPort", settings->listenPort);
        boolean("UseDisk", settings->useDisk);
        boolean("DiskCacheEnabled", settings->diskCacheEnabled);
        boolean("DisableMeshDirectory", settings->disableMeshDirectory);
        boolean("DisableUpload", settings->disableUpload);
        boolean("DisableTCP", settings->disableTcp);
        boolean("DisableUTP", settings->disableUtp);
        boolean("DisableDHT", settings->disableDht);
        boolean("DisablePEX", settings->disablePex);
        boolean("EnableIPv6", settings->enableIpv6);
        boolean("EnableLPD", settings->enableLsd);
        boolean("LPDIPv6", settings->enableLsdIpv6);
        boolean("ForceEncrypt", settings->forceEncrypt);
        boolean("AllowPrivateDhtNodes", settings->allowPrivateDhtNodes);
        boolean("DisableUPNP", settings->disableUpnp);
        if (values.contains("PublisherProxy") && values["PublisherProxy"].is_object()) {
            const json proxy = values["PublisherProxy"];
            settings->proxyEnabled = proxy.value("Enabled", false);
            if (proxy.contains("Host") && proxy["Host"].is_string())
                settings->proxyHost = proxy["Host"].get<std::string>();
            if (proxy.contains("Port") && proxy["Port"].is_number_integer())
                settings->proxyPort = proxy["Port"].get<int>();
            settings->proxyCredentialsSet = proxy.value("CredentialsSet", false);
        }
        boolean("CoverFiles", settings->coverFiles);
        boolean("CoverEmbedded", settings->coverEmbedded);
        boolean("CoverProbe", settings->coverProbe);
        if (values.contains("CoverMode") && values["CoverMode"].is_string()) {
            const std::string mode = values["CoverMode"].get<std::string>();
            if (mode == "all" || mode == "library" || mode == "off") settings->coverMode = mode;
        }
        if (values.contains("TorrentsSavePath") && values["TorrentsSavePath"].is_string())
            settings->savePath = values["TorrentsSavePath"].get<std::string>();
        if (values.contains("P2PDhtBootstrap") && values["P2PDhtBootstrap"].is_string())
            settings->dhtBootstrap = values["P2PDhtBootstrap"].get<std::string>();
        return true;
    }

    bool setEngineSetting(const std::string &contextPath, const std::string &key,
                          const std::string &valueJson, int timeout, bool *restartRequired,
                          std::string *error) {
        if (!error || !restartRequired) return false;
        error->clear();
        *restartRequired = false;
        const std::string context = rootOf(contextPath);
        if (context.empty()) { *error = "P2Play network path is invalid"; return false; }
        const json value = json::parse(valueJson, nullptr, false);
        if (value.is_discarded()) { *error = "Invalid P2Play setting value"; return false; }
        json answer;
        const json body = {{"settings", {{key, value}}}};
        if (!apiJson(cleanRoot(context), context, "/api/v1/settings", "PUT", body, timeout, &answer, error))
            return false;
        *restartRequired = answer.value("restart_required", false);
        return true;
    }

    bool createUser(const std::string &contextPath, const std::string &username, const std::string &password,
                    int rank, int timeout, std::string *error) {
        if (error == nullptr) return false;
        error->clear();
        const std::string context = rootOf(contextPath);
        if (context.empty()) { *error = "P2Play network path is invalid"; return false; }
        json answer;
        const json body = {{"username", username}, {"password", password}, {"rank", rank}};
        return apiJson(cleanRoot(context), context, "/api/v1/users", "POST", body, timeout, &answer, error);
    }

    bool updateUserPassword(const std::string &contextPath, const std::string &userId,
                            const std::string &password, int timeout, std::string *error) {
        if (error == nullptr) return false;
        error->clear();
        const std::string context = rootOf(contextPath);
        if (context.empty()) { *error = "P2Play network path is invalid"; return false; }
        json answer;
        const json body = {{"password", password}};
        return apiJson(cleanRoot(context), context, "/api/v1/users/" + pplay::Http::escape(userId),
                       "PUT", body, timeout, &answer, error);
    }

    bool setUserRank(const std::string &contextPath, const std::string &userId,
                     int rank, int timeout, std::string *error) {
        if (error == nullptr) return false;
        error->clear();
        const std::string context = rootOf(contextPath);
        if (context.empty()) { *error = "P2Play network path is invalid"; return false; }
        json answer;
        const json body = {{"rank", rank}};
        return apiJson(cleanRoot(context), context, "/api/v1/users/" + pplay::Http::escape(userId) + "/rank",
                       "POST", body, timeout, &answer, error);
    }

    bool deleteUser(const std::string &contextPath, const std::string &userId,
                    int timeout, std::string *error) {
        if (error == nullptr) return false;
        error->clear();
        const std::string context = rootOf(contextPath);
        if (context.empty()) { *error = "P2Play network path is invalid"; return false; }
        json answer;
        return apiJson(cleanRoot(context), context, "/api/v1/users/" + pplay::Http::escape(userId),
                       "DELETE", json::object(), timeout, &answer, error);
    }

    void forgetFailures() {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_sessions.clear();
        g_verifiedServers.clear();
        g_torrents.clear();
        // Public list names/descriptions survive session resets; breadcrumbs and
        // Details must not depend on which network/module was selected most recently.
    }

} // namespace pplay::P2Play
