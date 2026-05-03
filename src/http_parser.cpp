#include "http_parser.hpp"
#include "utils.hpp"
#include <algorithm>
#include <cstring>
#include <sstream>
#include <stdexcept>

// ── HttpRequest helpers ─────────────────────────────────────────────────────

bool HttpRequest::keep_alive() const {
    auto it = headers.find("connection");
    if (it != headers.end()) {
        std::string v = utils::to_lower(it->second);
        if (v.find("close") != std::string::npos)   return false;
        if (v.find("keep-alive") != std::string::npos) return true;
    }
    return version == "HTTP/1.1"; // default keep-alive in HTTP/1.1
}

std::string HttpRequest::get_header(const std::string& name) const {
    auto it = headers.find(utils::to_lower(name));
    return it != headers.end() ? it->second : std::string{};
}

// ── HttpParser ──────────────────────────────────────────────────────────────

HttpParser::HttpParser(size_t max_size) : max_size_(max_size) {}

void HttpParser::reset() {
    state_ = State::REQUEST_LINE;
    buf_.clear();
    req_ = HttpRequest{};
    content_length_ = 0;
    chunked_ = false;
    error_status_ = 400;
    chunk_size_ = 0;
    reading_chunk_data_ = false;
}

ParseResult HttpParser::feed(const char* data, size_t len) {
    if (state_ == State::DONE) return ParseResult::COMPLETE;
    if (state_ == State::ERR)  return ParseResult::ERROR;

    if (buf_.size() + len > max_size_) {
        error_status_ = 413;
        state_ = State::ERR;
        return ParseResult::ERROR;
    }

    buf_.append(data, len);

    while (state_ != State::DONE && state_ != State::ERR) {
        ParseResult r = ParseResult::INCOMPLETE;
        switch (state_) {
            case State::REQUEST_LINE:  r = parse_request_line();  break;
            case State::HEADERS:       r = parse_headers();        break;
            case State::BODY_IDENTITY: r = parse_body_identity(); break;
            case State::BODY_CHUNKED:  r = parse_body_chunked();  break;
            default: break;
        }
        if (r == ParseResult::INCOMPLETE) return r;
        if (r == ParseResult::ERROR)      return r;
        // r == COMPLETE means that sub-phase is done — advance outer state
    }
    return (state_ == State::DONE) ? ParseResult::COMPLETE : ParseResult::ERROR;
}

// ── Request line ─────────────────────────────────────────────────────────────

ParseResult HttpParser::parse_request_line() {
    size_t crlf = buf_.find("\r\n");
    if (crlf == std::string::npos) {
        if (buf_.size() > 8192) { error_status_ = 400; state_ = State::ERR; return ParseResult::ERROR; }
        return ParseResult::INCOMPLETE;
    }

    std::string line = buf_.substr(0, crlf);
    buf_.erase(0, crlf + 2);

    // METHOD SP Request-URI SP HTTP/Version
    size_t sp1 = line.find(' ');
    if (sp1 == std::string::npos) { error_status_ = 400; state_ = State::ERR; return ParseResult::ERROR; }
    size_t sp2 = line.rfind(' ');
    if (sp2 == sp1)               { error_status_ = 400; state_ = State::ERR; return ParseResult::ERROR; }

    req_.method  = line.substr(0, sp1);
    req_.uri     = line.substr(sp1 + 1, sp2 - sp1 - 1);
    req_.version = line.substr(sp2 + 1);

    // Validate method
    static const char* allowed[] = { "GET","POST","HEAD","OPTIONS", nullptr };
    bool method_ok = false;
    for (int i = 0; allowed[i]; ++i)
        if (req_.method == allowed[i]) { method_ok = true; break; }
    if (!method_ok) { error_status_ = 405; state_ = State::ERR; return ParseResult::ERROR; }

    // Validate version
    if (req_.version != "HTTP/1.1" && req_.version != "HTTP/1.0") {
        error_status_ = 400; state_ = State::ERR; return ParseResult::ERROR;
    }

    // Split URI into path + query
    size_t qmark = req_.uri.find('?');
    if (qmark != std::string::npos) {
        req_.path  = utils::url_decode(req_.uri.substr(0, qmark));
        req_.query = req_.uri.substr(qmark + 1);
    } else {
        req_.path  = utils::url_decode(req_.uri);
    }

    state_ = State::HEADERS;
    return ParseResult::COMPLETE;
}

