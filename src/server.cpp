#include "server.hpp"
#include "connection.hpp"
#include "logger.hpp"
#include "utils.hpp"

#include <sys/epoll.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <fcntl.h>
#include <unistd.h>
#include <csignal>
#include <cstring>
#include <stdexcept>
#include <sstream>

// ── Static member ─────────────────────────────────────────────────────────────

std::atomic<bool> Server::shutdown_requested_{false};

// ── Constructor ───────────────────────────────────────────────────────────────

Server::Server(const Config& cfg, ThreadPool& pool, StaticHandler& handler)
    : cfg_(cfg), pool_(pool), handler_(handler)
{
    setup_socket();
    setup_epoll();
}

// ── Signal handler (static) ───────────────────────────────────────────────────

void Server::request_shutdown() noexcept {
    shutdown_requested_.store(true, std::memory_order_relaxed);
}

// ── Socket setup ──────────────────────────────────────────────────────────────

void Server::setup_socket() {
    int fd = ::socket(AF_INET6, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0)
        throw std::runtime_error("socket(): " + utils::errno_str());

    server_fd_.reset(fd);

    // Allow both IPv4 and IPv6 connections (IPV6_V6ONLY = 0)
    int off = 0;
    if (::setsockopt(fd, IPPROTO_IPV6, IPV6_V6ONLY, &off, sizeof(off)) < 0)
        LOG_WARN("-", "IPV6_V6ONLY=0 failed: " + utils::errno_str());

    int one = 1;
    if (::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one)) < 0)
        LOG_WARN("-", "SO_REUSEADDR failed: " + utils::errno_str());
    if (::setsockopt(fd, SOL_SOCKET, SO_REUSEPORT, &one, sizeof(one)) < 0)
        LOG_WARN("-", "SO_REUSEPORT failed: " + utils::errno_str());
    if (::setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one)) < 0)
        LOG_WARN("-", "TCP_NODELAY failed: " + utils::errno_str());

    // Non-blocking for the listen socket (epoll ET)
    int flags = ::fcntl(fd, F_GETFL, 0);
    ::fcntl(fd, F_SETFL, flags | O_NONBLOCK);

    struct sockaddr_in6 addr{};
    addr.sin6_family = AF_INET6;
    addr.sin6_port   = htons(cfg_.port);
    addr.sin6_addr   = in6addr_any;

    if (::bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0)
        throw std::runtime_error("bind(): " + utils::errno_str());

    if (::listen(fd, SOMAXCONN) < 0)
        throw std::runtime_error("listen(): " + utils::errno_str());

    LOG_INFO("-", "Listening on [::]:" + std::to_string(cfg_.port));
}

// ── Epoll setup ───────────────────────────────────────────────────────────────

void Server::setup_epoll() {
    int efd = ::epoll_create1(EPOLL_CLOEXEC);
    if (efd < 0)
        throw std::runtime_error("epoll_create1(): " + utils::errno_str());
    epoll_fd_.reset(efd);

    struct epoll_event ev{};
    ev.events  = EPOLLIN | EPOLLET; // edge-triggered
    ev.data.fd = server_fd_.get();

    if (::epoll_ctl(efd, EPOLL_CTL_ADD, server_fd_.get(), &ev) < 0)
        throw std::runtime_error("epoll_ctl(ADD server): " + utils::errno_str());
}

// ── Main event loop ───────────────────────────────────────────────────────────

void Server::run() {
    constexpr int MAX_EVENTS = 128;
    struct epoll_event events[MAX_EVENTS];

    LOG_INFO("-", "Server running — press Ctrl+C to stop");

    while (!shutdown_requested_.load(std::memory_order_relaxed)) {
        int n = ::epoll_wait(epoll_fd_.get(), events, MAX_EVENTS, 200 /*ms*/);

        if (n < 0) {
            if (errno == EINTR) continue; // signal interrupted — check flag
            LOG_ERROR("-", "epoll_wait: " + utils::errno_str());
            break;
        }

        for (int i = 0; i < n; ++i) {
            if (events[i].data.fd == server_fd_.get()) {
                accept_connections();
            }
        }
    }

    LOG_INFO("-", "Shutting down gracefully...");
}

// ── accept_connections ────────────────────────────────────────────────────────

void Server::accept_connections() {
    // ET mode: must drain all pending connections in a loop
    while (true) {
        struct sockaddr_in6 client_addr{};
        socklen_t addrlen = sizeof(client_addr);

        int conn_fd = ::accept4(server_fd_.get(),
                                reinterpret_cast<sockaddr*>(&client_addr),
                                &addrlen,
                                SOCK_CLOEXEC);
        if (conn_fd < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK)
                return; // no more pending connections
            if (errno == EINTR) continue;
            LOG_WARN("-", "accept4: " + utils::errno_str());
            return;
        }

        // Extract client IP string
        char ip_str[INET6_ADDRSTRLEN] = {};
        ::inet_ntop(AF_INET6,
                    &client_addr.sin6_addr,
                    ip_str, sizeof(ip_str));
        std::string client_ip(ip_str);
        uint16_t    client_port = ntohs(client_addr.sin6_port);

        // Capture by value so the lambda owns the fd
        int fd_copy = conn_fd;
        pool_.submit([this, fd_copy, client_ip, client_port]() {
            Connection conn(fd_copy, client_ip, client_port, cfg_, handler_);
            conn.run();
        });
    }
}
