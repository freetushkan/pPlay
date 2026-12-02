#ifndef PPLAY_DETAILS_CACHE_H
#define PPLAY_DETAILS_CACHE_H

#include <algorithm>
#include <cstddef>
#include <map>
#include <utility>
#include <vector>

namespace pplay {

// Small bounded LRU for UI metadata. It intentionally stores values supplied by
// the caller; callers should keep heavyweight image bytes in the disk cache.
template <typename Key, typename Value, std::size_t Capacity>
class BoundedDetailsCache {
    static_assert(Capacity > 0, "details cache capacity must be positive");

public:
    bool get(const Key &key, Value *value) {
        const auto found = entries.find(key);
        if (found == entries.end()) return false;
        if (value != nullptr) *value = found->second;
        touch(key);
        return true;
    }

    void put(const Key &key, Value value) {
        entries[key] = std::move(value);
        touch(key);
        while (order.size() > Capacity) {
            entries.erase(order.front());
            order.erase(order.begin());
        }
    }

    void clear() {
        entries.clear();
        order.clear();
    }

    bool erase(const Key &key) {
        const auto found = entries.find(key);
        if (found == entries.end()) return false;
        entries.erase(found);
        order.erase(std::remove(order.begin(), order.end(), key), order.end());
        return true;
    }

    std::size_t size() const noexcept { return entries.size(); }
    bool empty() const noexcept { return entries.empty(); }

private:
    void touch(const Key &key) {
        order.erase(std::remove(order.begin(), order.end(), key), order.end());
        order.push_back(key);
    }

    std::map<Key, Value> entries;
    std::vector<Key> order;
};

} // namespace pplay

#endif // PPLAY_DETAILS_CACHE_H
