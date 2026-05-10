#pragma once
#include <string>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <deque>
#include <atomic>
#include <sstream>

enum class LogLevel : int { DEBUG = 0, INFO = 1, WARN = 2, ERROR = 3 };

/// Singleton async logger — a dedicated drain thread writes to stdout
class Logger {
public:
    static Logger& instance();

    /// Set minimum log level; messages below are silently dropped
    void set_level(LogLevel l) noexcept { min_level_.store(l, std::memory_order_relaxed); }
    LogLevel get_level() const noexcept { return min_level_.load(std::memory_order_relaxed); }

    /// Enqueue one structured line (thread-safe)
    void log(LogLevel level, const std::string& client_addr, const std::string& message);

    /// Block until the internal queue is drained
    void flush();

    /// Drain remaining messages and terminate the drain thread
    void shutdown();

    Logger(const Logger&) = delete;
    Logger& operator=(const Logger&) = delete;

private:
    Logger();
    ~Logger();
    void drain_loop();
    static const char* level_str(LogLevel l) noexcept;

    struct Entry { std::string line; };

    std::deque<Entry>        queue_;
    std::mutex               mutex_;
    std::condition_variable  cv_;
    std::atomic<bool>        running_{true};
    std::atomic<LogLevel>    min_level_{LogLevel::INFO};
    std::thread              drain_thread_;
};

// ── Convenience macros ─────────────────────────────────────────────────────

#define LOG_DEBUG(addr, msg) \
    do { if (Logger::instance().get_level() <= LogLevel::DEBUG) \
         Logger::instance().log(LogLevel::DEBUG, (addr), (msg)); } while(0)

#define LOG_INFO(addr, msg) \
    do { if (Logger::instance().get_level() <= LogLevel::INFO) \
         Logger::instance().log(LogLevel::INFO,  (addr), (msg)); } while(0)

#define LOG_WARN(addr, msg) \
    do { if (Logger::instance().get_level() <= LogLevel::WARN) \
         Logger::instance().log(LogLevel::WARN,  (addr), (msg)); } while(0)

#define LOG_ERROR(addr, msg) \
    do { Logger::instance().log(LogLevel::ERROR, (addr), (msg)); } while(0)

// ── Stream-style helper ────────────────────────────────────────────────────

struct LogStream {
    LogLevel    level;
    std::string client;
    std::ostringstream oss;

    LogStream(LogLevel l, std::string c) : level(l), client(std::move(c)) {}
    ~LogStream() { Logger::instance().log(level, client, oss.str()); }

    template<typename T>
    LogStream& operator<<(const T& v) { oss << v; return *this; }

    LogStream(LogStream&&) = default;
    LogStream(const LogStream&) = delete;
    LogStream& operator=(const LogStream&) = delete;
};

#define LOGD(addr) if(Logger::instance().get_level()<=LogLevel::DEBUG) LogStream(LogLevel::DEBUG,(addr)).oss
#define LOGI(addr) if(Logger::instance().get_level()<=LogLevel::INFO)  LogStream(LogLevel::INFO, (addr)).oss
#define LOGW(addr) if(Logger::instance().get_level()<=LogLevel::WARN)  LogStream(LogLevel::WARN, (addr)).oss
#define LOGE(addr) LogStream(LogLevel::ERROR,(addr)).oss
