#ifndef PPLAY_P2PLAY_FILE_INDEX_H
#define PPLAY_P2PLAY_FILE_INDEX_H

namespace pplay::P2PlayFileIndex {

// Accept only the native zero-based torrent index from the API.
inline int fromApi(int nativeIndex) {
    return nativeIndex >= 0 ? nativeIndex : -1;
}

} // namespace pplay::P2PlayFileIndex

#endif // PPLAY_P2PLAY_FILE_INDEX_H
