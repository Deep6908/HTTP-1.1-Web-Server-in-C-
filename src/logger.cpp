#include "logger.hpp"
#include <cstdio>
#include <chrono>
#include <ctime>
#include <sstream>
#include <sys/syscall.h>
#include <unistd.h>

// ── Singleton ──────────────────────────────────────────────────────────────

Logger& Logger::instance() {
    static Logger inst;
    return inst;
}

Logger::Logger() {
    drain_thread_ = std::thread(&Logger::drain_loop, this);
}

Logger::~Logger() {
    shutdown();
}

// ── Public API ─────────────────────────────────────────────────────────────

void Logger::log(LogLevel level, const std::string& client_addr,
                 const std::string& message) {
    if (level < min_level_.load(std::memory_order_relaxed)) return;

    // Build timestamp "2024-01-15T12:34:56.789Z"
    using namespace std::chrono;
    auto now    = system_clock::now();
    auto now_t  = system_clock::to_time_t(now);
    auto ms     = duration_cast<milliseconds>(now.time_since_epoch()) % 1000;
    struct tm tm_buf;
    gmtime_r(&now_t, &tm_buf);
    char ts[32];
    strftime(ts, sizeof(ts), "%Y-%m-%dT%H:%M:%S", &tm_buf);

    // Thread id via gettid()
    pid_t tid = static_cast<pid_t>(syscall(SYS_gettid));

    std::ostringstream oss;
    oss << ts << '.' << std::to_string(ms.count()) << "Z"
        << " | " << level_str(level)
        << " | tid=" << tid
        << " | " << (client_addr.empty() ? "-" : client_addr)
        << " | " << message << '\n';

    {
        std::lock_guard<std::mutex> lk(mutex_);
        queue_.push_back({oss.str()});
    }
    cv_.notify_one();
}

void Logger::flush() {
    std::unique_lock<std::mutex> lk(mutex_);
    cv_.wait(lk, [this]{ return queue_.empty(); });
}

void Logger::shutdown() {
    {
        std::lock_guard<std::mutex> lk(mutex_);
        running_ = false;
    }
    cv_.notify_all();
    if (drain_thread_.joinable())
        drain_thread_.join();
}

// ── Internal ───────────────────────────────────────────────────────────────

void Logger::drain_loop() {
    while (true) {
        std::unique_lock<std::mutex> lk(mutex_);
        cv_.wait(lk, [this]{ return !queue_.empty() || !running_; });

        // Drain everything currently in the queue
        while (!queue_.empty()) {
            std::string line = std::move(queue_.front().line);
            queue_.pop_front();
            lk.unlock();

            std::fputs(line.c_str(), stdout);

            lk.lock();
        }

        cv_.notify_all(); // wake flush() waiters

        if (!running_ && queue_.empty()) break;
    }
    std::fflush(stdout);
}

const char* Logger::level_str(LogLevel l) noexcept {
    switch (l) {
        case LogLevel::DEBUG: return "DEBUG";
        case LogLevel::INFO:  return "INFO ";
        case LogLevel::WARN:  return "WARN ";
        case LogLevel::ERROR: return "ERROR";
    }
    return "?????";
}
