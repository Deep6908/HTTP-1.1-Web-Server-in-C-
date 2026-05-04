#pragma once
#include "config.hpp"
#include "cache.hpp"
#include "http_parser.hpp"
#include "http_response.hpp"
#include "utils.hpp"
#include <string>
#include <unordered_map>
#include <thread>
#include <atomic>

/// Serves static files from a root directory.
/// Integrates ETag/Last-Modified caching, Range requests,
/// directory listing, and inotify-based cache invalidation.
class StaticHandler {
public:
    StaticHandler(const Config& cfg, LruCache& cache);
    ~StaticHandler();

    /// Produce a complete HttpResponse for the given parsed request.
    HttpResponse handle(const HttpRequest& req,
                        const std::string& client_addr);

    /// Stop the background inotify watcher thread.
    void stop();

private:
    HttpResponse serve_file(const std::string& local_path,
                            const HttpRequest& req,
                            const std::string& url_path);

    HttpResponse serve_directory(const std::string& local_path,
                                 const std::string& url_path);

    /// Return MIME type from file extension (e.g. ".html" → "text/html")
    static std::string detect_mime(const std::string& path);

    /// Return the root directory for the given Host header value
    std::string root_for_host(const std::string& host) const;

    /// Background thread: reads inotify events and calls cache_.invalidate()
    void inotify_loop();

    const Config&         cfg_;
    LruCache&             cache_;
    utils::FileDescriptor inotify_fd_;
    std::thread           inotify_thread_;
    std::atomic<bool>     running_{true};

    // inotify watch-descriptor → url-path prefix (for invalidation)
    std::unordered_map<int, std::string> wd_to_path_;
};
