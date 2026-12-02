#include <cassert>
#include "details_poster_order.h"

int main() {
    using pplay::DetailsPosterOrder::catalogPosterInsertIndex;
    assert(catalogPosterInsertIndex(false, 2, 5) == 0); // catalog/search result
    assert(catalogPosterInsertIndex(true, 2, 5) == 2);  // two file-specific candidates
    assert(catalogPosterInsertIndex(true, 0, 5) == 0);  // library torrent without file artwork
    assert(catalogPosterInsertIndex(true, 4, 2) == 2);  // bounded after refreshed cache changes
    return 0;
}
