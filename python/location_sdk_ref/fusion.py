"""Multi-source position fusion (mirror of core/src/fusion.cpp)."""

from __future__ import annotations

import math
from dataclasses import dataclass
from typing import Dict, Iterable, List, Optional, Tuple

REFERENCE_ACCURACY_M = 10.0

SOURCE_RELIABILITY: Dict[str, float] = {
    "unknown": 0.2,
    "gnss": 1.0,
    "wifi": 0.75,
    "cell": 0.45,
    "bluetooth": 0.85,
    "pdr": 0.65,
    "fused": 1.0,
}

SOURCE_NOMINAL_ACCURACY_M: Dict[str, float] = {
    "unknown": 100.0,
    "gnss": 8.0,
    "wifi": 25.0,
    "cell": 150.0,
    "bluetooth": 8.0,
    "pdr": 15.0,
    "fused": 10.0,
}


@dataclass
class FusionConfig:
    half_life_s: float = 30.0
    max_age_s: float = 120.0
    min_accuracy_m: float = 1.0
    huber_k: float = 1.345
    irls_iterations: int = 15
    use_huber: bool = True


@dataclass
class LocalMeasurement:
    timestamp_s: float
    x: float
    y: float
    accuracy_m: float
    source: str = "gnss"
    trust: float = 1.0


@dataclass
class FusedFix:
    valid: bool = False
    x: float = 0.0
    y: float = 0.0
    variance: float = 0.0  # equal on both axes (diagonal covariance)
    accuracy_m: float = 0.0
    total_weight: float = 0.0
    effective_measurements: float = 0.0
    contributing_sources: int = 0
    dominant_source: str = "unknown"


def compute_weight(m: LocalMeasurement, now_s: float, config: Optional[FusionConfig] = None) -> float:
    cfg = config or FusionConfig()
    if not (math.isfinite(m.x) and math.isfinite(m.y) and math.isfinite(m.accuracy_m) and math.isfinite(m.timestamp_s)):
        return 0.0
    if m.accuracy_m <= 0.0 or not math.isfinite(now_s):
        return 0.0
    age = now_s - m.timestamp_s
    if age > cfg.max_age_s or age < -1.0:
        return 0.0
    age = max(age, 0.0)
    decay = 0.5 ** (age / max(cfg.half_life_s, 1e-9))
    trust = min(max(m.trust, 0.0), 1.0)
    acc = max(m.accuracy_m, cfg.min_accuracy_m)
    ratio = REFERENCE_ACCURACY_M / acc
    return trust * SOURCE_RELIABILITY.get(m.source, 0.2) * decay * ratio * ratio


