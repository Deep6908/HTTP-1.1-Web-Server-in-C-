#include "utils.hpp"
#include <algorithm>
#include <sstream>
#include <iomanip>
#include <cstdlib>
#include <cerrno>
#include <cstring>
#include <ctime>
#include <climits>
#include <sys/stat.h>

namespace utils {

std::string trim(const std::string& s) {
    const char* ws = " \t\r\n";
    size_t start = s.find_first_not_of(ws);
    if (start == std::string::npos) return {};
    size_t end = s.find_last_not_of(ws);
    return s.substr(start, end - start + 1);
}

std::string to_lower(const std::string& s) {
    std::string r = s;
    std::transform(r.begin(), r.end(), r.begin(),
                   [](unsigned char c){ return static_cast<char>(std::tolower(c)); });
    return r;
}

std::vector<std::string> split(const std::string& s, char delim) {
    std::vector<std::string> tokens;
    std::istringstream ss(s);
    std::string token;
    while (std::getline(ss, token, delim))
        tokens.push_back(token);
    return tokens;
}

std::string url_decode(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size()) {
            char hex[3] = { s[i+1], s[i+2], '\0' };
            char* end;
            long val = std::strtol(hex, &end, 16);
            if (end == hex + 2) {
                out += static_cast<char>(val);
                i += 2;
                continue;
            }
        } else if (s[i] == '+') {
            out += ' ';
            continue;
        }
        out += s[i];
    }
    return out;
}

std::string errno_str(int err) {
    if (err == 0) err = errno;
    char buf[256];
    // POSIX-safe strerror_r
#if (_POSIX_C_SOURCE >= 200112L) && !defined(_GNU_SOURCE)
    strerror_r(err, buf, sizeof(buf));
    return std::string(buf) + " (errno=" + std::to_string(err) + ")";
#else
    char* msg = strerror_r(err, buf, sizeof(buf));
    return std::string(msg) + " (errno=" + std::to_string(err) + ")";
#endif
}

std::string format_http_date(time_t t) {
    struct tm tm_buf;
    gmtime_r(&t, &tm_buf);
    char buf[64];
    strftime(buf, sizeof(buf), "%a, %d %b %Y %H:%M:%S GMT", &tm_buf);
    return std::string(buf);
}

time_t parse_http_date(const std::string& s) {
    struct tm tm_buf{};
    // Try RFC 7231 / RFC 1123 format first
    const char* formats[] = {
        "%a, %d %b %Y %H:%M:%S GMT",   // RFC 7231
        "%A, %d-%b-%y %H:%M:%S GMT",   // RFC 850
        "%a %b %e %H:%M:%S %Y",        // ANSI C
    };
    for (const char* fmt : formats) {
        tm_buf = {};
        char* p = strptime(s.c_str(), fmt, &tm_buf);
        if (p != nullptr) {
            time_t t = timegm(&tm_buf);
            return t;
        }
    }
    return static_cast<time_t>(-1);
}

bool path_is_safe(const std::string& root, const std::string& path) {
    char resolved_root[PATH_MAX];
    char resolved_path[PATH_MAX];

    if (!realpath(root.c_str(), resolved_root)) return false;

    // path may not exist yet; walk up until we find an existing ancestor
    std::string p = path;
    while (!p.empty() && !realpath(p.c_str(), resolved_path)) {
        size_t slash = p.rfind('/');
        if (slash == std::string::npos) return false;
        p = p.substr(0, slash);
    }
    if (p.empty()) return false;

    std::string rroot(resolved_root);
    std::string rpath(resolved_path);

    // Ensure root ends with '/'
    if (!rroot.empty() && rroot.back() != '/') rroot += '/';
    return rpath.compare(0, rroot.size(), rroot) == 0
           || rpath == std::string(resolved_root);
}

std::string hex_encode(const void* data, size_t len) {
    const unsigned char* bytes = static_cast<const unsigned char*>(data);
    std::ostringstream oss;
    oss << std::hex << std::setfill('0');
    for (size_t i = 0; i < len; ++i)
        oss << std::setw(2) << static_cast<unsigned>(bytes[i]);
    return oss.str();
}

} // namespace utils
