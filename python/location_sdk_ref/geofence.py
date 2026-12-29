"""Geofence geometry and debounced monitor (mirror of core/src/geofence.cpp)."""

from __future__ import annotations

import math
from dataclasses import dataclass, field
from typing import List, Tuple

from .coordinates import PI

_VERTEX = Tuple[float, float]


def _normal_cdf(z: float) -> float:
    return 0.5 * (1.0 + math.erf(z / math.sqrt(2.0)))


def _point_segment_distance(px: float, py: float, ax: float, ay: float, bx: float, by: float) -> float:
    vx, vy = bx - ax, by - ay
    len_sq = vx * vx + vy * vy
    if len_sq <= 1e-18:
        return math.hypot(px - ax, py - ay)
    t = ((px - ax) * vx + (py - ay) * vy) / len_sq
    t = min(max(t, 0.0), 1.0)
    return math.hypot(px - (ax + t * vx), py - (ay + t * vy))


@dataclass
class CircleGeofence:
    cx: float
    cy: float
    radius_m: float

    @property
    def valid(self) -> bool:
        return self.radius_m > 0.0 and math.isfinite(self.cx) and math.isfinite(self.cy)

    def contains(self, x: float, y: float) -> bool:
        return self.valid and math.hypot(x - self.cx, y - self.cy) <= self.radius_m

    def signed_distance_m(self, x: float, y: float) -> float:
        if not self.valid:
            return -math.inf
        return self.radius_m - math.hypot(x - self.cx, y - self.cy)

    def inside_probability(self, x: float, y: float, accuracy_m: float) -> float:
        if not self.valid:
            return 0.0
        sigma = max(accuracy_m, 1e-3)
        return min(max(_normal_cdf(self.signed_distance_m(x, y) / sigma), 0.0), 1.0)

    @property
    def area_m2(self) -> float:
        return PI * self.radius_m * self.radius_m if self.valid else 0.0


@dataclass
class PolygonGeofence:
    vertices: List[_VERTEX]

    @property
    def valid(self) -> bool:
        return len(self.vertices) >= 3

    def contains(self, x: float, y: float) -> bool:
        if not self.valid:
            return False
        n = len(self.vertices)
        inside = False
        j = n - 1
        for i in range(n):
            ax, ay = self.vertices[j]
            bx, by = self.vertices[i]
            if _point_segment_distance(x, y, ax, ay, bx, by) <= 1e-9:
                return True
            if (ay > y) != (by > y):
                x_int = (bx - ax) * (y - ay) / (by - ay) + ax
                if x < x_int:
                    inside = not inside
            j = i
        return inside

    def signed_distance_m(self, x: float, y: float) -> float:
        if not self.valid:
            return -math.inf
        n = len(self.vertices)
        d = min(
            _point_segment_distance(x, y, *self.vertices[i], *self.vertices[(i + 1) % n])
            for i in range(n)
        )
        return d if self.contains(x, y) else -d

    def inside_probability(self, x: float, y: float, accuracy_m: float) -> float:
        sigma = max(accuracy_m, 1e-3)
        return min(max(_normal_cdf(self.signed_distance_m(x, y) / sigma), 0.0), 1.0)

    @property
    def area_m2(self) -> float:
        if not self.valid:
            return 0.0
        n = len(self.vertices)
        twice = sum(
            self.vertices[i][0] * self.vertices[(i + 1) % n][1]
            - self.vertices[(i + 1) % n][0] * self.vertices[i][1]
            for i in range(n)
        )
        return 0.5 * abs(twice)


@dataclass
class GeofenceConfig:
    enter_margin_m: float = 0.0
    exit_margin_m: float = 0.0
    use_confidence: bool = True
    min_enter_confidence: float = 0.85
    max_exit_confidence: float = 0.15
    min_dwell_ms: int = 0
    exit_grace_ms: int = 0


@dataclass
class GeofenceMonitor:
    fence: object
    config: GeofenceConfig = field(default_factory=GeofenceConfig)

    def __post_init__(self) -> None:
        self.state = "unknown"
        self._enter_pending = False
        self._exit_pending = False
        self._enter_since = 0
        self._exit_since = 0
        self._inside_since = 0
        self.last_sdf = 0.0
        self.last_probability = 0.0

    def reset(self) -> None:
        self.__post_init__()

    def update(self, timestamp_ms: int, x: float, y: float, accuracy_m: float) -> str:
        sdf = self.fence.signed_distance_m(x, y)
        sigma = max(accuracy_m, 0.1)
        prob = self.fence.inside_probability(x, y, sigma)
        self.last_sdf, self.last_probability = sdf, prob
        cfg = self.config
        inside_candidate = sdf >= cfg.enter_margin_m and (
            not cfg.use_confidence or prob >= cfg.min_enter_confidence
        )
        outside_candidate = sdf < -cfg.exit_margin_m or (
            cfg.use_confidence and prob <= cfg.max_exit_confidence
        )

        if self.state != "inside":
            self._exit_pending = False
            if inside_candidate:
                if not self._enter_pending or timestamp_ms < self._enter_since:
                    self._enter_pending = True
                    self._enter_since = timestamp_ms
                if timestamp_ms - self._enter_since >= cfg.min_dwell_ms:
                    self.state = "inside"
                    self._inside_since = self._enter_since
                    self._enter_pending = False
                    return "entered"
            else:
                self._enter_pending = False
                if self.state == "unknown" and outside_candidate:
                    self.state = "outside"
            return "none"

        self._enter_pending = False
        if outside_candidate:
            if not self._exit_pending or timestamp_ms < self._exit_since:
                self._exit_pending = True
                self._exit_since = timestamp_ms
            if timestamp_ms - self._exit_since >= cfg.exit_grace_ms:
                self.state = "outside"
                self._exit_pending = False
                self._inside_since = 0
                return "exited"
        else:
            self._exit_pending = False
        return "none"

    def inside_duration_ms(self, now_ms: int) -> int:
        if self.state != "inside":
            return 0
        return max(0, now_ms - self._inside_since)