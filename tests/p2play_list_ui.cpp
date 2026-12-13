#include "p2play_list_ui.h"
#include "p2play_identifier_tag.h"
#include "p2play_media_selection.h"

#include <cassert>
#include <iostream>
#include <limits>
#include <vector>

int main() {
    using namespace pplay::P2PlayListUi;
    namespace P2PlayIdentifierTag = pplay::P2PlayIdentifierTag;
    namespace P2PlayCategoryTag = pplay::P2PlayCategoryTag;
    namespace P2PlayMediaSelection = pplay::P2PlayMediaSelection;
    static_assert(kTorrentBrowseLimit == 300, "the lazy list preview uses 300 records");

    assert(holdersIncludingLocal(0, false) == 0);
    assert(holdersIncludingLocal(0, true) == 1);
    assert(holdersIncludingLocal(7, false) == 7);
    assert(holdersIncludingLocal(7, true) == 8);
    assert(holdersIncludingLocal(-5, true) == 1);
    assert(holdersIncludingLocal(std::numeric_limits<int>::max(), true) ==
           std::numeric_limits<int>::max());
    assert(formatHolderCount(0, false, "holders") == "holders: 0");
    assert(formatHolderCount(7, true, "holders") == "holders: 8");
    assert(formatListLabel("SuperList", 0, true, "holders") == "SuperList (holders: 1)");
    assert(formatListLabel("SuperList", 0, false, "holders") == "SuperList (holders: 0)");

    const auto defaultShards = defaultSubscriptionShards();
    assert((defaultShards == std::vector<std::string>{"*", "!anime"}));
    assert(allShardsRequested(defaultShards));
    assert(shardRequested(defaultShards, "movies"));
    assert(shardRequested(defaultShards, "books"));
    assert(shardRequested(defaultShards, "my-future-shard"));
    assert(!shardRequested(defaultShards, "anime"));

    auto editableShards = defaultShards;
    toggleShardSelection(editableShards, "anime");
    assert(shardRequested(editableShards, "anime"));
    toggleShardSelection(editableShards, "anime");
    assert(!shardRequested(editableShards, "anime"));
    toggleShardSelection(editableShards, "books");
    assert(!shardRequested(editableShards, "books"));
    assert(shardRequested(editableShards, "movies"));
    toggleAllShards(editableShards);
    assert(editableShards.empty());
    assert(!allShardsRequested(editableShards));
    assert(!shardRequested(editableShards, "movies"));
    toggleAllShards(editableShards);
    assert(allShardsRequested(editableShards));
    assert(shardRequested(editableShards, "custom"));

    editableShards = {"movies"};
    assert(shardRequested(editableShards, "movies"));
    assert(!shardRequested(editableShards, "anime"));
    toggleShardSelection(editableShards, "anime");
    assert(shardRequested(editableShards, "anime"));

    const std::string key(64, 'a');
    assert(catalogListKeyForName({".p2play", "list", key}) == key);
    assert(catalogListKeyForName({".p2play", "list", "not-a-key"}).empty());
    assert(catalogListKeyForName({".p2play", "lists", key}).empty());
    assert(catalogListKeyForName({".p2play", "list", key, "torrents"}).empty());
    assert(isTorrentBrowsePath({".p2play", "list", key, "torrents"}));
    assert(!isTorrentBrowsePath({".p2play", "list", key}));
    assert(!isTorrentBrowsePath({".p2play", "list", key, "torrents", "nested"}));
    assert(!isTorrentBrowsePath({".p2play", "list", "not-a-key", "torrents"}));
    assert(!isTorrentBrowsePath({".p2play", "lists", key, "torrents"}));

    assert(isTorrentHash(std::string(40, 'a')));
    assert(isTorrentHash(std::string(64, 'B')));
    assert(!isTorrentHash("not-a-hash"));
    assert(catalogRecordHash("hash-value", "legacy-ih") == "hash-value");
    assert(catalogRecordHash("", "legacy-ih") == "legacy-ih");

    assert(P2PlayMediaSelection::singleVideoFileIndex(
        {"Subs/film.srt", "Audio/film.mka", "film.mkv"}) == 2);
    assert(P2PlayMediaSelection::singleVideoFileIndex(
        {"film.mkv", "film-part2.mp4", "film.srt"}) == -1);
    assert(P2PlayMediaSelection::singleVideoFileIndex(
        {"film.srt", "film.flac"}) == -1);
    assert(P2PlayMediaSelection::singleVideoFileIndex(
        {"film.mkv"}) == 0);

    assert(catalogTagTranslationKey("movies") == "Movies");
    assert(catalogTagTranslationKey("MovieUHD") == "Movies UHD");
    assert(catalogTagTranslationKey("series") == "Series");
    assert(catalogTagTranslationKey("CartoonMovie") == "Cartoon Movies");
    assert(catalogTagTranslationKey("cartoonseries") == "Cartoon Series");
    assert(catalogTagTranslationKey("  CARTOONMOVIE  ") == "Cartoon Movies");
    assert(catalogTagTranslationKey("cartoons") == "Cartoons");
    assert(catalogTagTranslationKey("DocMovie") == "Documentary Movies");
    assert(catalogTagTranslationKey("DocSeries") == "Documentary Series");
    assert(catalogTagTranslationKey("documentaries") == "Documentaries");
    assert(catalogTagTranslationKey("tv") == "TV");
    assert(catalogTagTranslationKey("Music") == "Music");
    assert(catalogTagTranslationKey("Other") == "Other");
    assert(catalogTagTranslationKey("My custom shelf") == "My custom shelf");

    const auto tags = visibleCatalogTags({"category:Sci-Fi", "category:sci-fi", "category:Drama",
                                          "Drama", "imdb:tt0133093", "id:imdb:tt12",
                                          "kp:99", "id:imdb:tt0133093", "id:tmdb:movie-42",
                                          "category: trailing" });
    assert(tags.size() == 2);
    assert(tags[0] == "Drama");
    assert(tags[1] == "Sci-Fi");

    P2PlayIdentifierTag::Identifier identifier;
    assert(P2PlayIdentifierTag::parseIdentifierTag("id:imdb:tt0133093", &identifier));
    assert(identifier.provider == "imdb" && identifier.value == "tt0133093");
    assert(P2PlayIdentifierTag::parseIdentifierTag("id:imdb:tt12", &identifier));
    assert(identifier.provider == "imdb" && identifier.value == "tt12");
    assert(P2PlayIdentifierTag::parseIdentifierTag("id:tmdb:movie-42", &identifier));
    assert(identifier.provider == "tmdb" && identifier.value == "movie-42");
    assert(!P2PlayIdentifierTag::parseIdentifierTag("kp:301", &identifier));
    assert(!P2PlayIdentifierTag::parseIdentifierTag("IMDB:tt0133093", &identifier));
    assert(P2PlayIdentifierTag::isIdentifierTag("id:tmdb:movie-42"));
    assert(!P2PlayIdentifierTag::isIdentifierTag("imdb:tt0133093"));
    assert(!P2PlayIdentifierTag::isIdentifierTag("Drama"));
    assert(P2PlayCategoryTag::parseCategoryTag("category:Drama", &identifier.value));
    assert(identifier.value == "Drama");
    assert(!P2PlayCategoryTag::parseCategoryTag("Drama"));
    assert(!P2PlayCategoryTag::parseCategoryTag("category: leading"));
    assert(P2PlayIdentifierTag::firstCategoryTag({"id:imdb:tt0133093", "category:Drama",
                                                   "id:kinopoisk:301"}) == "Drama");
    assert(P2PlayIdentifierTag::firstCategoryTag({"id:imdb:tt0133093"}).empty());

    assert(isAllRecordsPath({".p2play", "search", "all"}));
    assert(!isAllRecordsPath({".p2play", "search"}));
    assert(isTagSearchPath({".p2play", "search", "tag", "drama"}));
    assert(!isTagSearchPath({".p2play", "search", "tag", ""}));
    assert(isTagSearchPath({".p2play", "search", "tag", "drama", "nested"}));
    assert(isTagBrowsePath({".p2play", "tags"}));
    assert(isTagBrowsePath({".p2play", "search", "all"}));
    assert(isTagBrowsePath({".p2play", "search", "tag", "drama"}));
    assert(!isTagBrowsePath({".p2play", "search"}));
    assert(!isTagBrowsePath({".p2play", "results", "some query"}));

    assert(directoryIcon({".p2play", "library"}) == "p2play_library.png");
    assert(directoryIcon({".p2play", "library", std::string(40, 'a'), "Torrent"}) == "file_folder.png");
    assert(directoryIcon({".p2play", "library", std::string(40, 'a'), "Torrent", "Season"}) == "file_folder.png");
    assert(directoryIcon({".p2play", "history"}) == "time.png");
    assert(directoryIcon({".p2play", "search"}) == "p2play_search.png");
    assert(directoryIcon({".p2play", "search", "tag", "drama"}) == "p2play_tags.png");
    assert(directoryIcon({".p2play", "search", "all"}) == "p2play_tags.png");
    assert(directoryIcon({".p2play", "catalogs"}) == "p2play_lists.png");
    assert(directoryIcon({".p2play", "lists"}) == "p2play_lists.png");
    assert(directoryIcon({".p2play", "list", key}) == "p2play_lists.png");
    assert(directoryIcon({".p2play", "result", std::string(40, 'a')}) == "file_folder.png");
    assert(directoryIcon({".p2play", "discover"}) == "p2play_search.png");
    assert(directoryIcon({".p2play", "action", "search-list", key}) == "p2play_search.png");
    assert(directoryIcon({".p2play", "action", "find-lists"}) == "p2play_search.png");
    assert(directoryIcon({".p2play", "action", "add-link"}) == "net_add.png");
    assert(directoryIcon({".p2play", "action", "subscribe", key}) == "p2play_lists.png");
    assert(directoryIcon({".p2play", "list", key, "torrents"}) == "file_folder.png");
    assert(directoryIcon({"ordinary", "path"}).empty());
    assert(isP2PlayRootSentinel({}));
    assert(isP2PlayRootSentinel({".p2play"}));
    assert(!isP2PlayRootSentinel({".p2play", "library"}));
    assert(isP2PlayVirtualDirectory({".p2play", "library"}));
    assert(isP2PlayVirtualDirectory({".p2play", "list", key}));
    assert(!isP2PlayVirtualDirectory({".p2play"}));
    assert(!isP2PlayVirtualDirectory({".p2play", "action", "add-link"}));
    assert(!isP2PlayVirtualDirectory({".p2play", "file", "library"}));

    assert(catalogHashForDetails({".p2play", "result", std::string(40, 'a')}) == std::string(40, 'a'));
    assert(catalogHashForDetails({".p2play", "library", std::string(40, 'b'), "Torrent"}) == std::string(40, 'b'));
    assert(catalogHashForDetails({".p2play", "file", "library", std::string(40, 'c'), "0", "video.mkv"}) == std::string(40, 'c'));
    assert(catalogHashForDetails({".p2play", "file", "direct", std::string(40, 'd'), "1", "video.mkv"}) == std::string(40, 'd'));
    assert(catalogHashForDetails({".p2play", "tags"}) .empty());

    std::cout << "PASS P2Play list UI: lazy browse path, icons, tags, record identity and holder count\n";
}
