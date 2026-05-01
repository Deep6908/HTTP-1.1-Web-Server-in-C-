#pragma once
#include <string>
#include <vector>
#include <functional>
#include <unistd.h>
#include <cerrno>
#include <cstring>
#include <ctime>
#include <climits>

namespace utils {

/// RAII wrapper for raw POSIX file descriptors — move-only, closes on destruction
class FileDescriptor {
public:
    explicit FileDescriptor(int fd = -1) noexcept : fd_(fd) {}
    ~FileDescriptor() noexcept { close_now(); }

    FileDescriptor(FileDescriptor&& o) noexcept : fd_(o.fd_) { o.fd_ = -1; }
    FileDescriptor& operator=(FileDescriptor&& o) noexcept {
        if (this != &o) { close_now(); fd_ = o.fd_; o.fd_ = -1; }
        return *this;
    }
    FileDescriptor(const FileDescriptor&) = delete;
    FileDescriptor& operator=(const FileDescriptor&) = delete;

    int  get()     const noexcept { return fd_; }
    bool valid()   const noexcept { return fd_ >= 0; }
    int  release() noexcept       { int f = fd_; fd_ = -1; return f; }
    void reset(int fd = -1) noexcept { close_now(); fd_ = fd; }

private:
    void close_now() noexcept { if (fd_ >= 0) { ::close(fd_); fd_ = -1; } }
    int fd_;
};

/// Generic scope-exit guard
class ScopeGuard {
public:
    explicit ScopeGuard(std::function<void()> fn) : fn_(std::move(fn)) {}
    ~ScopeGuard() { if (active_) fn_(); }
    void dismiss() noexcept { active_ = false; }
    ScopeGuard(const ScopeGuard&) = delete;
    ScopeGuard& operator=(const ScopeGuard&) = delete;
private:
    std::function<void()> fn_;
    bool active_ = true;
};

/// Remove leading/trailing ASCII whitespace
std::string trim(const std::string& s);

/// ASCII lowercase
std::string to_lower(const std::string& s);

/// Split string by a single delimiter character
std::vector<std::string> split(const std::string& s, char delim);

/// Percent-decode a URL-encoded string
std::string url_decode(const std::string& s);

/// Format errno as "description (errno=N)"; pass 0 to use current errno
std::string errno_str(int err = 0);

/// Format time_t as RFC 7231 HTTP date ("Mon, 01 Jan 2024 00:00:00 GMT")
std::string format_http_date(time_t t);

/// Parse RFC 7231 / RFC 850 / ANSI-C date string → time_t; -1 on failure
time_t parse_http_date(const std::string& s);

/// Return true if path is strictly under root (prevents traversal)
bool path_is_safe(const std::string& root, const std::string& path);

/// Hex-encode arbitrary bytes (used for ETags)
std::string hex_encode(const void* data, size_t len);

} // namespace utils
