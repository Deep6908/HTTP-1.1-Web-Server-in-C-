#pragma once
#include <string>
#include <list>
#include <unordered_map>
#include <shared_mutex>
#include <memory>
#include <cstddef>
#include <ctime>

/// One cached static-file response
struct CacheEntry {
    std::string content_type;
    std::string etag;           ///< Opaque validator (hex of mtime+size)
    std::string last_modified;  ///< RFC 7231 date string
    std::string body;           ///< Raw file bytes
    time_t      mtime{0};
    size_t      size{0};
};

/// Thread-safe LRU cache bounded by entry count AND total byte size.
/// Readers hold a shared lock; writers (insert/evict/invalidate) hold exclusive.
class LruCache {
public:
    explicit LruCache(size_t max_entries, size_t max_bytes);

    /// Lookup by URL path. Returns nullptr on miss. O(1). Acquires shared lock.
    std::shared_ptr<CacheEntry> get(const std::string& path);

    /// Insert or replace. Evicts LRU entries until within limits. Exclusive lock.
    void put(const std::string& path, std::shared_ptr<CacheEntry> entry);

    /// Remove a single entry (called by inotify watcher on file change).
    void invalidate(const std::string& path);

    /// Remove all entries.
    void clear();

    size_t entry_count() const;
    size_t byte_count()  const;

private:
    void evict_one(); ///< Evict the least-recently-used entry (caller holds lock)

    // LRU list: front = most-recently-used, back = LRU
    using KeyList = std::list<std::string>;
    KeyList list_;
    std::unordered_map<std::string,
        std::pair<KeyList::iterator, std::shared_ptr<CacheEntry>>> map_;

    size_t current_bytes_{0};
    size_t max_entries_;
    size_t max_bytes_;
    mutable std::shared_mutex mutex_;
};
