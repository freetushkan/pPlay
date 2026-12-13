#include <cassert>

#include "file_picker_path.h"

int main() {
    using pplay::FilePickerPath::isWithinRoot;
    using pplay::FilePickerPath::normalizeDirectory;
    using pplay::FilePickerPath::parentDirectory;

    // Local paths resolve the parent segment before the picker asks the filesystem.
    assert(normalizeDirectory("/media/movies/..") == "/media");
    assert(normalizeDirectory("/media/movies/Season/../Film.mkv") == "/media/movies/Film.mkv");
    assert(parentDirectory("/media/movies") == "/media");
    assert(parentDirectory("/media") == "/");
    assert(parentDirectory("/") == "/");

    // SMB separators and the server/share root remain stable while navigating up.
    assert(normalizeDirectory("smb://user@host/share/Shows/../Movies") ==
           "smb://user@host/share/Movies");
    assert(normalizeDirectory("smb://user@host/share\\Shows\\..") ==
           "smb://user@host/share");
    assert(parentDirectory("smb://user@host/share/Movies") == "smb://user@host/share");
    assert(parentDirectory("smb://user@host/share") == "smb://user@host/");

    // Console volume roots are not traversed above their mount.
    assert(pplay::FilePickerPath::rootDirectory("ux0:/video") == "ux0:/");
    assert(pplay::FilePickerPath::rootDirectory("/media/video") == "/");
    assert(normalizeDirectory("ux0:/video/../music") == "ux0:/music");
    assert(parentDirectory("ux0:/video") == "ux0:/");

    assert(isWithinRoot("/mnt/media/Film.mkv", "/mnt/media"));
    assert(!isWithinRoot("/mnt", "/mnt/media"));
    assert(isWithinRoot("smb://user@host/share/Movies", "smb://user@host/share"));
    assert(!isWithinRoot("smb://user@host/", "smb://user@host/share"));
}
