#include "details_directory_type.h"

#include <cassert>
#include <iostream>

using pplay::DetailsDirectoryType::Kind;
using pplay::DetailsDirectoryType::p2playDirectory;
using pplay::DetailsDirectoryType::torrServerDirectory;

int main() {
    const std::string v1(40, 'a');
    const std::string v2(64, 'B');

    // P2Play's virtual catalog/library and management pages are service folders.
    assert(p2playDirectory({}) == Kind::Service);
    assert(p2playDirectory({".p2play"}) == Kind::Service);
    assert(p2playDirectory({".p2play", "library"}) == Kind::Service);
    assert(p2playDirectory({".p2play", "progress"}) == Kind::Service);
    assert(p2playDirectory({".p2play", "catalogs"}) == Kind::Service);
    assert(p2playDirectory({".p2play", "list", v2, "torrents"}) == Kind::Service);
    assert(p2playDirectory({".p2play", "result", v1}) == Kind::Service);
    assert(p2playDirectory({".p2play", "action", "remove", v1}) == Kind::Service);

    // Only the actual torrent root is a Torrent; content subdirectories are Directory.
    assert(p2playDirectory({".p2play", "library", v1}) == Kind::Torrent); // compact root path
    assert(p2playDirectory({".p2play", "library", v1, "Example"}) == Kind::Torrent);
    assert(p2playDirectory({".p2play", "library", v2, "Example"}) == Kind::Torrent);
    assert(p2playDirectory({".p2play", "library", v1, "Example", "Season 1"}) == Kind::Directory);
    assert(p2playDirectory({".p2play", "library", v1, "Example", "Season 1", "Disc 1"}) == Kind::Directory);
    assert(p2playDirectory({".p2play", "direct", v1}) == Kind::Torrent);
    assert(p2playDirectory({".p2play", "library", "not-a-hash", "Example"}) == Kind::Service);
    // The P2Play [all files] view is still inside a torrent, not an app service page.
    assert(p2playDirectory({".p2play", "library", v1, "Example", "[all files]"}) == Kind::Directory);
    assert(p2playDirectory({".p2play", "library", v1, "Example", "Season 1", "[all files]"}) == Kind::Directory);
    assert(p2playDirectory({"ordinary", "path"}) == Kind::Unrelated);

    // TorrServer's first level contains torrents; deeper entries are ordinary folders.
    assert(torrServerDirectory({}) == Kind::Service);
    assert(torrServerDirectory({"Example torrent"}) == Kind::Torrent);
    assert(torrServerDirectory({"Example torrent", "Season 1"}) == Kind::Directory);
    assert(torrServerDirectory({"Example torrent", "Season 1", "Disc 1"}) == Kind::Directory);
    assert(torrServerDirectory({"Example torrent", "[all files]"}) == Kind::Service);
    assert(torrServerDirectory({"Example torrent", "Season 1", "[all files]"}) == Kind::Directory);

    std::cout << "PASS details directory type: P2Play service/torrent/content paths and TorrServer shortcuts\n";
}
