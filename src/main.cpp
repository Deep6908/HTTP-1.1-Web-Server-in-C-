#include "config.hpp"
#include "logger.hpp"
#include "cache.hpp"
#include "static_handler.hpp"
#include "thread_pool.hpp"
#include "server.hpp"
#include "utils.hpp"

#include <csignal>
#include <iostream>
#include <stdexcept>
#include <thread>

// ── Signal handler ────────────────────────────────────────────────────────────

static void on_signal(int /*signo*/) {
    Server::request_shutdown();
}

// ── main ──────────────────────────────────────────────────────────────────────

int main(int argc, char* argv[]) {
    // ── 1. Parse CLI (get config path + any overrides) ─────────────────────
    Config cfg;
    std::string config_path;
    if (!parse_cli(argc, argv, cfg, config_path))
        return 1;

    // ── 2. Parse config file (CLI overrides take priority) ─────────────────
    if (!parse_config_file(config_path, cfg)) {
        std::cerr << "Warning: could not read config file '" << config_path
                  << "', using defaults\n";
    }
    // Re-apply CLI overrides so they win over config file
    if (!parse_cli(argc, argv, cfg, config_path))
        return 1;

    // ── 3. Initialise logger ────────────────────────────────────────────────
    {
        LogLevel lvl = LogLevel::INFO;
        if      (cfg.log_level == "DEBUG") lvl = LogLevel::DEBUG;
        else if (cfg.log_level == "WARN")  lvl = LogLevel::WARN;
        else if (cfg.log_level == "ERROR") lvl = LogLevel::ERROR;
        Logger::instance().set_level(lvl);
    }

    LOG_INFO("-", "http_server starting up");
    LOG_INFO("-", "Config: port=" + std::to_string(cfg.port) +
             " root=" + cfg.root_dir +
             " threads=" + std::to_string(cfg.thread_count));

    // ── 4. Register signal handlers ─────────────────────────────────────────
    struct sigaction sa{};
    sa.sa_handler = on_signal;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESTART;
    ::sigaction(SIGINT,  &sa, nullptr);
    ::sigaction(SIGTERM, &sa, nullptr);
    ::signal(SIGPIPE, SIG_IGN); // ignore broken pipes

    // ── 5. Determine thread count ───────────────────────────────────────────
    size_t n_threads = cfg.thread_count;
    if (n_threads == 0)
        n_threads = static_cast<size_t>(std::max(1u, std::thread::hardware_concurrency()));

    LOG_INFO("-", "Thread pool size: " + std::to_string(n_threads));

    // ── 6. Build subsystems ─────────────────────────────────────────────────
    try {
        LruCache      cache(cfg.cache_max_entries, cfg.cache_max_bytes);
        StaticHandler handler(cfg, cache);
        ThreadPool    pool(n_threads);
        Server        server(cfg, pool, handler);

        // ── 7. Print startup banner ─────────────────────────────────────────
        std::cout
            << "\n"
            << "  ┌─────────────────────────────────────────┐\n"
            << "  │  http_server  •  port " << cfg.port << "              │\n"
            << "  │  root: " << cfg.root_dir << "\n"
            << "  │  threads: " << n_threads << "  •  cache: "
            << cfg.cache_max_entries << " entries / "
            << (cfg.cache_max_bytes / 1024 / 1024) << " MB\n"
            << "  └─────────────────────────────────────────┘\n\n";

        // ── 8. Run ──────────────────────────────────────────────────────────
        server.run();

        // ── 9. Graceful shutdown ─────────────────────────────────────────────
        LOG_INFO("-", "Stopping static handler...");
        handler.stop();

        LOG_INFO("-", "Draining thread pool...");
        pool.shutdown();

        LOG_INFO("-", "Flushing logs...");
        Logger::instance().flush();
        Logger::instance().shutdown();

    } catch (const std::exception& e) {
        std::cerr << "Fatal: " << e.what() << "\n";
        return 1;
    }

    return 0;
}
