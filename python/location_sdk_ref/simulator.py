"""Synthetic trajectory and multi-source measurement generator for replay/evaluation."""

from __future__ import annotations

import math
import random
from dataclasses import asdict, dataclass
from typing import Dict, List, Optional

from .fusion import LocalMeasurement


@dataclass
class TruthPoint:
    timestamp_s: float
    east_m: float
    north_m: float
    heading_deg: float


def generate_track(
    start_east_m: float = -80.0,
    speed_mps: float = 3.0,
    duration_s: float = 60.0,
    dt_s: float = 1.0,
) -> List[TruthPoint]:
    """Walk east along a straight line from start_east_m."""
    track: List[TruthPoint] = []
    n = int(round(duration_s / dt_s)) + 1
    for i in range(n):
        t = i * dt_s
        track.append(TruthPoint(timestamp_s=t, east_m=start_east_m + speed_mps * t, north_m=0.0, heading_deg=90.0))
    return track


def generate_measurements(
    track: List[TruthPoint],
    seed: int = 42,
    gnss_sigma_m: float = 5.0,
    outlier_probability: float = 0.03,
    outlier_jump_m: float = 150.0,
    wifi_every_s: float = 3.0,
    wifi_sigma_m: float = 12.0,
    cell_every_s: float = 10.0,
    cell_sigma_m: float = 120.0,
) -> List[LocalMeasurement]:
    """Generate GNSS (with occasional gross outliers), WiFi and cell measurements."""
    rng = random.Random(seed)
    measurements: List[LocalMeasurement] = []
    next_wifi = 2.0
    next_cell = 4.0
    for pt in track:
        gnss_noise_x = rng.gauss(0.0, gnss_sigma_m)
        gnss_noise_y = rng.gauss(0.0, gnss_sigma_m)
        if rng.random() < outlier_probability:
            angle = rng.uniform(0.0, 2.0 * math.pi)
            gnss_noise_x += outlier_jump_m * math.cos(angle)
            gnss_noise_y += outlier_jump_m * math.sin(angle)
        measurements.append(
            LocalMeasurement(pt.timestamp_s, pt.east_m + gnss_noise_x, pt.north_m + gnss_noise_y, gnss_sigma_m * 2.0, "gnss")
        )
        if pt.timestamp_s >= next_wifi:
            measurements.append(
                LocalMeasurement(
                    pt.timestamp_s + 0.1,
                    pt.east_m + rng.gauss(0.0, wifi_sigma_m),
                    pt.north_m + rng.gauss(0.0, wifi_sigma_m),
                    wifi_sigma_m,
                    "wifi",
                )
            )
            next_wifi += wifi_every_s
        if pt.timestamp_s >= next_cell:
            measurements.append(
                LocalMeasurement(
                    pt.timestamp_s + 0.2,
                    pt.east_m + rng.gauss(0.0, cell_sigma_m),
                    pt.north_m + rng.gauss(0.0, cell_sigma_m),
                    cell_sigma_m,
                    "cell",
                )
            )
            next_cell += cell_every_s
    measurements.sort(key=lambda m: m.timestamp_s)
    return measurements


def track_to_dicts(track: List[TruthPoint]) -> List[Dict[str, float]]:
    return [asdict(pt) for pt in track]


def measurements_to_dicts(measurements: List[LocalMeasurement]) -> List[Dict[str, object]]:
    return [asdict(m) for m in measurements]