"""Pure-Python reference implementation of the location-sdk algorithms.

Used for algorithm validation, offline evaluation and teaching; the production
implementation lives in ``core/`` (C++17).
"""

from .coordinates import (
    bd09_to_gcj02,
    bd09_to_wgs84,
    distance_m,
    ecef_to_geodetic,
    enu_to_geodetic,
    gcj02_to_bd09,
    gcj02_to_wgs84,
    geodetic_to_ecef,
    geodetic_to_enu,
    haversine_m,
    vincenty_m,
    wgs84_to_bd09,
    wgs84_to_gcj02,
)
from .fusion import (
    FusedFix,
    FusionConfig,
    LocalMeasurement,
    compute_weight,
    covariance_intersection,
    fuse,
)
from .geofence import (
    CircleGeofence,
    GeofenceConfig,
    GeofenceMonitor,
    PolygonGeofence,
)
from .kalman import KalmanConfig, KalmanFilter2D
from .metrics import cep50, cep95, evaluate_positions, percentile, r95, rmse_2d
from .simulator import generate_measurements, generate_track

__all__ = [
    "CircleGeofence",
    "FusedFix",
    "FusionConfig",
    "GeofenceConfig",
    "GeofenceMonitor",
    "KalmanConfig",
    "KalmanFilter2D",
    "LocalMeasurement",
    "PolygonGeofence",
    "bd09_to_gcj02",
    "bd09_to_wgs84",
    "cep50",
    "cep95",
    "compute_weight",
    "covariance_intersection",
    "distance_m",
    "ecef_to_geodetic",
    "enu_to_geodetic",
    "evaluate_positions",
    "fuse",
    "gcj02_to_bd09",
    "gcj02_to_wgs84",
    "generate_measurements",
    "generate_track",
    "geodetic_to_ecef",
    "geodetic_to_enu",
    "haversine_m",
    "percentile",
    "r95",
    "rmse_2d",
    "vincenty_m",
    "wgs84_to_bd09",
    "wgs84_to_gcj02",
]