#include "thread_pool.hpp"
#include "logger.hpp"
#include <stdexcept>

// ── Constructor ───────────────────────────────────────────────────────────────

ThreadPool::ThreadPool(size_t n_threads) {
    threads_.reserve(n_threads);
    for (size_t i = 0; i < n_threads; ++i)
        threads_.emplace_back(&ThreadPool::worker_loop, this);
}

// ── Destructor ────────────────────────────────────────────────────────────────

ThreadPool::~ThreadPool() {
    shutdown();
}

// ── submit ────────────────────────────────────────────────────────────────────

void ThreadPool::submit(std::function<void()> task) {
    {
        std::lock_guard<std::mutex> lk(mutex_);
        if (stop_) return; // silently drop after shutdown
        tasks_.push(std::move(task));
    }
    cv_.notify_one();
}

// ── shutdown ──────────────────────────────────────────────────────────────────

void ThreadPool::shutdown() {
    {
        std::lock_guard<std::mutex> lk(mutex_);
        stop_ = true;
    }
    cv_.notify_all();
    for (auto& t : threads_)
        if (t.joinable()) t.join();
    threads_.clear();
}

// ── worker_loop ───────────────────────────────────────────────────────────────

void ThreadPool::worker_loop() {
    while (true) {
        std::function<void()> task;
        {
            std::unique_lock<std::mutex> lk(mutex_);
            cv_.wait(lk, [this]{ return stop_ || !tasks_.empty(); });
            if (stop_ && tasks_.empty()) return;
            task = std::move(tasks_.front());
            tasks_.pop();
        }
        // Execute task; catch every exception so the pool survives
        try {
            task();
        } catch (const std::exception& e) {
            LOG_ERROR("-", std::string("Worker thread exception: ") + e.what());
        } catch (...) {
            LOG_ERROR("-", "Worker thread: unknown exception caught");
        }
    }
}
