#include "connection.hpp"
#include "logger.hpp"
#include "utils.hpp"

#include <sys/socket.h>
#include <sys/uio.h>
#include <unistd.h>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <sstream>

// ── Constructor ───────────────────────────────────────────────────────────────

Connection::Connection(int fd,
                       const std::string& client_ip,
                       uint16_t           client_port,
                       const Config&      cfg,
                       StaticHandler&     handler)
    : fd_(fd)
    , client_addr_(client_ip + ":" + std::to_string(client_port))
    , cfg_(cfg)
    , handler_(handler)
    , parser_(cfg_.max_request_size)
{
    // Set receive timeout for the keep-alive window
    if (cfg_.keepalive_timeout > 0) {
        struct timeval tv;
        tv.tv_sec  = cfg_.keepalive_timeout;
        tv.tv_usec = 0;
        setsockopt(fd_.get(), SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    }
}

// ── run ───────────────────────────────────────────────────────────────────────

void Connection::run() {
    LOG_DEBUG(client_addr_, "Connection opened");

    bool keep_alive = true;
    while (keep_alive) {
        parser_.reset();

        // Read one full request
        if (!read_request(parser_)) break;

        const HttpRequest& req = parser_.request();

        auto t0 = std::chrono::steady_clock::now();
        HttpResponse resp = route(req);
        auto t1 = std::chrono::steady_clock::now();
        long ms = std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count();

        // Keep-alive decision
        keep_alive = req.keep_alive();
        if (!keep_alive)
            resp.add_header("Connection", "close");
        else
            resp.add_header("Connection", "keep-alive");

        // Log: method URI status bytes latency
        {
            std::ostringstream oss;
            oss << req.method << " " << req.uri
                << " " << resp.status
                << " " << resp.body.size()
                << " " << ms << "ms";
            LOG_INFO(client_addr_, oss.str());
        }

        if (!write_response(resp)) break;
    }

    LOG_DEBUG(client_addr_, "Connection closed");
}

// ── read_request ──────────────────────────────────────────────────────────────

bool Connection::read_request(HttpParser& parser) {
    char buf[16384];
    while (true) {
        ssize_t n = ::read(fd_.get(), buf, sizeof(buf));
        if (n == 0) return false; // Client closed connection
        if (n < 0) {
            if (errno == EINTR) continue;
            if (errno == EAGAIN || errno == EWOULDBLOCK || errno == ETIMEDOUT) {
                // Timeout on SO_RCVTIMEO
                LOG_DEBUG(client_addr_, "Read timeout");
                return false;
            }
            LOG_DEBUG(client_addr_, "Read error: " + utils::errno_str());
            return false;
        }

        ParseResult r = parser.feed(buf, static_cast<size_t>(n));
        if (r == ParseResult::COMPLETE) return true;
        if (r == ParseResult::ERROR) {
            int status = parser.error_status();
            HttpResponse err;
            if (status == 400)      err = HttpResponse::make_400();
            else if (status == 405) err = HttpResponse::make_405();
            else                    err = HttpResponse::make_413();
            err.add_header("Connection", "close");
            write_response(err);
            return false;
        }
        // INCOMPLETE — keep reading
    }
}

// ── route ─────────────────────────────────────────────────────────────────────

HttpResponse Connection::route(const HttpRequest& req) {
    try {
        return handler_.handle(req, client_addr_);
    } catch (const std::exception& e) {
        LOG_ERROR(client_addr_, std::string("Handler exception: ") + e.what());
        return HttpResponse::make_500();
    } catch (...) {
        LOG_ERROR(client_addr_, "Handler: unknown exception");
        return HttpResponse::make_500();
    }
}

// ── write helpers ─────────────────────────────────────────────────────────────

bool Connection::write_all(const char* buf, size_t len) {
    size_t sent = 0;
    while (sent < len) {
        ssize_t n = ::write(fd_.get(), buf + sent, len - sent);
        if (n < 0) {
            if (errno == EINTR) continue;
            LOG_DEBUG(client_addr_, "Write error: " + utils::errno_str());
            return false;
        }
        sent += static_cast<size_t>(n);
    }
    return true;
}

bool Connection::write_response(const HttpResponse& resp) {
    // Use writev for scatter-gather: send headers + body in one syscall
    std::string headers = resp.serialize_headers();

    if (resp.body.empty()) {
        return write_all(headers.data(), headers.size());
    }

    struct iovec iov[2];
    iov[0].iov_base = const_cast<char*>(headers.data());
    iov[0].iov_len  = headers.size();
    iov[1].iov_base = const_cast<char*>(resp.body.data());
    iov[1].iov_len  = resp.body.size();

    size_t total = headers.size() + resp.body.size();
    size_t sent  = 0;
    int    idx   = 0;

    while (sent < total) {
        ssize_t n = ::writev(fd_.get(), iov + idx, 2 - idx);
        if (n < 0) {
            if (errno == EINTR) continue;
            LOG_DEBUG(client_addr_, "Writev error: " + utils::errno_str());
            return false;
        }
        sent += static_cast<size_t>(n);
        // Advance iov pointers past written bytes
        size_t remaining = static_cast<size_t>(n);
        while (idx < 2 && remaining >= iov[idx].iov_len) {
            remaining -= iov[idx].iov_len;
            iov[idx].iov_len  = 0;
            ++idx;
        }
        if (idx < 2 && remaining > 0) {
            iov[idx].iov_base = static_cast<char*>(iov[idx].iov_base) + remaining;
            iov[idx].iov_len -= remaining;
        }
    }
    return true;
}
