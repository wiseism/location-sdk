#!/usr/bin/env bash
# Run the Python reference test-suite and an offline replay report.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

PYTHONPATH=python python3 -m unittest discover -s python/tests -v

TMP_DIR="$(mktemp -d)"
python3 tools/generate_dataset.py --out "$TMP_DIR/dataset.jsonl" --duration 60 --seed 42
python3 tools/replay.py "$TMP_DIR/dataset.jsonl" --fence-circle 0,0,20 --out "$TMP_DIR/report.json"
echo "replay report: $TMP_DIR/report.json"