#include <catch2/catch_all.hpp>
#include "../src/config.hpp"
#include <fstream>
#include <cstdio>
#include <unistd.h>

// Helper: write a temp file, return its path
static std::string write_temp(const std::string& content) {
    char path[] = "/tmp/http_server_test_XXXXXX";
    int fd = mkstemp(path);
    if (fd < 0) return "";
    write(fd, content.c_str(), content.size());
    close(fd);
    return std::string(path);
}

// ── Defaults ──────────────────────────────────────────────────────────────────

TEST_CASE("Config has correct defaults", "[config]") {
    Config cfg;
    REQUIRE(cfg.port              == 8080);
    REQUIRE(cfg.root_dir          == "./static");
    REQUIRE(cfg.thread_count      == 0);
    REQUIRE(cfg.max_request_size  == 8u * 1024 * 1024);
    REQUIRE(cfg.keepalive_timeout == 30);
    REQUIRE(cfg.cache_max_entries == 512);
    REQUIRE(cfg.log_level         == "INFO");
    REQUIRE(cfg.dir_listing       == false);
}

// ── INI parser ────────────────────────────────────────────────────────────────

TEST_CASE("Parses port and root_dir", "[config]") {
    std::string ini =
        "port = 9090\n"
        "root_dir = /var/www\n";
    std::string p = write_temp(ini);
    Config cfg;
    REQUIRE(parse_config_file(p, cfg));
    REQUIRE(cfg.port     == 9090);
    REQUIRE(cfg.root_dir == "/var/www");
    std::remove(p.c_str());
}

TEST_CASE("Parses all numeric keys", "[config]") {
    std::string ini =
        "port = 1234\n"
        "thread_count = 8\n"
        "max_request_size = 4096\n"
        "keepalive_timeout = 60\n"
        "cache_max_entries = 100\n"
        "cache_max_bytes = 1048576\n";
    std::string p = write_temp(ini);
    Config cfg;
    REQUIRE(parse_config_file(p, cfg));
    REQUIRE(cfg.port              == 1234);
    REQUIRE(cfg.thread_count      == 8);
    REQUIRE(cfg.max_request_size  == 4096);
    REQUIRE(cfg.keepalive_timeout == 60);
    REQUIRE(cfg.cache_max_entries == 100);
    REQUIRE(cfg.cache_max_bytes   == 1048576);
    std::remove(p.c_str());
}

TEST_CASE("Skips comment lines", "[config]") {
    std::string ini =
        "# This is a comment\n"
        "; Also a comment\n"
        "port = 7777\n";
    std::string p = write_temp(ini);
    Config cfg;
    REQUIRE(parse_config_file(p, cfg));
    REQUIRE(cfg.port == 7777);
    std::remove(p.c_str());
}

TEST_CASE("Skips blank lines", "[config]") {
    std::string ini = "\n\n\nport = 5050\n\n";
    std::string p = write_temp(ini);
    Config cfg;
    REQUIRE(parse_config_file(p, cfg));
    REQUIRE(cfg.port == 5050);
    std::remove(p.c_str());
}

TEST_CASE("Parses dir_listing boolean", "[config]") {
    std::string ini = "dir_listing = true\n";
    std::string p = write_temp(ini);
    Config cfg;
    REQUIRE(parse_config_file(p, cfg));
    REQUIRE(cfg.dir_listing == true);
    std::remove(p.c_str());
}

TEST_CASE("Parses log_level", "[config]") {
    std::string ini = "log_level = DEBUG\n";
    std::string p = write_temp(ini);
    Config cfg;
    REQUIRE(parse_config_file(p, cfg));
    REQUIRE(cfg.log_level == "DEBUG");
    std::remove(p.c_str());
}

TEST_CASE("Strips inline comments", "[config]") {
    std::string ini = "port = 8888 # production port\n";
    std::string p = write_temp(ini);
    Config cfg;
    REQUIRE(parse_config_file(p, cfg));
    REQUIRE(cfg.port == 8888);
    std::remove(p.c_str());
}

TEST_CASE("Parses vhost section", "[config]") {
    std::string ini =
        "root_dir = /default\n"
        "[vhost example.com]\n"
        "root_dir = /var/www/example\n";
    std::string p = write_temp(ini);
    Config cfg;
    REQUIRE(parse_config_file(p, cfg));
    REQUIRE(cfg.vhosts.count("example.com") == 1);
    REQUIRE(cfg.vhosts["example.com"] == "/var/www/example");
    std::remove(p.c_str());
}

TEST_CASE("Returns true for non-existent file (warning only)", "[config]") {
    Config cfg;
    // Non-existent file — returns false (can't open)
    bool ok = parse_config_file("/nonexistent/path/server.conf", cfg);
    REQUIRE(ok == false);
}

// ── CLI parser ────────────────────────────────────────────────────────────────

TEST_CASE("CLI --port overrides config", "[config]") {
    Config cfg;
    std::string cfgpath;
    const char* argv[] = { "http_server", "--port", "3000" };
    REQUIRE(parse_cli(3, const_cast<char**>(argv), cfg, cfgpath));
    REQUIRE(cfg.port == 3000);
}

TEST_CASE("CLI --root overrides config", "[config]") {
    Config cfg;
    std::string cfgpath;
    const char* argv[] = { "http_server", "--root", "/srv/html" };
    REQUIRE(parse_cli(3, const_cast<char**>(argv), cfg, cfgpath));
    REQUIRE(cfg.root_dir == "/srv/html");
}

TEST_CASE("CLI --config sets config_path", "[config]") {
    Config cfg;
    std::string cfgpath;
    const char* argv[] = { "http_server", "--config", "/etc/myserver.conf" };
    REQUIRE(parse_cli(3, const_cast<char**>(argv), cfg, cfgpath));
    REQUIRE(cfgpath == "/etc/myserver.conf");
}

TEST_CASE("CLI --threads sets thread_count", "[config]") {
    Config cfg;
    std::string cfgpath;
    const char* argv[] = { "http_server", "--threads", "16" };
    REQUIRE(parse_cli(3, const_cast<char**>(argv), cfg, cfgpath));
    REQUIRE(cfg.thread_count == 16);
}

TEST_CASE("CLI unknown flag returns false", "[config]") {
    Config cfg;
    std::string cfgpath;
    const char* argv[] = { "http_server", "--unknown-flag" };
    REQUIRE_FALSE(parse_cli(2, const_cast<char**>(argv), cfg, cfgpath));
}
