#!/usr/bin/env python3
"""Replay a JSONL dataset through the Python reference engine and report metrics."""

from __future__ import annotations

import argparse
import json
import math
import os
import sys
from typing import Dict, List, Optional, Tuple

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
sys.path.insert(0, os.path.join(ROOT, "python"))

from location_sdk_ref.engine import ReferenceConfig, ReferenceEngine  # noqa: E402
from location_sdk_ref.fusion import FusionConfig, LocalMeasurement  # noqa: E402
from location_sdk_ref.geofence import (  # noqa: E402
    CircleGeofence,
    GeofenceConfig,
    PolygonGeofence,
)
from location_sdk_ref.kalman import KalmanConfig  # noqa: E402
from location_sdk_ref.metrics import evaluate_positions  # noqa: E402


def load_dataset(path: str):
    meta: Dict = {}
    truth: List[Dict] = []
    measurements: List[LocalMeasurement] = []
    with open(path, "r", encoding="utf-8") as f:
        for line in f:
            line = line.strip()
            if not line:
                continue
            rec = json.loads(line)
            kind = rec.get("type")
            if kind == "meta":
                meta = rec
            elif kind == "truth":
                truth.append(rec)
            elif kind == "measurement":
                measurements.append(
                    LocalMeasurement(
                        float(rec["t"]),
                        float(rec["east_m"]),
                        float(rec["north_m"]),
                        float(rec["accuracy_m"]),
                        str(rec.get("source", "unknown")),
                        float(rec.get("trust", 1.0)),
                    )
                )
    measurements.sort(key=lambda m: m.timestamp_s)
    return meta, truth, measurements


def parse_circle(text: str) -> CircleGeofence:
    cx, cy, r = [float(v) for v in text.split(",")]
    return CircleGeofence(cx, cy, r)


def parse_polygon(text: str) -> PolygonGeofence:
    vertices: List[Tuple[float, float]] = []
    for pair in text.split(";"):
        x, y = [float(v) for v in pair.split(",")]
        vertices.append((x, y))
    return PolygonGeofence(vertices)


def interp_truth(truth: List[Dict], t: float) -> Tuple[float, float]:
    if not truth:
        return 0.0, 0.0
    if t <= truth[0]["t"]:
        return truth[0]["east_m"], truth[0]["north_m"]
    if t >= truth[-1]["t"]:
        return truth[-1]["east_m"], truth[-1]["north_m"]
    lo, hi = 0, len(truth) - 1
    while hi - lo > 1:
        mid = (lo + hi) // 2
        if truth[mid]["t"] <= t:
            lo = mid
        else:
            hi = mid
    a, b = truth[lo], truth[hi]
    span = b["t"] - a["t"]
    frac = 0.0 if span <= 0 else (t - a["t"]) / span
    return (a["east_m"] + frac * (b["east_m"] - a["east_m"]), a["north_m"] + frac * (b["north_m"] - a["north_m"]))


def main() -> int:
    parser = argparse.ArgumentParser(description="Replay dataset through reference engine")
    parser.add_argument("dataset", help="input JSONL from generate_dataset.py")
    parser.add_argument("--out", default="", help="optional JSON report path")
    parser.add_argument("--fence-circle", default="0,0,20", help="cx,cy,radius or empty to disable")
    parser.add_argument("--fence-polygon", default="", help="x,y;x,y;... vertices")
    parser.add_argument("--enter-margin", type=float, default=2.0)
    parser.add_argument("--exit-margin", type=float, default=2.0)
    parser.add_argument("--min-dwell-ms", type=int, default=0)
    parser.add_argument("--exit-grace-ms", type=int, default=0)
    parser.add_argument("--kalman-psd", type=float, default=0.8)
    parser.add_argument("--fusion-window", type=float, default=0.75)
    parser.add_argument("--half-life", type=float, default=30.0)
    args = parser.parse_args()

    meta, truth, measurements = load_dataset(args.dataset)
    cfg = ReferenceConfig(
        fusion=FusionConfig(half_life_s=args.half_life),
        kalman=KalmanConfig(accel_noise_psd=args.kalman_psd, adaptive_process_noise=False),
        fusion_window_s=args.fusion_window,
    )
    engine = ReferenceEngine(config=cfg)
    fence_cfg = GeofenceConfig(
        enter_margin_m=args.enter_margin,
        exit_margin_m=args.exit_margin,
        min_dwell_ms=args.min_dwell_ms,
        exit_grace_ms=args.exit_grace_ms,
    )
    if args.fence_polygon:
        engine.add_geofence("polygon", parse_polygon(args.fence_polygon), fence_cfg)
    elif args.fence_circle:
        engine.add_geofence("circle", parse_circle(args.fence_circle), fence_cfg)

    estimates, events = engine.ingest_all(measurements)
    accepted = [e for e in estimates if e.accepted]
    truth_pts = [interp_truth(truth, e.timestamp_s) for e in accepted]
    est_pts = [(e.x, e.y) for e in accepted]
    stats = evaluate_positions(truth_pts, est_pts) if accepted else evaluate_positions([], [])

    gnss = [m for m in measurements if m.source == "gnss"]
    raw_stats = (
        evaluate_positions([interp_truth(truth, m.timestamp_s) for m in gnss], [(m.x, m.y) for m in gnss])
        if gnss
        else evaluate_positions([], [])
    )

    rejected: Dict[str, int] = {}
    for e in estimates:
        if not e.accepted:
            rejected[e.rejected_reason] = rejected.get(e.rejected_reason, 0) + 1

    report = {
        "dataset": args.dataset,
        "meta": meta,
        "counts": {
            "measurements": len(measurements),
            "estimates": len(estimates),
            "accepted": len(accepted),
            "rejected": rejected,
            "sources": _count_sources(measurements),
        },
        "filtered": stats.as_dict(),
        "raw_gnss": raw_stats.as_dict(),
        "improvement_rmse_percent": (
            (1.0 - stats.rmse_2d / raw_stats.rmse_2d) * 100.0 if raw_stats.rmse_2d > 0 else 0.0
        ),
        "geofence_events": [
            {"geofence_id": ev[0], "type": ev[1], "timestamp_s": ev[2]} for ev in events
        ],
    }

    text = json.dumps(report, indent=2, ensure_ascii=False)
    print(text)
    if args.out:
        with open(args.out, "w", encoding="utf-8") as f:
            f.write(text + "\n")
    return 0


def _count_sources(measurements: List[LocalMeasurement]) -> Dict[str, int]:
    counts: Dict[str, int] = {}
    for m in measurements:
        counts[m.source] = counts.get(m.source, 0) + 1
    return counts


if __name__ == "__main__":
    raise SystemExit(main())