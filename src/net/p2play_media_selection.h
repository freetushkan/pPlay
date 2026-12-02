#ifndef PPLAY_P2PLAY_MEDIA_SELECTION_H
#define PPLAY_P2PLAY_MEDIA_SELECTION_H

#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

namespace pplay::P2PlayMediaSelection {

    inline bool isVideoFilePath(const std::string &path) {
        const size_t dot = path.find_last_of('.');
        if (dot == std::string::npos || dot + 1 >= path.size()) return false;
        std::string extension = path.substr(dot + 1);
        std::transform(extension.begin(), extension.end(), extension.begin(),
                       [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
        return extension == "mkv" || extension == "mp4" || extension == "m4v" ||
               extension == "avi" || extension == "mov" || extension == "ts" ||
               extension == "m2ts" || extension == "webm" || extension == "mpg" ||
               extension == "mpeg" || extension == "wmv" || extension == "flv" ||
               extension == "3gp" || extension == "vob" || extension == "ogv";
    }

    // Return the sole video-file index, ignoring audio tracks and subtitles.
    // -1 means there are zero or multiple video files.
    inline int singleVideoFileIndex(const std::vector<std::string> &paths) {
        int selected = -1;
        for (size_t i = 0; i < paths.size(); ++i) {
            if (!isVideoFilePath(paths[i])) continue;
            if (selected >= 0) return -1;
            selected = static_cast<int>(i);
        }
        return selected;
    }

} // namespace pplay::P2PlayMediaSelection

#endif // PPLAY_P2PLAY_MEDIA_SELECTION_H
