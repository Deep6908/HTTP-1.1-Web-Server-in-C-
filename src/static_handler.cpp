#include "static_handler.hpp"
#include "logger.hpp"
#include "utils.hpp"

#include <sys/stat.h>
#include <sys/inotify.h>
#include <dirent.h>
#include <fcntl.h>
#include <unistd.h>

#include <fstream>
#include <sstream>
#include <cstring>
#include <ctime>
#include <algorithm>

// ── MIME table ────────────────────────────────────────────────────────────────

std::string StaticHandler::detect_mime(const std::string& path) {
    static const std::pair<const char*, const char*> table[] = {
        { ".html",  "text/html; charset=utf-8" },
        { ".htm",   "text/html; charset=utf-8" },
        { ".css",   "text/css; charset=utf-8"  },
        { ".js",    "application/javascript"   },
        { ".json",  "application/json"         },
        { ".xml",   "application/xml"          },
        { ".txt",   "text/plain; charset=utf-8"},
        { ".md",    "text/plain; charset=utf-8"},
        { ".png",   "image/png"  },
        { ".jpg",   "image/jpeg" },
        { ".jpeg",  "image/jpeg" },
        { ".gif",   "image/gif"  },
        { ".ico",   "image/x-icon" },
        { ".svg",   "image/svg+xml" },
        { ".webp",  "image/webp" },
        { ".pdf",   "application/pdf" },
        { ".woff",  "font/woff"  },
        { ".woff2", "font/woff2" },
        { ".ttf",   "font/ttf"   },
        { ".mp4",   "video/mp4"  },
        { ".webm",  "video/webm" },
        { nullptr,  nullptr      }
    };
    size_t dot = path.rfind('.');
    if (dot != std::string::npos) {
        std::string ext = utils::to_lower(path.substr(dot));
        for (int i = 0; table[i].first; ++i)
            if (ext == table[i].first) return table[i].second;
    }
    return "application/octet-stream";
}

// ── Constructor / Destructor ──────────────────────────────────────────────────

StaticHandler::StaticHandler(const Config& cfg, LruCache& cache)
    : cfg_(cfg), cache_(cache) {

    int ifd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (ifd < 0) {
        LOG_WARN("-", "inotify_init1 failed: " + utils::errno_str());
    } else {
        inotify_fd_.reset(ifd);
        // Watch the default root_dir
        int wd = inotify_add_watch(ifd, cfg_.root_dir.c_str(),
                                   IN_MODIFY | IN_DELETE | IN_MOVED_FROM | IN_CREATE);
        if (wd >= 0) wd_to_path_[wd] = "/";

        // Watch vhost roots too
        for (auto& [host, root] : cfg_.vhosts) {
            int wd2 = inotify_add_watch(ifd, root.c_str(),
                                        IN_MODIFY | IN_DELETE | IN_MOVED_FROM | IN_CREATE);
            if (wd2 >= 0) wd_to_path_[wd2] = "/";
        }

        inotify_thread_ = std::thread(&StaticHandler::inotify_loop, this);
    }
}

StaticHandler::~StaticHandler() { stop(); }

void StaticHandler::stop() {
    running_ = false;
    if (inotify_thread_.joinable()) inotify_thread_.join();
}

// ── inotify watcher ───────────────────────────────────────────────────────────

void StaticHandler::inotify_loop() {
    constexpr size_t BUFSIZE = sizeof(inotify_event) + NAME_MAX + 1;
    char buf[BUFSIZE * 16];

    while (running_) {
        ssize_t n = read(inotify_fd_.get(), buf, sizeof(buf));
        if (n <= 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                struct timespec ts{ 0, 100'000'000 }; // 100ms sleep
                nanosleep(&ts, nullptr);
                continue;
            }
            if (errno == EINTR) continue;
            break;
        }
        for (char* p = buf; p < buf + n;) {
            auto* ev = reinterpret_cast<inotify_event*>(p);
            if (ev->len > 0) {
                auto wit = wd_to_path_.find(ev->wd);
                if (wit != wd_to_path_.end()) {
                    std::string url_path = wit->second + std::string(ev->name);
                    LOG_DEBUG("-", "inotify: invalidating " + url_path);
                    cache_.invalidate(url_path);
                }
            }
            p += sizeof(inotify_event) + ev->len;
        }
    }
}

