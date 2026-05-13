#!/usr/bin/env bash
# bench/bench.sh — Run wrk benchmarks against http_server and record results
# Usage: ./bench/bench.sh [host] [port]
#
# Prerequisites:
#   apt install wrk   (or build from https://github.com/wg/wrk)
#   Start the server: ./build/http_server --config server.conf
#
# Results are appended to results/benchmark_results.md

set -euo pipefail

HOST="${1:-localhost}"
PORT="${2:-8080}"
BASE_URL="http://${HOST}:${PORT}"
RESULTS_DIR="$(dirname "$0")/../results"
RESULTS_FILE="${RESULTS_DIR}/benchmark_results.md"

mkdir -p "$RESULTS_DIR"

# Detect wrk or abort
if ! command -v wrk &>/dev/null; then
    echo "ERROR: 'wrk' not found. Install with: sudo apt install wrk"
    exit 1
fi

# Gather system info
OS=$(uname -srm)
CPU=$(grep -m1 'model name' /proc/cpuinfo | cut -d: -f2 | xargs)
NPROC=$(nproc)
DATE=$(date -u '+%Y-%m-%dT%H:%M:%SZ')

echo "========================================================"
echo "  http_server benchmark  —  ${DATE}"
echo "  Target : ${BASE_URL}"
echo "  OS     : ${OS}"
echo "  CPU    : ${CPU} (${NPROC} cores)"
echo "========================================================"

run_bench() {
    local label="$1"; local threads="$2"; local conns="$3"; local dur="$4"; local url="$5"
    echo ""
    echo "► ${label} (threads=${threads} conns=${conns} duration=${dur})"
    wrk -t"${threads}" -c"${conns}" -d"${dur}" --latency "${url}" 2>&1
}

# ── Benchmark suite ───────────────────────────────────────────────────────────
run_bench "Static HTML — low concurrency"    2   10  10s "${BASE_URL}/index.html"
run_bench "Static HTML — medium concurrency" 4  100  15s "${BASE_URL}/index.html"
run_bench "Static HTML — high concurrency"   8  500  15s "${BASE_URL}/index.html"
run_bench "CSS file"                          4  100  10s "${BASE_URL}/style.css"

echo ""
echo "========================================================"
echo "Benchmark complete. Update results/benchmark_results.md manually"
echo "with the numbers above."
echo "========================================================"
