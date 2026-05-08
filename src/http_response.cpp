#include "http_response.hpp"
#include <sstream>
#include <iomanip>
#include <algorithm>

// ── reason_phrase ────────────────────────────────────────────────────────────

const char* reason_phrase(int code) noexcept {
    switch (code) {
        case 200: return "OK";
        case 206: return "Partial Content";
        case 304: return "Not Modified";
        case 400: return "Bad Request";
        case 404: return "Not Found";
        case 405: return "Method Not Allowed";
        case 413: return "Content Too Large";
        case 416: return "Range Not Satisfiable";
        case 500: return "Internal Server Error";
        case 503: return "Service Unavailable";
        default:  return "Unknown";
    }
}

// ── HttpResponse methods ─────────────────────────────────────────────────────

void HttpResponse::add_header(std::string name, std::string value) {
    headers.emplace_back(std::move(name), std::move(value));
}

void HttpResponse::set_status(int code, std::string reason_phrase_str) {
    status = code;
    reason = reason_phrase_str.empty()
             ? std::string(::reason_phrase(code))
             : std::move(reason_phrase_str);
}

std::string HttpResponse::serialize_headers() const {
    std::ostringstream oss;
    oss << "HTTP/1.1 " << status << " " << reason << "\r\n";
    for (auto& [k, v] : headers)
        oss << k << ": " << v << "\r\n";
    oss << "\r\n";
    return oss.str();
}

std::string HttpResponse::serialize() const {
    std::string out = serialize_headers();
    out += body;
    return out;
}

std::string HttpResponse::make_chunk(const char* data, size_t len) {
    std::ostringstream oss;
    oss << std::hex << len << "\r\n";
    oss.write(data, static_cast<std::streamsize>(len));
    oss << "\r\n";
    return oss.str();
}

std::string HttpResponse::last_chunk() {
    return "0\r\n\r\n";
}

// ── Error response factories ──────────────────────────────────────────────────

static HttpResponse make_html_error(int code, const std::string& detail) {
    HttpResponse r;
    r.set_status(code);
    r.body = "<html><head><title>" + std::to_string(code) + " " + r.reason +
             "</title></head><body><h1>" + std::to_string(code) + " " + r.reason + "</h1>" +
             (detail.empty() ? "" : "<p>" + detail + "</p>") +
             "<hr><em>http_server/1.0</em></body></html>";
    r.add_header("Content-Type",   "text/html; charset=utf-8");
    r.add_header("Content-Length", std::to_string(r.body.size()));
    return r;
}

HttpResponse HttpResponse::make_400(const std::string& detail) {
    return make_html_error(400, detail);
}
HttpResponse HttpResponse::make_404(const std::string& path) {
    return make_html_error(404, path.empty() ? "" : "Not found: " + path);
}
HttpResponse HttpResponse::make_405(const std::string& allowed) {
    HttpResponse r = make_html_error(405, "");
    r.add_header("Allow", allowed);
    return r;
}
HttpResponse HttpResponse::make_413() {
    return make_html_error(413, "Request entity too large.");
}
HttpResponse HttpResponse::make_500() {
    return make_html_error(500, "An internal server error occurred.");
}
HttpResponse HttpResponse::make_503() {
    return make_html_error(503, "Service temporarily unavailable.");
}
HttpResponse HttpResponse::make_304(const std::string& etag,
                                     const std::string& last_modified) {
    HttpResponse r;
    r.set_status(304);
    if (!etag.empty())          r.add_header("ETag",          etag);
    if (!last_modified.empty()) r.add_header("Last-Modified", last_modified);
    return r;
}
HttpResponse HttpResponse::make_206(const std::string& content_type,
                                     size_t start, size_t end, size_t total,
                                     const std::string& body_slice) {
    HttpResponse r;
    r.set_status(206);
    r.add_header("Content-Type",   content_type);
    r.add_header("Content-Range",  "bytes " + std::to_string(start) + "-" +
                                    std::to_string(end) + "/" + std::to_string(total));
    r.add_header("Content-Length", std::to_string(body_slice.size()));
    r.body = body_slice;
    return r;
}