// ── Root dir selection ────────────────────────────────────────────────────────

std::string StaticHandler::root_for_host(const std::string& host) const {
    // Strip port from Host header value
    std::string h = host;
    size_t colon = h.rfind(':');
    if (colon != std::string::npos) h = h.substr(0, colon);

    auto it = cfg_.vhosts.find(h);
    return (it != cfg_.vhosts.end()) ? it->second : cfg_.root_dir;
}

// ── Main handler entry point ──────────────────────────────────────────────────

HttpResponse StaticHandler::handle(const HttpRequest& req,
                                    const std::string& client_addr) {
    // OPTIONS — respond without touching files
    if (req.method == "OPTIONS") {
        HttpResponse r;
        r.set_status(200);
        r.add_header("Allow",          "GET, HEAD, POST, OPTIONS");
        r.add_header("Content-Length", "0");
        return r;
    }

    std::string root = root_for_host(req.get_header("host"));

    // Sanitise URL path
    std::string rel = req.path;
    if (rel.empty() || rel[0] != '/') rel = "/" + rel;

    // Prevent directory traversal
    std::string local = root + rel;
    if (!utils::path_is_safe(root, local)) {
        LOG_WARN(client_addr, "Path traversal attempt: " + req.path);
        return HttpResponse::make_404(req.path);
    }

    struct stat st{};
    if (::stat(local.c_str(), &st) != 0) {
        if (errno == ENOENT || errno == ENOTDIR)
            return HttpResponse::make_404(req.path);
        return HttpResponse::make_500();
    }

    if (S_ISDIR(st.st_mode)) {
        // Try index.html first
        std::string index = local + "/index.html";
        struct stat ist{};
        if (::stat(index.c_str(), &ist) == 0 && S_ISREG(ist.st_mode))
            return serve_file(index, req, rel + "/index.html");
        if (cfg_.dir_listing)
            return serve_directory(local, rel);
        return HttpResponse::make_404(req.path);
    }

    if (!S_ISREG(st.st_mode))
        return HttpResponse::make_404(req.path);

    return serve_file(local, req, rel);
}

// ── serve_file ────────────────────────────────────────────────────────────────

