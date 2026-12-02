#include "p2play_file_index.h"

#include <cassert>
#include <iostream>

int main() {
    using pplay::P2PlayFileIndex::fromApi;

    // The native zero-based torrent order is the only accepted API identifier.
    assert(fromApi(0) == 0);
    assert(fromApi(3) == 3);
    assert(fromApi(17) == 17);

    // Missing or invalid native indexes are rejected; there is no id fallback.
    assert(fromApi(-1) == -1);

    std::cout << "PASS P2Play API accepts only the native file index\n";
}
