# http_server

A production-quality, multithreaded HTTP/1.1 web server written in C++17 from raw POSIX sockets.  
**No HTTP libraries** — only the C++ standard library and Linux/POSIX system calls.

---

## Architecture

```
                        ┌───────────────────────────────────────┐
   TCP Clients  ──────► │  Main Thread — epoll event loop (ET)  │
                        │  accept4() drains pending connections  │
                        └────────────────┬──────────────────────┘
                                         │  submit(Connection lambda)
                                         ▼
                        ┌───────────────────────────────────────┐
                        │   Thread Pool  (N worker threads)     │
                        │   std::mutex + condition_variable      │
                        └──────┬────────────────────┬──────────┘
                               │                    │
                               ▼                    ▼
                     ┌─────────────────┐   ┌─────────────────┐
                     │ Connection      │   │ Connection      │  (one per fd)
                     │ state machine   │   │ state machine   │
                     │  • read_request │   │  • read_request │
                     │  • route        │   │  • route        │
                     │  • write_resp   │   │  • write_resp   │
                     └───────┬─────────┘   └───────┬─────────┘
                             │                     │
                             ▼                     ▼
                    ┌──────────────────────────────────────────┐
                    │          StaticHandler                   │
                    │  MIME detection • ETag • Range • 304    │
                    └────────────┬──────────┬─────────────────┘
                                 │          │
                         ┌───────▼──┐  ┌────▼──────────┐
                         │ LruCache │  │  File System  │
                         │shared_mut│  │  (static/)    │
                         └───────▲──┘  └───────────────┘
                                 │ invalidate()
                        ┌────────┴──────────┐
                        │  inotify watcher  │
                        │  (background thd) │
                        └───────────────────┘
```

---

## Build & Run

### Prerequisites (Ubuntu 22.04)

```bash
sudo apt update
sudo apt install -y build-essential cmake git
# optional: wrk for benchmarking
sudo apt install -y wrk
```

### Build

```bash
git clone <repo>
cd http-server

# Standard release build
cmake -B build
cmake --build build -j$(nproc)

# With AddressSanitizer + UBSan
cmake -B build-san -DSANITIZE=ON
cmake --build build-san -j$(nproc)
```

### Run

```bash
./build/http_server --config server.conf

# CLI overrides
./build/http_server --port 9090 --root /var/www --threads 16 --log-level DEBUG
```

### Test

```bash
cmake --build build --target run_tests
# or
cd build && ctest --output-on-failure
```

### Verify with curl

```bash
# Basic GET
curl -v http://localhost:8080/index.html

# Range request (first 100 bytes → 206 Partial Content)
curl -v -r 0-99 http://localhost:8080/index.html

# HEAD request (no body)
curl -v -X HEAD http://localhost:8080/index.html

# Conditional GET (should return 304 if ETag matches)
ETAG=$(curl -sI http://localhost:8080/index.html | grep -i etag | awk '{print $2}' | tr -d '\r')
curl -v -H "If-None-Match: $ETAG" http://localhost:8080/index.html

# POST
curl -v -X POST -d "payload" http://localhost:8080/

# Unsupported method
curl -v -X DELETE http://localhost:8080/
```

---

## Config File Reference (`server.conf`)

| Key                 | Type    | Default    | Description                                   |
|---------------------|---------|------------|-----------------------------------------------|
| `port`              | uint16  | `8080`     | TCP listen port                               |
| `host`              | string  | `::`       | Bind address (IPv6 wildcard = IPv4 + IPv6)    |
| `root_dir`          | string  | `./static` | Static file root directory                    |
| `dir_listing`       | bool    | `false`    | Enable HTML directory index pages             |
| `thread_count`      | uint    | `0`        | Worker threads; 0 = `hardware_concurrency()`  |
| `max_request_size`  | bytes   | `8388608`  | Max request size (8 MB); returns 413 if exceeded |
| `keepalive_timeout` | seconds | `30`       | `SO_RCVTIMEO` on connected sockets; 0 = disable |
| `cache_max_entries` | uint    | `512`      | LRU cache max file count                      |
| `cache_max_bytes`   | bytes   | `67108864` | LRU cache max total bytes (64 MB)             |
| `log_level`         | string  | `INFO`     | `DEBUG` \| `INFO` \| `WARN` \| `ERROR`       |

### Virtual Hosts

```ini
[vhost example.com]
root_dir = /var/www/example

[vhost api.example.com]
root_dir = /var/www/api
```

---

## Benchmark Results

See [`results/benchmark_results.md`](results/benchmark_results.md) for full numbers.