HttpResponse StaticHandler::serve_file(const std::string& local_path,
                                        const HttpRequest& req,
                                        const std::string& url_path) {
    // Try cache first
    auto cached = cache_.get(url_path);
    if (cached) {
        // Conditional GET
        std::string inm = req.get_header("if-none-match");
        if (!inm.empty() && (inm == cached->etag || inm == "*"))
            return HttpResponse::make_304(cached->etag, cached->last_modified);

        std::string ims = req.get_header("if-modified-since");
        if (!ims.empty()) {
            time_t since = utils::parse_http_date(ims);
            if (since != static_cast<time_t>(-1) && cached->mtime <= since)
                return HttpResponse::make_304(cached->etag, cached->last_modified);
        }

        // Range request?
        std::string range_hdr = req.get_header("range");
        if (!range_hdr.empty() && range_hdr.rfind("bytes=", 0) == 0) {
            std::string spec = range_hdr.substr(6);
            size_t dash = spec.find('-');
            if (dash != std::string::npos) {
                size_t total = cached->body.size();
                size_t start = 0, end = total - 1;
                try {
                    if (dash > 0)        start = std::stoul(spec.substr(0, dash));
                    if (dash + 1 < spec.size()) end = std::stoul(spec.substr(dash + 1));
                } catch (...) { start = 0; end = total - 1; }
                if (start > end || end >= total) {
                    HttpResponse r;
                    r.set_status(416);
                    r.add_header("Content-Range", "bytes */" + std::to_string(total));
                    r.add_header("Content-Length", "0");
                    return r;
                }
                if (req.method != "HEAD")
                    return HttpResponse::make_206(cached->content_type, start, end, total,
                                                  cached->body.substr(start, end - start + 1));
            }
        }

        HttpResponse r;
        r.set_status(200);
        r.add_header("Content-Type",   cached->content_type);
        r.add_header("Content-Length", std::to_string(cached->body.size()));
        r.add_header("ETag",           cached->etag);
        r.add_header("Last-Modified",  cached->last_modified);
        r.add_header("Cache-Control",  "public, max-age=3600");
        if (req.method != "HEAD") r.body = cached->body;
        return r;
    }

    // Cache miss — read from disk
    struct stat st{};
    if (::stat(local_path.c_str(), &st) != 0) return HttpResponse::make_404(url_path);

    std::ifstream file(local_path, std::ios::binary);
    if (!file.is_open()) return HttpResponse::make_500();

    std::string body((std::istreambuf_iterator<char>(file)),
                      std::istreambuf_iterator<char>());
    file.close();

    // Build cache entry
    std::string etag = "\"" + utils::hex_encode(&st.st_mtime, sizeof(st.st_mtime)) +
                       utils::hex_encode(&st.st_size, sizeof(st.st_size)) + "\"";
    std::string lm   = utils::format_http_date(st.st_mtime);
    std::string ct   = detect_mime(local_path);

    auto entry = std::make_shared<CacheEntry>();
    entry->content_type  = ct;
    entry->etag          = etag;
    entry->last_modified = lm;
    entry->body          = body;
    entry->mtime         = st.st_mtime;
    entry->size          = body.size();

    cache_.put(url_path, entry);

    // Conditional GET
    std::string inm = req.get_header("if-none-match");
    if (!inm.empty() && (inm == etag || inm == "*"))
        return HttpResponse::make_304(etag, lm);

    std::string ims = req.get_header("if-modified-since");
    if (!ims.empty()) {
        time_t since = utils::parse_http_date(ims);
        if (since != static_cast<time_t>(-1) && st.st_mtime <= since)
            return HttpResponse::make_304(etag, lm);
    }

    // Range request
    std::string range_hdr = req.get_header("range");
    if (!range_hdr.empty() && range_hdr.rfind("bytes=", 0) == 0) {
        std::string spec = range_hdr.substr(6);
        size_t dash = spec.find('-');
        if (dash != std::string::npos) {
            size_t total = body.size();
            size_t start = 0, end = total > 0 ? total - 1 : 0;
            try {
                if (dash > 0)               start = std::stoul(spec.substr(0, dash));
                if (dash + 1 < spec.size()) end   = std::stoul(spec.substr(dash + 1));
            } catch (...) {}
            if (start <= end && end < total) {
                if (req.method != "HEAD")
                    return HttpResponse::make_206(ct, start, end, total,
                                                  body.substr(start, end - start + 1));
            }
        }
    }

    HttpResponse r;
    r.set_status(200);
    r.add_header("Content-Type",   ct);
    r.add_header("Content-Length", std::to_string(body.size()));
    r.add_header("ETag",           etag);
    r.add_header("Last-Modified",  lm);
    r.add_header("Cache-Control",  "public, max-age=3600");
    if (req.method != "HEAD") r.body = body;
    return r;
}

// ── serve_directory ───────────────────────────────────────────────────────────

HttpResponse StaticHandler::serve_directory(const std::string& local_path,
                                             const std::string& url_path) {
    DIR* dir = opendir(local_path.c_str());
    if (!dir) return HttpResponse::make_500();

    std::ostringstream html;
    html << "<!DOCTYPE html><html><head><meta charset='utf-8'>"
         << "<title>Index of " << url_path << "</title>"
         << "<style>body{font-family:monospace;padding:2em}"
         << "a{display:block;padding:2px}</style></head>"
         << "<body><h1>Index of " << url_path << "</h1><hr><pre>";

    struct dirent* ent;
    while ((ent = readdir(dir)) != nullptr) {
        std::string name(ent->d_name);
        if (name == ".") continue;
        html << "<a href='" << name << (ent->d_type == DT_DIR ? "/" : "")
             << "'>" << name << (ent->d_type == DT_DIR ? "/" : "") << "</a>";
    }
    closedir(dir);

    html << "</pre><hr></body></html>";

    HttpResponse r;
    r.set_status(200);
    r.body = html.str();
    r.add_header("Content-Type",   "text/html; charset=utf-8");
    r.add_header("Content-Length", std::to_string(r.body.size()));
    return r;
}
