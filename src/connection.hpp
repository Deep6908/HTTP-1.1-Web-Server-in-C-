#pragma once
#include "utils.hpp"
#include "config.hpp"
#include "http_parser.hpp"
#include "http_response.hpp"
#include "static_handler.hpp"
#include <string>
#include <cstdint>

/// Per-connection state machine: read → parse → route → respond → (keep-alive loop)
/// Runs entirely inside a worker thread; uses blocking I/O with SO_RCVTIMEO.
class Connection {
public:
    Connection(int fd,
               const std::string& client_ip,
               uint16_t           client_port,
               const Config&      cfg,
               StaticHandler&     handler);

    /// Drive the full HTTP lifecycle; returns when the connection is done.
    void run();

private:
    /// Read bytes from socket until a complete HTTP request is parsed.
    /// Returns false on timeout, disconnect, or fatal parse error.
    bool read_request(HttpParser& parser);

    /// Write all bytes in buf; returns false on any send error.
    bool write_all(const char* buf, size_t len);

    /// Write an HttpResponse to the socket.
    bool write_response(const HttpResponse& resp);

    /// Route a parsed request to the appropriate handler.
    HttpResponse route(const HttpRequest& req);

    utils::FileDescriptor fd_;
    std::string           client_addr_; ///< "ip:port" string used in logs
    const Config&         cfg_;
    StaticHandler&        handler_;
    HttpParser            parser_;      ///< reusable parser (reset per request)
};
