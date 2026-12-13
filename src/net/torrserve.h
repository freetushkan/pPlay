//
// TorrServe virtual filesystem helpers.
//

#ifndef PPLAY_TORRSERVE_H
#define PPLAY_TORRSERVE_H

#include <string>
#include <vector>
#include "cross2d/c2d.h"
#include "details_directory_type.h"
#include "playback_stats.h"

namespace pplay::TorrServe {

    struct Info {
        std::string title;
        std::string hash;
        std::string poster; // poster url (may be empty)
        std::string category;
        int64_t torrentSize = 0;
        int connectedSeeders = -1;
        double downloadSpeed = -1.0;
        int64_t filesSize = 0;
        size_t fileCount = 0;
        int fileIndex = -1; // selected file, if any
        std::string fileName;
        int64_t fileSize = 0;
    };

    // a torrent with directories: all its files in one list, by index (<server>/<torrent title>/[all files])
    const char *const ALL_FILES = "[all files]";
    bool isAllFiles(const std::string &path);
    // Type shown for directory entries in the Details panel.
    DetailsDirectoryType::Kind directoryDetails(const std::string &path);
    // Detect MatriX (/echo) versus Silo (/api/system/ping) for a single TorrServer network type.
    bool isSiloServer(const std::string &path);
    // the directory of a file inside its torrent ("" at its root)
    std::string dirOf(const std::string &path);

    // TorrServer virtual file system: <server>/<torrent title>/<torrent dirs...>/<file>?link=..&index=..
    std::vector<c2d::Io::File> getDirList(const std::string &path, int timeout, std::string *error = nullptr);
    // torrent information of a path, from the last listing (no network access)
    bool getInfo(const std::string &path, Info &info);
    bool getPlaybackStats(const std::string &path, int timeout, PlaybackStats *stats, std::string *error);
    // url to give to mpv for a filer path
    // the files of a TorrServer directory and of its subdirectories, from one torrents list;
    // false if not listed
    bool getTree(const std::string &path, int timeout, std::vector<c2d::Io::File> *files);

    std::string toStreamUrl(const std::string &path);

    // TorrServer link (.../stream/...?link=&index=, .../play/<hash>/<n>; TS Silo .../api/stream/<hash>/<n>)
    // of this network
    // (host, port, path; user if the link has one)
    bool isLinkOf(const std::string &network, const std::string &url);
    // the linked file in that network
    bool findLinkFile(const std::string &network, const std::string &url, int timeout, c2d::Io::File *file);
    // wait: may ask the server now (worker threads, a load); else the cache (the last run's
    // too), a stale or missing entry fetched in the background (then viewedGeneration
    // changes); cached: the cache only, nothing asked
    bool isFileViewed(const std::string &path, bool wait = false, bool cached = false);
    // the server asked about viewed files now
    bool isSyncing();
    // Enable background sync only while a TorrServer network is selected; switching
    // networks drops queued viewed/progress requests without blocking the UI thread.
    void setNetworkActive(bool active);
    // the viewed files on disk (if changed): done by the background requests, else here
    void saveViewedCache();

    // the failed requests asked again now (a user or password changed), TS Silo logins too
    void forgetFailures();
    // TS Silo: the token of the network of an url (in use, else the kept one; "" if none)
    std::string tokenOf(const std::string &url);
    // TS Silo: a token got with a user and password (the network root, its http url)
    struct Token {
        std::string root, user, password, token;
    };
    // TS Silo: the token of a network, got now if needed ("" if none)
    std::string siloToken(const std::string &network, int timeout);
    // the ones got since the last call: kept in the network settings
    std::vector<Token> takeTokens();
    // the token of a link (?token=...), "" if none
    std::string linkToken(const std::string &url);
    // changes with each server answer about viewed files: the marks to show again
    unsigned int viewedGeneration();

    // changes with any server's torrents list
    unsigned int torrentsGeneration();

    // its server answered the last list request (sync, listings)
    bool isReachable(const std::string &path);
    // the position the server keeps for a file (its "track timecode" setting), 0 if none
    double fileProgress(const std::string &path, bool wait = false);
    // sent in a thread (duration: 0 if unknown, TS Silo only)
    void setFileProgress(const std::string &path, double seconds, double duration = 0);
    // the position being sent: done (before an exit)
    void flushProgress();
    bool remFileViewed(const std::string &path);
    // marked viewed, at this position (the full duration: watched)
    bool setFileViewed(const std::string &path, double seconds);
    // the kept position: mode 0 local only, 1 local first, 2 TorrServer first
    double keptPosition(const std::string &path, int mode);
}

#endif // PPLAY_TORRSERVE_H
