#!/usr/bin/env python3
"""Generate a synthetic attendance trajectory dataset in JSONL format."""

from __future__ import annotations

import argparse
import json
import os
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
sys.path.insert(0, os.path.join(ROOT, "python"))

from location_sdk_ref.coordinates import enu_to_geodetic  # noqa: E402
from location_sdk_ref.simulator import generate_measurements, generate_track  # noqa: E402

DEFAULT_ORIGIN = (31.8206, 117.2272, 30.0)


def main() -> int:
    parser = argparse.ArgumentParser(description="Generate synthetic location dataset")
    parser.add_argument("--out", default="dataset.jsonl", help="output JSONL path")
    parser.add_argument("--duration", type=float, default=60.0, help="duration seconds")
    parser.add_argument("--speed", type=float, default=3.0, help="walking speed m/s")
    parser.add_argument("--start", type=float, default=-80.0, help="start east offset meters")
    parser.add_argument("--dt", type=float, default=1.0, help="truth sample interval seconds")
    parser.add_argument("--seed", type=int, default=42)
    parser.add_argument("--gnss-sigma", type=float, default=5.0)
    parser.add_argument("--outlier-prob", type=float, default=0.03)
    parser.add_argument("--wifi-every", type=float, default=3.0)
    parser.add_argument("--cell-every", type=float, default=10.0)
    parser.add_argument("--origin-lat", type=float, default=DEFAULT_ORIGIN[0])
    parser.add_argument("--origin-lon", type=float, default=DEFAULT_ORIGIN[1])
    parser.add_argument("--origin-alt", type=float, default=DEFAULT_ORIGIN[2])
    args = parser.parse_args()

    lat0, lon0, alt0 = args.origin_lat, args.origin_lon, args.origin_alt
    track = generate_track(args.start, args.speed, args.duration, args.dt)
    measurements = generate_measurements(
        track,
        seed=args.seed,
        gnss_sigma_m=args.gnss_sigma,
        outlier_probability=args.outlier_prob,
        wifi_every_s=args.wifi_every,
        cell_every_s=args.cell_every,
    )

    out_dir = os.path.dirname(os.path.abspath(args.out))
    os.makedirs(out_dir, exist_ok=True)
    with open(args.out, "w", encoding="utf-8") as f:
        f.write(
            json.dumps(
                {
                    "type": "meta",
                    "origin": {"lat": lat0, "lon": lon0, "alt": alt0},
                    "duration_s": args.duration,
                    "seed": args.seed,
                    "generator": "tools/generate_dataset.py",
                }
            )
            + "\n"
        )
        for pt in track:
            lat, lon, _ = enu_to_geodetic(pt.east_m, pt.north_m, 0.0, lat0, lon0, alt0)
            f.write(
                json.dumps(
                    {
                        "type": "truth",
                        "t": pt.timestamp_s,
                        "east_m": pt.east_m,
                        "north_m": pt.north_m,
                        "heading_deg": pt.heading_deg,
                        "lat": lat,
                        "lon": lon,
                    }
                )
                + "\n"
            )
        for m in measurements:
            lat, lon, _ = enu_to_geodetic(m.x, m.y, 0.0, lat0, lon0, alt0)
            f.write(
                json.dumps(
                    {
                        "type": "measurement",
                        "t": m.timestamp_s,
                        "source": m.source,
                        "east_m": m.x,
                        "north_m": m.y,
                        "accuracy_m": m.accuracy_m,
                        "trust": m.trust,
                        "lat": lat,
                        "lon": lon,
                    }
                )
                + "\n"
            )
    print(f"wrote {len(track)} truth points and {len(measurements)} measurements to {args.out}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())