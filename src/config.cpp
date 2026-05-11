#include "config.hpp"
#include "logger.hpp"
#include "utils.hpp"
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <cstring>
#include <iostream>

// ── INI file parser ────────────────────────────────────────────────────────

bool parse_config_file(const std::string& path, Config& cfg) {
    std::ifstream f(path);
    if (!f.is_open()) {
        std::cerr << "Cannot open config file: " << path << "\n";
        return false;
    }

    std::string line;
    std::string current_section;
    int lineno = 0;
    bool ok = true;

    while (std::getline(f, line)) {
        ++lineno;
        std::string s = utils::trim(line);
        if (s.empty() || s[0] == '#' || s[0] == ';') continue;

        // Section header [vhost "hostname"]
        if (s.front() == '[') {
            size_t end = s.rfind(']');
            if (end == std::string::npos) {
                std::cerr << path << ":" << lineno << ": malformed section\n";
                ok = false;
                continue;
            }
            current_section = utils::trim(s.substr(1, end - 1));
            continue;
        }

        // key = value
        size_t eq = s.find('=');
        if (eq == std::string::npos) {
            std::cerr << path << ":" << lineno << ": expected 'key = value'\n";
            ok = false;
            continue;
        }
        std::string key = utils::trim(s.substr(0, eq));
        std::string val = utils::trim(s.substr(eq + 1));

        // Strip inline comment
        size_t hash = val.find('#');
        if (hash != std::string::npos)
            val = utils::trim(val.substr(0, hash));

        if (current_section.empty()) {
            // Global section
            if      (key == "host")              cfg.host             = val;
            else if (key == "port")              cfg.port             = static_cast<uint16_t>(std::stoul(val));
            else if (key == "root_dir")          cfg.root_dir         = val;
            else if (key == "dir_listing")       cfg.dir_listing      = (val == "true" || val == "1");
            else if (key == "thread_count")      cfg.thread_count     = std::stoul(val);
            else if (key == "max_request_size")  cfg.max_request_size = std::stoul(val);
            else if (key == "keepalive_timeout") cfg.keepalive_timeout = std::stoi(val);
            else if (key == "cache_max_entries") cfg.cache_max_entries = std::stoul(val);
            else if (key == "cache_max_bytes")   cfg.cache_max_bytes   = std::stoul(val);
            else if (key == "log_level")         cfg.log_level         = val;
            else {
                std::cerr << path << ":" << lineno << ": unknown key '" << key << "'\n";
            }
        } else if (current_section.rfind("vhost", 0) == 0) {
            // [vhost "hostname"]  or [vhost hostname]
            std::string host = current_section.size() > 5
                ? utils::trim(current_section.substr(5)) : "";
            // Strip quotes
            if (host.size() >= 2 && host.front() == '"' && host.back() == '"')
                host = host.substr(1, host.size() - 2);
            if (!host.empty() && key == "root_dir")
                cfg.vhosts[host] = val;
        }
    }
    return ok;
}

// ── CLI parser ─────────────────────────────────────────────────────────────

bool parse_cli(int argc, char* argv[], Config& cfg, std::string& config_path) {
    config_path = "server.conf"; // default
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--help" || arg == "-h") {
            print_usage(argv[0]);
            return false;
        } else if (arg == "--config" && i + 1 < argc) {
            config_path = argv[++i];
        } else if (arg == "--port" && i + 1 < argc) {
            try { cfg.port = static_cast<uint16_t>(std::stoul(argv[++i])); }
            catch (...) { std::cerr << "Bad --port value\n"; return false; }
        } else if (arg == "--root" && i + 1 < argc) {
            cfg.root_dir = argv[++i];
        } else if (arg == "--threads" && i + 1 < argc) {
            try { cfg.thread_count = std::stoul(argv[++i]); }
            catch (...) { std::cerr << "Bad --threads value\n"; return false; }
        } else if (arg == "--log-level" && i + 1 < argc) {
            cfg.log_level = argv[++i];
        } else {
            std::cerr << "Unknown argument: " << arg << "\n";
            print_usage(argv[0]);
            return false;
        }
    }
    return true;
}

void print_usage(const char* prog) {
    std::cerr
        << "Usage: " << prog << " [options]\n"
        << "  --config <path>     Config file path (default: server.conf)\n"
        << "  --port <port>       Override listen port\n"
        << "  --root <dir>        Override static file root directory\n"
        << "  --threads <n>       Override worker thread count\n"
        << "  --log-level <lvl>   DEBUG|INFO|WARN|ERROR\n"
        << "  --help              Show this message\n";
}
