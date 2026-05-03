#pragma once
#include <string>
#include <unordered_map>
#include <vector>

/// Parsed HTTP/1.x request
struct HttpRequest {
    std::string method;
    std::string uri;
    std::string path;   ///< URI path component (percent-decoded)
    std::string query;  ///< Raw query string (after '?', not decoded)
    std::string version;///< "HTTP/1.0" or "HTTP/1.1"

    /// Headers stored with lowercase field names (RFC 7230 §3.2)
    std::unordered_map<std::string, std::string> headers;

    /// Request body (decoded if chunked)
    std::string body;

    /// True if connection should be kept alive after this response
    bool keep_alive() const;

    /// Case-insensitive header lookup; returns "" if not present
    std::string get_header(const std::string& name) const;
};

/// Result of an incremental parse pass
enum class ParseResult { COMPLETE, INCOMPLETE, ERROR };

/// Incrementally parses HTTP/1.1 requests from a raw byte stream.
/// Designed for use with blocking reads in a worker thread: keep calling
/// feed() until COMPLETE or ERROR is returned.
class HttpParser {
public:
    explicit HttpParser(size_t max_size = 8 * 1024 * 1024);

    /// Feed more bytes from the network.
    /// @return COMPLETE  – full request is ready; call request().
    ///         INCOMPLETE – more data needed; keep reading.
    ///         ERROR      – protocol error; send error_status() and close.
    ParseResult feed(const char* data, size_t len);

    /// Access the parsed request (valid only after COMPLETE is returned)
    const HttpRequest& request() const { return req_; }

    /// HTTP status code to send back when ERROR is returned
    int error_status() const { return error_status_; }

    /// Reset state for the next request on a keep-alive connection
    void reset();

private:
    enum class State {
        REQUEST_LINE,
        HEADERS,
        BODY_IDENTITY,
        BODY_CHUNKED,
        DONE,
        ERR
    };

    ParseResult parse_request_line();
    ParseResult parse_headers();
    ParseResult parse_body_identity();
    ParseResult parse_body_chunked();

    State       state_{State::REQUEST_LINE};
    std::string buf_;          ///< Accumulation buffer
    HttpRequest req_;
    size_t      content_length_{0};
    bool        chunked_{false};
    size_t      max_size_;
    int         error_status_{400};

    // Chunked body sub-state
    size_t      chunk_size_{0};
    bool        reading_chunk_data_{false};
};
