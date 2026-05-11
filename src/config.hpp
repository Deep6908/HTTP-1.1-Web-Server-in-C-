#pragma once
#include <string>
#include <unordered_map>
#include <cstddef>
#include <cstdint>

/// All server configuration parameters with sensible defaults
struct Config {
    // ── Network ──────────────────────────────────────────────────────────────
    std::string host            = "::";         ///< Listen address (IPv6; IPV6_V6ONLY=0 accepts v4 too)
    uint16_t    port            = 8080;

    // ── Content ───────────────────────────────────────────────────────────────
    std::string root_dir        = "./static";   ///< Default static file root
    bool        dir_listing     = false;        ///< Enable directory index pages

    // ── Threading ─────────────────────────────────────────────────────────────
    size_t      thread_count    = 0;            ///< 0 → std::thread::hardware_concurrency()

    // ── Limits ────────────────────────────────────────────────────────────────
    size_t      max_request_size    = 8 * 1024 * 1024; ///< 8 MB
    int         keepalive_timeout   = 30;               ///< seconds; 0 = disable keep-alive

    // ── Cache ─────────────────────────────────────────────────────────────────
    size_t      cache_max_entries   = 512;
    size_t      cache_max_bytes     = 64 * 1024 * 1024; ///< 64 MB

    // ── Logging ───────────────────────────────────────────────────────────────
    std::string log_level           = "INFO";

    // ── Virtual Hosts ────────────────────────────────────────────────────────
    /// Map "Host: header value" → root_dir override
    std::unordered_map<std::string, std::string> vhosts;
};

/// Parse an INI-style config file into cfg; returns false on parse error
bool parse_config_file(const std::string& path, Config& cfg);

/// Apply --config / --port / --root CLI overrides; sets config_path out-param
/// Returns false if unknown flags or bad values are found
bool parse_cli(int argc, char* argv[], Config& cfg, std::string& config_path);

/// Print usage to stderr
void print_usage(const char* prog);