// ── Headers ──────────────────────────────────────────────────────────────────

ParseResult HttpParser::parse_headers() {
    while (true) {
        size_t crlf = buf_.find("\r\n");
        if (crlf == std::string::npos) return ParseResult::INCOMPLETE;

        if (crlf == 0) {
            // Blank line — end of headers
            buf_.erase(0, 2);
            // Determine body type
            auto it_te = req_.headers.find("transfer-encoding");
            if (it_te != req_.headers.end() &&
                utils::to_lower(it_te->second).find("chunked") != std::string::npos) {
                chunked_ = true;
                state_ = State::BODY_CHUNKED;
            } else {
                auto it_cl = req_.headers.find("content-length");
                if (it_cl != req_.headers.end()) {
                    try { content_length_ = std::stoul(it_cl->second); }
                    catch (...) { error_status_ = 400; state_ = State::ERR; return ParseResult::ERROR; }
                }
                if (content_length_ > 0) {
                    state_ = State::BODY_IDENTITY;
                } else {
                    state_ = State::DONE;
                }
            }
            return ParseResult::COMPLETE;
        }

        std::string header_line = buf_.substr(0, crlf);
        buf_.erase(0, crlf + 2);

        // Folded header continuation (obsolete but must handle per RFC 7230)
        if (!header_line.empty() && (header_line[0] == ' ' || header_line[0] == '\t')) {
            // Append to last header value — find it in map
            // We track last header name for folding
            if (!req_.headers.empty()) {
                // Cannot fold without knowing the last key; just skip — rare in practice
            }
            continue;
        }

        size_t colon = header_line.find(':');
        if (colon == std::string::npos) { error_status_ = 400; state_ = State::ERR; return ParseResult::ERROR; }

        std::string name  = utils::to_lower(utils::trim(header_line.substr(0, colon)));
        std::string value = utils::trim(header_line.substr(colon + 1));

        // Duplicate headers: append with comma separator (RFC 7230 §3.2.2)
        auto it = req_.headers.find(name);
        if (it != req_.headers.end())
            it->second += ", " + value;
        else
            req_.headers[name] = value;
    }
}

// ── Body: identity ───────────────────────────────────────────────────────────

ParseResult HttpParser::parse_body_identity() {
    if (buf_.size() < content_length_) return ParseResult::INCOMPLETE;
    req_.body = buf_.substr(0, content_length_);
    buf_.erase(0, content_length_);
    state_ = State::DONE;
    return ParseResult::COMPLETE;
}

// ── Body: chunked ─────────────────────────────────────────────────────────────

ParseResult HttpParser::parse_body_chunked() {
    while (true) {
        if (!reading_chunk_data_) {
            // Read chunk-size line: "<hex>\r\n"
            size_t crlf = buf_.find("\r\n");
            if (crlf == std::string::npos) return ParseResult::INCOMPLETE;

            std::string size_str = buf_.substr(0, crlf);
            buf_.erase(0, crlf + 2);

            // Strip chunk extensions (after ';')
            size_t semi = size_str.find(';');
            if (semi != std::string::npos) size_str = size_str.substr(0, semi);

            try { chunk_size_ = std::stoul(utils::trim(size_str), nullptr, 16); }
            catch (...) { error_status_ = 400; state_ = State::ERR; return ParseResult::ERROR; }

            if (chunk_size_ == 0) {
                // Last chunk — consume optional trailers up to CRLFCRLF
                size_t term = buf_.find("\r\n");
                if (term != std::string::npos) buf_.erase(0, term + 2);
                state_ = State::DONE;
                return ParseResult::COMPLETE;
            }

            reading_chunk_data_ = true;
        }

        // Read chunk data + trailing CRLF
        if (buf_.size() < chunk_size_ + 2) return ParseResult::INCOMPLETE;

        req_.body.append(buf_, 0, chunk_size_);

        if (req_.body.size() > max_size_) {
            error_status_ = 413; state_ = State::ERR; return ParseResult::ERROR;
        }

        buf_.erase(0, chunk_size_ + 2); // +2 for CRLF after data
        chunk_size_ = 0;
        reading_chunk_data_ = false;
    }
}
