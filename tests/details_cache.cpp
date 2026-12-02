#include "../src/filer/details_cache.h"

#include <cassert>
#include <iostream>
#include <string>

int main() {
    pplay::BoundedDetailsCache<std::string, int, 2> cache;
    assert(cache.empty());

    cache.put("a", 1);
    cache.put("b", 2);
    assert(cache.size() == 2);

    int value = 0;
    assert(cache.get("a", &value) && value == 1); // a is now most recently used
    cache.put("c", 3);
    assert(cache.size() == 2);
    assert(cache.get("a", &value) && value == 1);
    assert(!cache.get("b", &value));             // least recently used entry was evicted
    assert(cache.get("c", &value) && value == 3);

    cache.put("a", 4);                           // replacement does not duplicate its LRU key
    assert(cache.size() == 2);
    assert(cache.get("a", &value) && value == 4);
    assert(cache.erase("c"));
    assert(!cache.get("c", &value));
    assert(!cache.erase("missing"));
    assert(cache.size() == 1);
    cache.clear();
    assert(cache.empty() && cache.size() == 0);

    std::cout << "PASS bounded Details cache LRU\n";
}
