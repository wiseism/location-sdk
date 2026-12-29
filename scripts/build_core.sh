#!/usr/bin/env bash
# Build the C++ core, run unit tests and collect benchmark performance data.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="${BUILD_DIR:-$ROOT/build}"

cmake -S "$ROOT" -B "$BUILD_DIR" -DCMAKE_BUILD_TYPE=Release
cmake --build "$BUILD_DIR" --parallel
ctest --test-dir "$BUILD_DIR" --output-on-failure

mkdir -p "$ROOT/benchmark_results"
"$BUILD_DIR/tools/cpp/location_benchmark" | tee "$ROOT/benchmark_results/benchmark.json"
"$BUILD_DIR/tools/cpp/location_c_api_consumer"