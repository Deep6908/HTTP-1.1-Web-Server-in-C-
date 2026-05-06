#include "cache.hpp"
#include <mutex>
#include <stdexcept>

// ── Constructor ───────────────────────────────────────────────────────────────

LruCache::LruCache(size_t max_entries, size_t max_bytes)
    : max_entries_(max_entries), max_bytes_(max_bytes) {
    if (max_entries_ == 0) max_entries_ = 1;
}

// ── get (shared lock — multiple concurrent readers) ───────────────────────────

std::shared_ptr<CacheEntry> LruCache::get(const std::string& path) {
    // Phase 1: check existence with shared lock
    {
        std::shared_lock<std::shared_mutex> rl(mutex_);
        auto it = map_.find(path);
        if (it == map_.end()) return nullptr;
    }
    // Phase 2: promote to exclusive lock to move key to front
    std::unique_lock<std::shared_mutex> wl(mutex_);
    auto it = map_.find(path);
    if (it == map_.end()) return nullptr; // evicted between lock upgrade

    // Move to front (most-recently-used)
    list_.erase(it->second.first);
    list_.push_front(path);
    it->second.first = list_.begin();
    return it->second.second;
}

// ── put (exclusive lock) ───────────────────────────────────────────────────────

void LruCache::put(const std::string& path, std::shared_ptr<CacheEntry> entry) {
    std::unique_lock<std::shared_mutex> wl(mutex_);

    auto it = map_.find(path);
    if (it != map_.end()) {
        // Update existing entry
        current_bytes_ -= it->second.second->size;
        list_.erase(it->second.first);
        map_.erase(it);
    }

    // Evict until within limits
    while (!map_.empty() &&
           (map_.size() >= max_entries_ ||
            current_bytes_ + entry->size > max_bytes_)) {
        evict_one();
    }

    list_.push_front(path);
    current_bytes_ += entry->size;
    map_[path] = { list_.begin(), std::move(entry) };
}

// ── invalidate ────────────────────────────────────────────────────────────────

void LruCache::invalidate(const std::string& path) {
    std::unique_lock<std::shared_mutex> wl(mutex_);
    auto it = map_.find(path);
    if (it == map_.end()) return;
    current_bytes_ -= it->second.second->size;
    list_.erase(it->second.first);
    map_.erase(it);
}

void LruCache::clear() {
    std::unique_lock<std::shared_mutex> wl(mutex_);
    map_.clear();
    list_.clear();
    current_bytes_ = 0;
}

// ── Stats ──────────────────────────────────────────────────────────────────────

size_t LruCache::entry_count() const {
    std::shared_lock<std::shared_mutex> rl(mutex_);
    return map_.size();
}

size_t LruCache::byte_count() const {
    std::shared_lock<std::shared_mutex> rl(mutex_);
    return current_bytes_;
}

// ── Internal ──────────────────────────────────────────────────────────────────

void LruCache::evict_one() {
    // Caller must hold exclusive lock
    if (list_.empty()) return;
    const std::string& lru_key = list_.back();
    auto it = map_.find(lru_key);
    if (it != map_.end()) {
        current_bytes_ -= it->second.second->size;
        map_.erase(it);
    }
    list_.pop_back();
}