def fuse(
    measurements: Iterable[LocalMeasurement],
    now_s: float,
    config: Optional[FusionConfig] = None,
) -> FusedFix:
    cfg = config or FusionConfig()
    entries = []
    sum_base = 0.0
    sum_base_sq = 0.0
    total_weight = 0.0
    for m in measurements:
        if not (math.isfinite(m.x) and math.isfinite(m.y) and math.isfinite(m.accuracy_m) and math.isfinite(m.timestamp_s)):
            continue
        if m.accuracy_m <= 0.0 or not math.isfinite(now_s):
            continue
        age = now_s - m.timestamp_s
        if age > cfg.max_age_s or age < -1.0:
            continue
        age = max(age, 0.0)
        decay = 0.5 ** (age / max(cfg.half_life_s, 1e-9))
        trust = min(max(m.trust, 0.0), 1.0)
        reliability = SOURCE_RELIABILITY.get(m.source, 0.2)
        acc = max(m.accuracy_m, cfg.min_accuracy_m)
        base = trust * reliability * decay
        weight = base * (REFERENCE_ACCURACY_M / acc) ** 2
        if weight <= 0.0:
            continue
        entries.append((m, base, weight, acc))
        sum_base += base
        sum_base_sq += base * base
        total_weight += weight
    if not entries or total_weight <= 0.0:
        return FusedFix()

    x = sum(w * m.x for m, _, w, _ in entries) / total_weight
    y = sum(w * m.y for m, _, w, _ in entries) / total_weight
    eff = [w for _, _, w, _ in entries]

    if cfg.use_huber and len(entries) > 1:
        k = cfg.huber_k if cfg.huber_k > 0 else 1.345
        for _ in range(cfg.irls_iterations):
            wsum = xsum = ysum = 0.0
            for i, (m, _, w, acc) in enumerate(entries):
                r = math.hypot(x - m.x, y - m.y) / acc
                factor = 1.0 if r <= k else k / r
                eff[i] = w * factor
                wsum += eff[i]
                xsum += eff[i] * m.x
                ysum += eff[i] * m.y
            if wsum <= 0.0:
                break
            nx, ny = xsum / wsum, ysum / wsum
            change = math.hypot(nx - x, ny - y)
            x, y = nx, ny
            if change < 1e-9:
                break

    info = sum(eff[i] / (REFERENCE_ACCURACY_M ** 2) for i in range(len(entries)))
    if info <= 0.0 or not math.isfinite(info):
        return FusedFix()
    variance = 1.0 / info

    per_source: Dict[str, float] = {}
    for m, base, _, _ in entries:
        per_source[m.source] = per_source.get(m.source, 0.0) + base
    dominant = max(per_source.items(), key=lambda kv: kv[1])[0] if per_source else "unknown"

    return FusedFix(
        valid=True,
        x=x,
        y=y,
        variance=variance,
        accuracy_m=math.sqrt(2.0 * variance),
        total_weight=sum(eff),
        effective_measurements=(sum_base * sum_base / sum_base_sq) if sum_base_sq > 0 else 0.0,
        contributing_sources=len(per_source),
        dominant_source=dominant,
    )


def covariance_intersection(
    estimates: List[Tuple[float, float, List[List[float]]]]
) -> Optional[Tuple[float, float, List[List[float]]]]:
    """Fuse (x, y, 2x2 cov) estimates via covariance intersection.

    Uses equal-weight convex combination for N != 2 and a trace-minimizing grid
    search for two estimates. Returns None for empty/invalid input.
    """
    valid = []
    for x, y, cov in estimates:
        det = cov[0][0] * cov[1][1] - cov[0][1] * cov[1][0]
        if cov[0][0] > 0 and cov[1][1] > 0 and det > 1e-12:
            inv = [[cov[1][1] / det, -cov[0][1] / det], [-cov[1][0] / det, cov[0][0] / det]]
            valid.append((x, y, cov, inv))
    if not valid:
        return None
    if len(valid) == 1:
        x, y, cov, _ = valid[0]
        return x, y, cov

    def combine(omegas: List[float]):
        info = [[0.0, 0.0], [0.0, 0.0]]
        ix = iy = 0.0
        for (x, y, _, inv), w in zip(valid, omegas):
            for r in range(2):
                for c in range(2):
                    info[r][c] += w * inv[r][c]
            vx = inv[0][0] * x + inv[0][1] * y
            vy = inv[1][0] * x + inv[1][1] * y
            ix += w * vx
            iy += w * vy
        det = info[0][0] * info[1][1] - info[0][1] * info[1][0]
        if det <= 1e-15:
            return None
        cov = [[info[1][1] / det, -info[0][1] / det], [-info[1][0] / det, info[0][0] / det]]
        px = cov[0][0] * ix + cov[0][1] * iy
        py = cov[1][0] * ix + cov[1][1] * iy
        return px, py, cov

    if len(valid) == 2:
        best = None
        best_trace = float("inf")
        for i in range(201):
            w = i / 200.0
            res = combine([w, 1.0 - w])
            if res is None:
                continue
            tr = res[2][0][0] + res[2][1][1]
            if tr < best_trace:
                best_trace, best = tr, res
        return best

    inv_traces = [1.0 / max(1e-9, e[2][0][0] + e[2][1][1]) for e in valid]
    total = sum(inv_traces)
    return combine([v / total for v in inv_traces])