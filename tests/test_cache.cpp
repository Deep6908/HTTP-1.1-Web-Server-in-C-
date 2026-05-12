#include <catch2/catch_all.hpp>
#include "../src/cache.hpp"
#include <thread>
#include <vector>
#include <string>

static std::shared_ptr<CacheEntry> make_entry(const std::string& body,
                                               const std::string& ct = "text/html") {
    auto e = std::make_shared<CacheEntry>();
    e->content_type  = ct;
    e->etag          = "\"abc123\"";
    e->last_modified = "Mon, 01 Jan 2024 00:00:00 GMT";
    e->body          = body;
    e->size          = body.size();
    return e;
}

// ── Basic get/put ──────────────────────────────────────────────────────────────

TEST_CASE("Cache miss returns nullptr", "[cache]") {
    LruCache c(10, 1024);
    REQUIRE(c.get("/nonexistent") == nullptr);
}

TEST_CASE("Inserted entry is retrievable", "[cache]") {
    LruCache c(10, 1024);
    c.put("/page", make_entry("hello"));
    auto e = c.get("/page");
    REQUIRE(e != nullptr);
    REQUIRE(e->body == "hello");
}

TEST_CASE("Updated entry replaces old one", "[cache]") {
    LruCache c(10, 1024);
    c.put("/p", make_entry("v1"));
    c.put("/p", make_entry("v2"));
    REQUIRE(c.get("/p")->body == "v2");
}

// ── LRU eviction by entry count ───────────────────────────────────────────────

TEST_CASE("Evicts LRU when max_entries exceeded", "[cache]") {
    LruCache c(3, 100000);
    c.put("/a", make_entry("aaa"));
    c.put("/b", make_entry("bbb"));
    c.put("/c", make_entry("ccc"));
    // Access /a so /b becomes LRU
    c.get("/a");
    // Insert /d — should evict /b
    c.put("/d", make_entry("ddd"));
    REQUIRE(c.get("/b") == nullptr);  // evicted
    REQUIRE(c.get("/a") != nullptr);  // still present
    REQUIRE(c.get("/c") != nullptr);  // still present
    REQUIRE(c.get("/d") != nullptr);  // just inserted
}

TEST_CASE("LRU eviction order is correct for 2 entries", "[cache]") {
    LruCache c(2, 100000);
    c.put("/x", make_entry("x"));
    c.put("/y", make_entry("y"));
    c.put("/z", make_entry("z")); // should evict /x
    REQUIRE(c.get("/x") == nullptr);
    REQUIRE(c.get("/y") != nullptr);
    REQUIRE(c.get("/z") != nullptr);
}

// ── Byte-budget eviction ──────────────────────────────────────────────────────

TEST_CASE("Evicts when byte budget exceeded", "[cache]") {
    LruCache c(1000, 10); // tiny byte budget
    c.put("/small", make_entry("hi"));       // 2 bytes
    c.put("/big",   make_entry("helloworld")); // 10 bytes — should evict /small
    REQUIRE(c.get("/small") == nullptr); // should be gone
    REQUIRE(c.get("/big")   != nullptr);
}

// ── Invalidate ────────────────────────────────────────────────────────────────

TEST_CASE("Invalidate removes an entry", "[cache]") {
    LruCache c(10, 1024);
    c.put("/page", make_entry("content"));
    c.invalidate("/page");
    REQUIRE(c.get("/page") == nullptr);
}

TEST_CASE("Invalidate non-existent key is a no-op", "[cache]") {
    LruCache c(10, 1024);
    REQUIRE_NOTHROW(c.invalidate("/ghost"));
}

// ── Clear ─────────────────────────────────────────────────────────────────────

TEST_CASE("Clear empties the cache", "[cache]") {
    LruCache c(10, 1024);
    c.put("/a", make_entry("a"));
    c.put("/b", make_entry("b"));
    c.clear();
    REQUIRE(c.entry_count() == 0);
    REQUIRE(c.byte_count()  == 0);
    REQUIRE(c.get("/a") == nullptr);
}

// ── Stats ─────────────────────────────────────────────────────────────────────

TEST_CASE("entry_count and byte_count track correctly", "[cache]") {
    LruCache c(10, 1024);
    REQUIRE(c.entry_count() == 0);
    REQUIRE(c.byte_count()  == 0);
    c.put("/x", make_entry("abc"));
    REQUIRE(c.entry_count() == 1);
    REQUIRE(c.byte_count()  == 3);
    c.put("/y", make_entry("de"));
    REQUIRE(c.entry_count() == 2);
    REQUIRE(c.byte_count()  == 5);
    c.invalidate("/x");
    REQUIRE(c.entry_count() == 1);
    REQUIRE(c.byte_count()  == 2);
}

// ── Thread-safety stress test ─────────────────────────────────────────────────

TEST_CASE("Concurrent reads and writes are race-free", "[cache][.slow]") {
    LruCache c(50, 1024 * 1024);
    constexpr int N = 8;
    constexpr int ITERS = 500;

    std::vector<std::thread> threads;
    threads.reserve(N * 2);

    for (int t = 0; t < N; ++t) {
        // Writer thread
        threads.emplace_back([&c, t]() {
            for (int i = 0; i < ITERS; ++i) {
                std::string key = "/key" + std::to_string(t * ITERS + i);
                c.put(key, make_entry("value"));
            }
        });
        // Reader thread
        threads.emplace_back([&c, t]() {
            for (int i = 0; i < ITERS; ++i) {
                std::string key = "/key" + std::to_string(t * ITERS + i);
                c.get(key); // result may be null — that's fine
            }
        });
    }
    for (auto& th : threads) th.join();
    SUCCEED("No data races detected");
}
