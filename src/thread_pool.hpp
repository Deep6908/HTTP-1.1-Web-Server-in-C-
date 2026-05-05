#pragma once
#include <thread>
#include <vector>
#include <queue>
#include <mutex>
#include <condition_variable>
#include <functional>
#include <atomic>
#include <cstddef>

/// Fixed-size thread pool driven by a blocking task queue.
/// Worker threads catch all exceptions so one bad task cannot kill the pool.
class ThreadPool {
public:
    explicit ThreadPool(size_t n_threads);
    ~ThreadPool();

    /// Enqueue a callable task; thread-safe; blocks if queue is full.
    void submit(std::function<void()> task);

    /// Signal all threads to stop after draining the queue, then join them.
    void shutdown();

    size_t thread_count() const noexcept { return threads_.size(); }

private:
    void worker_loop();

    std::vector<std::thread>           threads_;
    std::queue<std::function<void()>>  tasks_;
    std::mutex                         mutex_;
    std::condition_variable            cv_;
    std::atomic<bool>                  stop_{false};
};
