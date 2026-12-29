"""2D constant-velocity Kalman filter with adaptive Q, NIS gating and RTS smoother.

Mirrors core/include/location_sdk/kalman_filter.hpp so that Python prototypes can
be validated against the C++ implementation.
"""

from __future__ import annotations

import math
from dataclasses import dataclass, field
from typing import List, Optional, Tuple

Matrix = List[List[float]]
Vector = List[float]


def identity(n: int) -> Matrix:
    return [[1.0 if i == j else 0.0 for j in range(n)] for i in range(n)]


def mat_mul(a: Matrix, b: Matrix) -> Matrix:
    n, k, m = len(a), len(b), len(b[0])
    return [[sum(a[i][t] * b[t][j] for t in range(k)) for j in range(m)] for i in range(n)]


def mat_add(a: Matrix, b: Matrix) -> Matrix:
    return [[a[i][j] + b[i][j] for j in range(len(a[0]))] for i in range(len(a))]


def mat_sub(a: Matrix, b: Matrix) -> Matrix:
    return [[a[i][j] - b[i][j] for j in range(len(a[0]))] for i in range(len(a))]


def mat_transpose(a: Matrix) -> Matrix:
    return [list(row) for row in zip(*a)]


def mat_vec(a: Matrix, v: Vector) -> Vector:
    return [sum(a[i][j] * v[j] for j in range(len(v))) for i in range(len(a))]


def mat_scale(a: Matrix, s: float) -> Matrix:
    return [[x * s for x in row] for row in a]


def symmetrize(a: Matrix) -> Matrix:
    n = len(a)
    return [[0.5 * (a[i][j] + a[j][i]) for j in range(n)] for i in range(n)]


def invert(a: Matrix) -> Optional[Matrix]:
    n = len(a)
    m = [row[:] + [1.0 if i == j else 0.0 for j in range(n)] for i, row in enumerate(a)]
    for col in range(n):
        pivot = max(range(col, n), key=lambda r: abs(m[r][col]))
        if abs(m[pivot][col]) < 1e-15:
            return None
        if pivot != col:
            m[col], m[pivot] = m[pivot], m[col]
        diag = m[col][col]
        m[col] = [v / diag for v in m[col]]
        for r in range(n):
            if r == col:
                continue
            factor = m[r][col]
            if factor:
                m[r] = [m[r][c] - factor * m[col][c] for c in range(2 * n)]
    return [row[n:] for row in m]


@dataclass
class KalmanConfig:
    accel_noise_psd: float = 1.5
    max_predict_dt_s: float = 5.0
    gate_chi2: float = 13.815510557964274
    adaptive_process_noise: bool = True
    adaptive_alpha: float = 0.25
    min_adaptive_scale: float = 0.1
    max_adaptive_scale: float = 25.0
    initial_velocity_sigma_mps: float = 2.0
    max_history: int = 2000


@dataclass
class _Step:
    transition: Matrix
    x_pred: Vector
    p_pred: Matrix
    x_filt: Vector
    p_filt: Matrix


@dataclass
class SmoothedEstimate:
    state: Vector
    covariance: Matrix


