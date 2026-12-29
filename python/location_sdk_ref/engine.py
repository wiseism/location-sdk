"""Reference offline pipeline: outlier gate -> fusion -> Kalman -> geofence."""

from __future__ import annotations

import math
from dataclasses import dataclass, field
from typing import Dict, List, Optional, Sequence, Tuple

from .fusion import FusedFix, FusionConfig, LocalMeasurement, fuse
from .geofence import GeofenceConfig, GeofenceMonitor
from .kalman import KalmanConfig, KalmanFilter2D


@dataclass
class ReferenceConfig:
    fusion: FusionConfig = field(default_factory=FusionConfig)
    kalman: KalmanConfig = field(default_factory=KalmanConfig)
    fusion_window_s: float = 0.75
    max_speed_mps: float = 40.0
    speed_slack_m: float = 8.0
    max_jump_m: float = 300.0
    max_accuracy_m: float = 100.0


@dataclass
class ReferenceEstimate:
    timestamp_s: float
    x: float
    y: float
    accuracy_m: float
    accepted: bool
    rejected_reason: str = "none"
    source: str = "unknown"


class ReferenceEngine:
    """Small pure-Python mirror of LocationEngine for offline experiments."""

    def __init__(
        self,
        origin: Tuple[float, float] = (0.0, 0.0),
        config: Optional[ReferenceConfig] = None,
    ) -> None:
        self.origin = origin
        self.config = config or ReferenceConfig()
        self.kalman = KalmanFilter2D(self.config.kalman)
        self.monitors: Dict[str, GeofenceMonitor] = {}
        self.recent: List[LocalMeasurement] = []
        self._last_t = None
        self._last_pos: Optional[Tuple[float, float]] = None
        self._last_fix_t: Optional[float] = None

    def add_geofence(self, geofence_id: str, fence, config: Optional[GeofenceConfig] = None) -> None:
        self.monitors[geofence_id] = GeofenceMonitor(fence, config or GeofenceConfig())

    def _gate(self, m: LocalMeasurement, predicted_sigma: float) -> str:
        if not all(math.isfinite(v) for v in (m.x, m.y, m.timestamp_s, m.accuracy_m)):
            return "non_finite"
        if m.accuracy_m <= 0.0 or m.accuracy_m > self.config.max_accuracy_m:
            return "invalid_accuracy"
        if self._last_t is None or self._last_pos is None:
            self._last_t = m.timestamp_s
            self._last_pos = (m.x, m.y)
            return "none"
        dt = max(m.timestamp_s - self._last_t, 1e-3)
        dist = math.hypot(m.x - self._last_pos[0], m.y - self._last_pos[1])
        if dist > self.config.max_jump_m + 2.0 * m.accuracy_m + 3.0 * predicted_sigma:
            return "jump"
        allowed = (
            self.config.max_speed_mps * dt
            + self.config.speed_slack_m
            + m.accuracy_m
            + 3.0 * predicted_sigma
        )
        if dist > allowed:
            return "implied_speed"
        self._last_t = m.timestamp_s
        self._last_pos = (m.x, m.y)
        return "none"

    def ingest(
        self, m: LocalMeasurement, events: Optional[List[Tuple[str, str, float]]] = None
    ) -> ReferenceEstimate:
        predicted_sigma = 0.0
        if self.kalman.initialized:
            p = self.kalman.covariance
            predicted_sigma = math.sqrt(max(0.0, p[0][0] + p[1][1]))
        reason = self._gate(m, predicted_sigma)
        if reason != "none":
            if self.kalman.initialized:
                x, y = self.kalman.position
            else:
                x = y = 0.0
            return ReferenceEstimate(m.timestamp_s, x, y, 0.0, False, reason, m.source)

        window = self.config.fusion_window_s
        self.recent = [
            r for r in self.recent if m.timestamp_s - window <= r.timestamp_s <= m.timestamp_s + 0.5
        ]
        self.recent.append(m)
        fused: FusedFix = fuse(self.recent, m.timestamp_s, self.config.fusion)
        if not fused.valid:
            return ReferenceEstimate(m.timestamp_s, 0.0, 0.0, 0.0, False, "fusion_invalid", m.source)

        if not self.kalman.initialized:
            self.kalman.initialize((fused.x, fused.y), [[fused.variance, 0.0], [0.0, fused.variance]])
        else:
            dt = m.timestamp_s - (self._last_fix_t if self._last_fix_t is not None else m.timestamp_s)
            if dt > 0:
                self.kalman.predict(dt)
            res = self.kalman.update((fused.x, fused.y), [[fused.variance, 0.0], [0.0, fused.variance]])
            if res != "accepted":
                x, y = self.kalman.position
                p = self.kalman.covariance
                return ReferenceEstimate(
                    m.timestamp_s, x, y, math.sqrt(p[0][0] + p[1][1]), False, "kalman_gated", m.source
                )

        self._last_fix_t = m.timestamp_s
        x, y = self.kalman.position
        p = self.kalman.covariance
        accuracy = math.sqrt(max(0.0, p[0][0] + p[1][1]))
        source = "fused" if fused.contributing_sources > 1 else m.source
        if events is not None:
            ts_ms = int(round(m.timestamp_s * 1000.0))
            sigma_1d = math.sqrt(max(0.0, 0.5 * (p[0][0] + p[1][1])))
            for gid, monitor in self.monitors.items():
                ev = monitor.update(ts_ms, x, y, sigma_1d)
                if ev != "none":
                    events.append((gid, ev, m.timestamp_s))
        return ReferenceEstimate(m.timestamp_s, x, y, accuracy, True, "none", source)

    def ingest_all(
        self, measurements: Sequence[LocalMeasurement]
    ) -> Tuple[List[ReferenceEstimate], List[Tuple[str, str, float]]]:
        estimates: List[ReferenceEstimate] = []
        events: List[Tuple[str, str, float]] = []
        for m in measurements:
            estimates.append(self.ingest(m, events))
        return estimates, events