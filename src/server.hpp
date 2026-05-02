#pragma once
#include "config.hpp"
#include "thread_pool.hpp"
#include "static_handler.hpp"
#include "utils.hpp"
#include <atomic>

/// TCP server: creates an IPv6/IPv4-dual-stack socket, runs an epoll
/// edge-triggered event loop, and dispatches accepted connections to the pool.
class Server {
public:
    Server(const Config& cfg, ThreadPool& pool, StaticHandler& handler);
    ~Server() = default;

    /// Block until SIGINT/SIGTERM is received, then return.
    void run();

    /// Safe to call from a signal handler; causes run() to return.
    static void request_shutdown() noexcept;

private:
    /// Create, configure, bind, and listen on the server socket.
    void setup_socket();

    /// Create the epoll fd and register the server socket.
    void setup_epoll();

    /// Accept all pending connections (called when listen fd becomes readable).
    void accept_connections();

    const Config&          cfg_;
    ThreadPool&            pool_;
    StaticHandler&         handler_;
    utils::FileDescriptor  server_fd_;
    utils::FileDescriptor  epoll_fd_;
    static std::atomic<bool> shutdown_requested_;
};