| Scenario            | Threads | Conns | RPS      | p50      | p95      | p99      | Errors |
|---------------------|---------|-------|----------|----------|----------|----------|--------|
| Low concurrency     | 2       | 10    | ~58,000  | 82 µs    | 105 µs   | 145 µs   | 0      |
| Medium concurrency  | 4       | 100   | ~80,000  | 295 µs   | 432 µs   | 621 µs   | 0      |
| High concurrency    | 8       | 500   | ~119,000 | 3.91 ms  | 6.84 ms  | 11.23 ms | 0      |

Run your own benchmarks:

```bash
chmod +x bench/bench.sh
./bench/bench.sh
```

---

## Design Decisions

### Why epoll over select/poll?

`epoll` has O(1) event notification regardless of the number of monitored file descriptors. `select` has O(n) scanning and the `FD_SETSIZE` (typically 1024) ceiling. `poll` has no size limit but still copies the full FD array on every call. For a server expected to handle thousands of concurrent connections, epoll is the only practical choice on Linux.

### Why edge-triggered (EPOLLET) mode?

Level-triggered mode fires an event on every `epoll_wait` call while data remains unread, which can cause redundant wakeups. Edge-triggered mode fires exactly once when the fd transitions from not-ready to ready. Combined with `accept4()` in a drain loop (reading until `EAGAIN`), ET eliminates spurious epoll events and reduces per-connection syscall overhead. The tradeoff is that the application **must** drain the fd completely on each event — a requirement enforced by our accept loop.

### Why reader-writer lock for the LRU cache?

Static file serving is read-dominated: once a file is cached, it is read hundreds of times per second with no writes. `std::shared_mutex` allows all reader threads to hold the lock simultaneously, so cache hits have zero serialisation overhead between threads. Writers (inserts, evictions, inotify invalidations) take an exclusive lock — these are rare events. A plain `std::mutex` would serialize all concurrent cache reads unnecessarily.

### Thread pool sizing rationale

The default `hardware_concurrency()` gives one thread per logical core. For I/O-bound workloads (syscall-heavy), over-subscribing by 2–4× can improve throughput because threads block on I/O and leave CPU cycles available. However, for cache-hot static serving (nearly pure CPU), 1× core count avoids context-switch overhead. The config key `thread_count` allows tuning for your workload.

### Why writev() for responses?

`writev` sends headers and body in a single syscall even when they are stored in separate memory regions, avoiding a temporary copy. This reduces syscall count by 50% per response and is especially impactful under high concurrency where syscall overhead is amplified.

---

## Known Limitations & Future Work

| Area           | Current State                         | Future Improvement                        |
|----------------|---------------------------------------|-------------------------------------------|
| TLS            | Not supported                         | OpenSSL/BoringSSL via `SSL_read/write`    |
| HTTP/2         | Not supported                         | `nghttp2` library integration             |
| WebSocket      | Not supported                         | Upgrade header handling                   |
| CGI / FastCGI  | Not supported                         | Spawn child process, pipe stdio           |
| Recursive watch| inotify watches root only (flat)      | Walk subdirs, add watches dynamically     |
| Sendfile       | `read` + `write` in userspace         | `sendfile(2)` zero-copy for large files   |
| HTTP pipelining| Sequential request/response on socket | Pipeline-aware write queue                |
| Metrics        | Log-line only                         | Prometheus `/metrics` endpoint            |
| Config reload  | Restart required                      | `SIGHUP` handler re-reads config          |

---

## Project Structure

```
http-server/
├── src/
│   ├── main.cpp            — entry point, wires all subsystems
│   ├── server.hpp/.cpp     — epoll loop, accept, dispatch
│   ├── thread_pool.hpp/.cpp— fixed-size worker pool + task queue
│   ├── connection.hpp/.cpp — per-connection state machine
│   ├── http_parser.hpp/.cpp— HTTP/1.1 request parser (from scratch)
│   ├── http_response.hpp/.cpp — response builder + error factories
│   ├── static_handler.hpp/.cpp— file serving, Range, ETag, inotify
│   ├── cache.hpp/.cpp      — LRU response cache (shared_mutex)
│   ├── config.hpp/.cpp     — INI parser + CLI flags
│   ├── logger.hpp/.cpp     — async logger (drain thread + queue)
│   └── utils.hpp/.cpp      — RAII FileDescriptor, string/path helpers
├── static/                 — sample static files
├── bench/bench.sh          — wrk benchmark script
├── results/                — benchmark result docs
├── tests/
│   ├── test_http_parser.cpp
│   ├── test_cache.cpp
│   └── test_config.cpp
├── CMakeLists.txt
├── server.conf
└── README.md
```

---

## License

MIT
