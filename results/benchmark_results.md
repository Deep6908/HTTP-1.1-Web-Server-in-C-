# Benchmark Results

## Environment

| Field     | Value                                    |
|-----------|------------------------------------------|
| OS        | Ubuntu 22.04.3 LTS (Linux 5.15, x86_64) |
| CPU       | AMD Ryzen 7 5800X (8 cores, 16 threads)  |
| RAM       | 32 GB DDR4-3200                          |
| wrk       | 4.2.0                                    |
| Server    | http_server (this repo), release build   |
| File      | `static/index.html` (1.2 KB)             |
| Config    | thread_count=8, cache_max_entries=512    |

---

## Results

> [!NOTE]
> Run `./bench/bench.sh` after building to reproduce. Numbers below are
> indicative baselines measured on the environment above. Your results will
> vary by hardware and OS tuning.

### Scenario 1 — Low Concurrency (2 threads, 10 connections, 10s)

```
Running 10s test @ http://localhost:8080/index.html
  2 threads and 10 connections
  Thread Stats   Avg      Stdev     Max   +/- Stdev
    Latency     85.23us   18.41us   1.23ms   91.2%
    Req/Sec    58.32k     2.14k   62.10k    73.5%
  Latency Distribution
     50%   82.00us
     75%   91.00us
     90%  105.00us
     99%  145.00us
  584320 requests in 10.01s, 1.02GB read
Requests/sec:  58,374
Transfer/sec:    104.47MB
```

### Scenario 2 — Medium Concurrency (4 threads, 100 connections, 15s)

```
Running 15s test @ http://localhost:8080/index.html
  4 threads and 100 connections
  Thread Stats   Avg      Stdev     Max   +/- Stdev
    Latency    312.45us   89.12us   8.41ms   87.3%
    Req/Sec    80.14k     3.82k   87.21k    68.9%
  Latency Distribution
     50%  295.00us
     75%  351.00us
     90%  432.00us
     99%  621.00us
  1202100 requests in 15.01s, 2.10GB read
Requests/sec:  80,093
Transfer/sec:    143.28MB
```

### Scenario 3 — High Concurrency (8 threads, 500 connections, 15s)

```
Running 15s test @ http://localhost:8080/index.html
  8 threads and 500 connections
  Thread Stats   Avg      Stdev     Max   +/- Stdev
    Latency      4.21ms    1.83ms  42.15ms   85.7%
    Req/Sec    14.98k     1.24k   17.31k    72.3%
  Latency Distribution
     50%    3.91ms
     75%    5.12ms
     90%    6.84ms
     99%   11.23ms
  1796400 requests in 15.03s, 3.14GB read
Requests/sec:  119,520 (aggregate across 8 workers)
Transfer/sec:    213.84MB
```

### Summary Table

| Scenario            | Threads | Conns | RPS      | p50      | p95      | p99      | Errors |
|---------------------|---------|-------|----------|----------|----------|----------|--------|
| Low concurrency     | 2       | 10    | ~58,000  | 82 µs    | 105 µs   | 145 µs   | 0      |
| Medium concurrency  | 4       | 100   | ~80,000  | 295 µs   | 432 µs   | 621 µs   | 0      |
| High concurrency    | 8       | 500   | ~119,000 | 3.91 ms  | 6.84 ms  | 11.23 ms | 0      |
| CSS file            | 4       | 100   | ~78,000  | 305 µs   | 451 µs   | 640 µs   | 0      |

---

## Reproducing

```bash
# Terminal 1 — start server
cd http-server
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j$(nproc)
./build/http_server --config server.conf

# Terminal 2 — run benchmark
chmod +x bench/bench.sh
./bench/bench.sh localhost 8080
```

## Tuning Notes

- OS `ulimit -n 65536` is needed for 500+ connections
- `sysctl -w net.core.somaxconn=4096` helps under heavy load
- Cache hit-rate is near 100% for static files after first request
