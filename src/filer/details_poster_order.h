#ifndef PPLAY_DETAILS_POSTER_ORDER_H
#define PPLAY_DETAILS_POSTER_ORDER_H

#include <algorithm>
#include <cstddef>

namespace pplay::DetailsPosterOrder {

// File-attached artwork remains ahead of torrent/provider artwork. Search results
// have no selected library file, so their provider poster starts at the front.
inline std::size_t catalogPosterInsertIndex(bool libraryTorrent, std::size_t filePosterCount,
                                            std::size_t posterCount) {
    return libraryTorrent ? std::min(filePosterCount, posterCount) : 0;
}

} // namespace pplay::DetailsPosterOrder

#endif // PPLAY_DETAILS_POSTER_ORDER_H
