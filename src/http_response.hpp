#pragma once
#include <string>
#include <vector>
#include <utility>

/// Mutable HTTP response under construction
struct HttpResponse {
    int         status  = 200;
    std::string reason  = "OK";
    std::vector<std::pair<std::string, std::string>> headers;
    std::string body;
    bool        chunked = false; ///< If true, body is ignored; caller streams chunks

    /// Append a header field
    void add_header(std::string name, std::string value);

    /// Set status code and auto-fill canonical reason phrase if reason is empty
    void set_status(int code, std::string reason_phrase = "");

    /// Serialize complete response (status line + headers + blank line + body)
    std::string serialize() const;

    /// Serialize only status line + headers + blank line (for chunked responses)
    std::string serialize_headers() const;

    /// Encode one data chunk in HTTP/1.1 chunk format: "<hex>\r\n<data>\r\n"
    static std::string make_chunk(const char* data, size_t len);

    /// The terminal chunk "0\r\n\r\n"
    static std::string last_chunk();

    // ── Canned error responses ──────────────────────────────────────────────

    static HttpResponse make_400(const std::string& detail = "");
    static HttpResponse make_404(const std::string& path = "");
    static HttpResponse make_405(const std::string& allowed = "GET, HEAD, POST, OPTIONS");
    static HttpResponse make_413();
    static HttpResponse make_500();
    static HttpResponse make_503();

    /// 304 Not Modified (no body)
    static HttpResponse make_304(const std::string& etag,
                                  const std::string& last_modified);

    /// 206 Partial Content helper — sets Content-Range header
    static HttpResponse make_206(const std::string& content_type,
                                  size_t start, size_t end, size_t total,
                                  const std::string& body_slice);
};

/// Return the canonical HTTP reason phrase for a status code
const char* reason_phrase(int code) noexcept;