class KalmanFilter2D:
    def __init__(self, config: Optional[KalmanConfig] = None) -> None:
        self.config = config or KalmanConfig()
        self.reset()

    def reset(self) -> None:
        self.initialized = False
        self._x = [0.0, 0.0, 0.0, 0.0]
        self._p = [[0.0] * 4 for _ in range(4)]
        self.q_scale = 1.0
        self.last_nis = 0.0
        self._history: List[_Step] = []

    def initialize(
        self,
        position: Tuple[float, float],
        position_cov: Matrix,
        velocity: Tuple[float, float] = (0.0, 0.0),
    ) -> None:
        self._x = [position[0], position[1], velocity[0], velocity[1]]
        p = [[0.0] * 4 for _ in range(4)]
        p[0][0], p[0][1], p[1][0], p[1][1] = (
            position_cov[0][0],
            position_cov[0][1],
            position_cov[1][0],
            position_cov[1][1],
        )
        v2 = self.config.initial_velocity_sigma_mps ** 2
        p[2][2] = v2
        p[3][3] = v2
        self._p = p
        self.initialized = True
        self.q_scale = 1.0
        self.last_nis = 0.0
        self._history.clear()

    def initialize_with_accuracy(self, position: Tuple[float, float], sigma: float) -> None:
        s = max(sigma, 1e-3)
        self.initialize(position, [[s * s, 0.0], [0.0, s * s]])

    @property
    def state(self) -> Vector:
        return list(self._x)

    @property
    def covariance(self) -> Matrix:
        return [row[:] for row in self._p]

    @property
    def position(self) -> Tuple[float, float]:
        return self._x[0], self._x[1]

    @property
    def velocity(self) -> Tuple[float, float]:
        return self._x[2], self._x[3]

    def _process_noise(self, dt: float) -> Matrix:
        dt2 = dt * dt
        dt3 = dt2 * dt
        dt4 = dt2 * dt2
        q = self.config.accel_noise_psd * self.q_scale
        return [
            [q * dt4 / 4.0, 0.0, q * dt3 / 2.0, 0.0],
            [0.0, q * dt4 / 4.0, 0.0, q * dt3 / 2.0],
            [q * dt3 / 2.0, 0.0, q * dt2, 0.0],
            [0.0, q * dt3 / 2.0, 0.0, q * dt2],
        ]

    def predict(self, dt: float) -> None:
        if not self.initialized or dt <= 0.0 or not math.isfinite(dt):
            return
        dt = min(dt, self.config.max_predict_dt_s)
        f = identity(4)
        f[0][2] = dt
        f[1][3] = dt
        x_pred = mat_vec(f, self._x)
        p_pred = symmetrize(
            mat_add(mat_mul(mat_mul(f, self._p), mat_transpose(f)), self._process_noise(dt))
        )
        self._x, self._p = x_pred, p_pred
        step = _Step(f, x_pred, p_pred, list(x_pred), [row[:] for row in p_pred])
        if len(self._history) >= self.config.max_history:
            self._history.pop(0)
        self._history.append(step)

    def update(self, measurement: Tuple[float, float], measurement_cov: Matrix) -> str:
        if not self.initialized:
            return "not_initialized"
        y = [measurement[0] - self._x[0], measurement[1] - self._x[1]]
        s = [
            [self._p[0][0] + measurement_cov[0][0], self._p[0][1] + measurement_cov[0][1]],
            [self._p[1][0] + measurement_cov[1][0], self._p[1][1] + measurement_cov[1][1]],
        ]
        s_inv = invert(s)
        if s_inv is None:
            self.last_nis = 0.0
            return "rejected"
        siy = mat_vec(s_inv, y)
        nis = y[0] * siy[0] + y[1] * siy[1]
        self.last_nis = nis
        if not math.isfinite(nis) or nis > self.config.gate_chi2:
            if self.config.adaptive_process_noise:
                target = min(max(nis / 2.0, self.config.min_adaptive_scale), self.config.max_adaptive_scale)
                a = self.config.adaptive_alpha
                self.q_scale = min(
                    max((1.0 - a) * self.q_scale + a * target, self.config.min_adaptive_scale),
                    self.config.max_adaptive_scale,
                )
            if self._history:
                self._history[-1].x_filt = list(self._x)
                self._history[-1].p_filt = [row[:] for row in self._p]
            return "rejected"

        pht = [[self._p[r][0], self._p[r][1]] for r in range(4)]
        k = mat_mul(pht, s_inv)
        ky = mat_vec(k, y)
        self._x = [self._x[i] + ky[i] for i in range(4)]

        i_kh = identity(4)
        for r in range(4):
            i_kh[r][0] -= k[r][0]
            i_kh[r][1] -= k[r][1]
        left = mat_mul(mat_mul(i_kh, self._p), mat_transpose(i_kh))
        kr = [[sum(k[r][t] * measurement_cov[t][c] for t in range(2)) for c in range(2)] for r in range(4)]
        right = mat_mul(kr, mat_transpose(k))
        self._p = symmetrize(mat_add(left, right))

        if self.config.adaptive_process_noise:
            target = min(max(nis / 2.0, self.config.min_adaptive_scale), self.config.max_adaptive_scale)
            a = self.config.adaptive_alpha
            self.q_scale = min(
                max((1.0 - a) * self.q_scale + a * target, self.config.min_adaptive_scale),
                self.config.max_adaptive_scale,
            )

        if not self._history:
            self._history.append(_Step(identity(4), list(self._x), [row[:] for row in self._p], list(self._x), [row[:] for row in self._p]))
        self._history[-1].x_filt = list(self._x)
        self._history[-1].p_filt = [row[:] for row in self._p]
        return "accepted"

    def smooth(self) -> List[SmoothedEstimate]:
        if not self.initialized or not self._history:
            return []
        n = len(self._history)
        out: List[SmoothedEstimate] = [SmoothedEstimate([], []) for _ in range(n)]
        out[-1] = SmoothedEstimate(list(self._history[-1].x_filt), [row[:] for row in self._history[-1].p_filt])
        for idx in range(n - 2, -1, -1):
            cur, nxt = self._history[idx], self._history[idx + 1]
            p_inv = invert(nxt.p_pred)
            if p_inv is None:
                out[idx] = SmoothedEstimate(list(cur.x_filt), [row[:] for row in cur.p_filt])
                continue
            c = mat_mul(mat_mul(cur.p_filt, mat_transpose(nxt.transition)), p_inv)
            delta = [out[idx + 1].state[i] - nxt.x_pred[i] for i in range(4)]
            c_delta = mat_vec(c, delta)
            state = [cur.x_filt[i] + c_delta[i] for i in range(4)]
            p_diff = mat_sub(out[idx + 1].covariance, nxt.p_pred)
            cov = symmetrize(mat_add(cur.p_filt, mat_mul(mat_mul(c, p_diff), mat_transpose(c))))
            out[idx] = SmoothedEstimate(state, cov)
        return out