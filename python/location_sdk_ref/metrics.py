"""Positioning accuracy metrics and report helpers."""

from __future__ import annotations

import math
from dataclasses import dataclass
from typing import Dict, Iterable, List, Sequence, Tuple


def percentile(values: Sequence[float], p: float) -> float:
    """Linear-interpolation percentile (same definition as numpy's default)."""
    if not values:
        return float("nan")
    if p <= 0:
        return min(values)
    if p >= 100:
        return max(values)
    ordered = sorted(values)
    rank = (len(ordered) - 1) * p / 100.0
    lo = int(math.floor(rank))
    hi = int(math.ceil(rank))
    if lo == hi:
        return ordered[lo]
    frac = rank - lo
    return ordered[lo] * (1.0 - frac) + ordered[hi] * frac


@dataclass
class ErrorStats:
    count: int
    rmse_2d: float
    mean_error: float
    cep50: float
    cep95: float
    r95: float
    max_error: float
    bias_east: float
    bias_north: float

    def as_dict(self) -> Dict[str, float]:
        return {
            "count": self.count,
            "rmse_2d": self.rmse_2d,
            "mean_error": self.mean_error,
            "cep50": self.cep50,
            "cep95": self.cep95,
            "r95": self.r95,
            "max_error": self.max_error,
            "bias_east": self.bias_east,
            "bias_north": self.bias_north,
        }


def evaluate_positions(
    truth: Iterable[Tuple[float, float]], estimates: Iterable[Tuple[float, float]]
) -> ErrorStats:
    """Evaluate 2D local positions (East, North) in meters."""
    truth_list = list(truth)
    est_list = list(estimates)
    if len(truth_list) != len(est_list):
        raise ValueError("truth and estimates must have the same length")
    if not truth_list:
        return ErrorStats(0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0)
    errors = [math.hypot(e[0] - t[0], e[1] - t[1]) for t, e in zip(truth_list, est_list)]
    sq = sum(err * err for err in errors)
    bias_e = sum(e[0] - t[0] for t, e in zip(truth_list, est_list)) / len(errors)
    bias_n = sum(e[1] - t[1] for t, e in zip(truth_list, est_list)) / len(errors)
    return ErrorStats(
        count=len(errors),
        rmse_2d=math.sqrt(sq / len(errors)),
        mean_error=sum(errors) / len(errors),
        cep50=percentile(errors, 50),
        cep95=percentile(errors, 95),
        r95=percentile(errors, 95),
        max_error=max(errors),
        bias_east=bias_e,
        bias_north=bias_n,
    )


def rmse_2d(truth: Iterable[Tuple[float, float]], estimates: Iterable[Tuple[float, float]]) -> float:
    return evaluate_positions(truth, estimates).rmse_2d


def cep50(errors: Sequence[float]) -> float:
    return percentile(errors, 50)


def cep95(errors: Sequence[float]) -> float:
    return percentile(errors, 95)


def r95(errors: Sequence[float]) -> float:
    return percentile(errors, 95)


def geofence_metrics(predicted_inside: Sequence[bool], true_inside: Sequence[bool]) -> Dict[str, float]:
    """Binary classification metrics for geofence inside/outside decisions."""
    tp = sum(1 for p, t in zip(predicted_inside, true_inside) if p and t)
    fp = sum(1 for p, t in zip(predicted_inside, true_inside) if p and not t)
    fn = sum(1 for p, t in zip(predicted_inside, true_inside) if not p and t)
    tn = sum(1 for p, t in zip(predicted_inside, true_inside) if not p and not t)
    precision = tp / (tp + fp) if tp + fp else 1.0
    recall = tp / (tp + fn) if tp + fn else 1.0
    f1 = 2 * precision * recall / (precision + recall) if precision + recall else 0.0
    return {
        "tp": tp,
        "fp": fp,
        "fn": fn,
        "tn": tn,
        "precision": precision,
        "recall": recall,
        "f1": f1,
    }