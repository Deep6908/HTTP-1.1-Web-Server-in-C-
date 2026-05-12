#include <catch2/catch_all.hpp>
#include "../src/http_parser.hpp"

// ── Helper ────────────────────────────────────────────────────────────────────

static ParseResult feed_str(HttpParser& p, const std::string& s) {
    return p.feed(s.data(), s.size());
}

// ── Request line ──────────────────────────────────────────────────────────────

TEST_CASE("Simple GET request", "[parser]") {
    HttpParser p;
    auto r = feed_str(p, "GET /index.html HTTP/1.1\r\nHost: localhost\r\n\r\n");
    REQUIRE(r == ParseResult::COMPLETE);
    REQUIRE(p.request().method  == "GET");
    REQUIRE(p.request().path    == "/index.html");
    REQUIRE(p.request().version == "HTTP/1.1");
}

TEST_CASE("URI with query string", "[parser]") {
    HttpParser p;
    feed_str(p, "GET /search?q=hello&lang=en HTTP/1.1\r\nHost: x\r\n\r\n");
    REQUIRE(p.request().path  == "/search");
    REQUIRE(p.request().query == "q=hello&lang=en");
}

TEST_CASE("HEAD request", "[parser]") {
    HttpParser p;
    auto r = feed_str(p, "HEAD /file HTTP/1.1\r\nHost: x\r\n\r\n");
    REQUIRE(r == ParseResult::COMPLETE);
    REQUIRE(p.request().method == "HEAD");
}

TEST_CASE("OPTIONS request", "[parser]") {
    HttpParser p;
    auto r = feed_str(p, "OPTIONS * HTTP/1.1\r\nHost: x\r\n\r\n");
    REQUIRE(r == ParseResult::COMPLETE);
}

TEST_CASE("Unsupported method returns 405", "[parser]") {
    HttpParser p;
    auto r = feed_str(p, "DELETE /file HTTP/1.1\r\nHost: x\r\n\r\n");
    REQUIRE(r == ParseResult::ERROR);
    REQUIRE(p.error_status() == 405);
}

TEST_CASE("Bad version returns 400", "[parser]") {
    HttpParser p;
    auto r = feed_str(p, "GET / HTTP/3.0\r\nHost: x\r\n\r\n");
    REQUIRE(r == ParseResult::ERROR);
    REQUIRE(p.error_status() == 400);
}

// ── Headers ───────────────────────────────────────────────────────────────────

TEST_CASE("Header case-insensitive lookup", "[parser]") {
    HttpParser p;
    feed_str(p, "GET / HTTP/1.1\r\nContent-Type: text/html\r\nHost: x\r\n\r\n");
    REQUIRE(p.request().get_header("content-type") == "text/html");
    REQUIRE(p.request().get_header("Content-Type") == "text/html");
    REQUIRE(p.request().get_header("CONTENT-TYPE") == "text/html");
}

TEST_CASE("Duplicate headers are merged with comma", "[parser]") {
    HttpParser p;
    feed_str(p, "GET / HTTP/1.1\r\nAccept: text/html\r\nAccept: application/json\r\nHost: x\r\n\r\n");
    std::string accept = p.request().get_header("accept");
    REQUIRE(accept.find("text/html") != std::string::npos);
    REQUIRE(accept.find("application/json") != std::string::npos);
}

// ── Keep-alive ────────────────────────────────────────────────────────────────

TEST_CASE("HTTP/1.1 keep-alive by default", "[parser]") {
    HttpParser p;
    feed_str(p, "GET / HTTP/1.1\r\nHost: x\r\n\r\n");
    REQUIRE(p.request().keep_alive() == true);
}

TEST_CASE("Connection: close disables keep-alive", "[parser]") {
    HttpParser p;
    feed_str(p, "GET / HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n");
    REQUIRE(p.request().keep_alive() == false);
}

TEST_CASE("HTTP/1.0 no keep-alive by default", "[parser]") {
    HttpParser p;
    feed_str(p, "GET / HTTP/1.0\r\nHost: x\r\n\r\n");
    REQUIRE(p.request().keep_alive() == false);
}

// ── Body: identity ────────────────────────────────────────────────────────────

TEST_CASE("POST with Content-Length body", "[parser]") {
    HttpParser p;
    std::string req =
        "POST /submit HTTP/1.1\r\n"
        "Host: x\r\n"
        "Content-Length: 11\r\n"
        "\r\n"
        "hello world";
    auto r = feed_str(p, req);
    REQUIRE(r == ParseResult::COMPLETE);
    REQUIRE(p.request().body == "hello world");
}

TEST_CASE("Incremental feed across multiple reads", "[parser]") {
    HttpParser p;
    std::string req = "GET /path HTTP/1.1\r\nHost: x\r\n\r\n";
    // Feed one byte at a time
    for (size_t i = 0; i < req.size() - 1; ++i) {
        REQUIRE(p.feed(req.data() + i, 1) == ParseResult::INCOMPLETE);
    }
    REQUIRE(p.feed(req.data() + req.size() - 1, 1) == ParseResult::COMPLETE);
}

// ── Body: chunked ─────────────────────────────────────────────────────────────

TEST_CASE("Chunked transfer encoding", "[parser]") {
    HttpParser p;
    std::string req =
        "POST / HTTP/1.1\r\n"
        "Host: x\r\n"
        "Transfer-Encoding: chunked\r\n"
        "\r\n"
        "5\r\n"
        "Hello\r\n"
        "6\r\n"
        " World\r\n"
        "0\r\n"
        "\r\n";
    auto r = feed_str(p, req);
    REQUIRE(r == ParseResult::COMPLETE);
    REQUIRE(p.request().body == "Hello World");
}

TEST_CASE("Chunked with extension (ignored)", "[parser]") {
    HttpParser p;
    std::string req =
        "POST / HTTP/1.1\r\n"
        "Host: x\r\n"
        "Transfer-Encoding: chunked\r\n"
        "\r\n"
        "3;ext=val\r\n"
        "abc\r\n"
        "0\r\n"
        "\r\n";
    auto r = feed_str(p, req);
    REQUIRE(r == ParseResult::COMPLETE);
    REQUIRE(p.request().body == "abc");
}

// ── Size limit ────────────────────────────────────────────────────────────────

TEST_CASE("Oversized body returns 413", "[parser]") {
    HttpParser p(100); // 100 byte limit
    std::string big(200, 'x');
    std::string req =
        "POST / HTTP/1.1\r\nHost: x\r\nContent-Length: 200\r\n\r\n" + big;
    auto r = feed_str(p, req);
    REQUIRE(r == ParseResult::ERROR);
    REQUIRE(p.error_status() == 413);
}

// ── Parser reset ──────────────────────────────────────────────────────────────

TEST_CASE("Parser can be reset and reused", "[parser]") {
    HttpParser p;
    feed_str(p, "GET /first HTTP/1.1\r\nHost: x\r\n\r\n");
    REQUIRE(p.request().path == "/first");

    p.reset();
    feed_str(p, "GET /second HTTP/1.1\r\nHost: x\r\n\r\n");
    REQUIRE(p.request().path == "/second");
}

// ── URL decoding ──────────────────────────────────────────────────────────────

TEST_CASE("Percent-encoded URI path is decoded", "[parser]") {
    HttpParser p;
    feed_str(p, "GET /hello%20world HTTP/1.1\r\nHost: x\r\n\r\n");
    REQUIRE(p.request().path == "/hello world");
}
