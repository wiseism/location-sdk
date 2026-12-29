"""Coordinate transforms and geodesic helpers (mirror of core/src/coordinates.cpp)."""

from __future__ import annotations

import math
from typing import Tuple

WGS84_A = 6378137.0
WGS84_F = 1.0 / 298.257223563
WGS84_B = 6356752.3142451793
WGS84_E2 = 0.0066943799901413165

GCJ_A = 6378245.0
GCJ_EE = 0.00669342162296594323

PI = math.pi


def deg2rad(deg: float) -> float:
    return deg * PI / 180.0


def rad2deg(rad: float) -> float:
    return rad * 180.0 / PI


def _transform_lat(x: float, y: float) -> float:
    ret = -100.0 + 2.0 * x + 3.0 * y + 0.2 * y * y + 0.1 * x * y + 0.2 * math.sqrt(abs(x))
    ret += (20.0 * math.sin(6.0 * x * PI) + 20.0 * math.sin(2.0 * x * PI)) * 2.0 / 3.0
    ret += (20.0 * math.sin(y * PI) + 40.0 * math.sin(y / 3.0 * PI)) * 2.0 / 3.0
    ret += (160.0 * math.sin(y / 12.0 * PI) + 320.0 * math.sin(y * PI / 30.0)) * 2.0 / 3.0
    return ret


def _transform_lon(x: float, y: float) -> float:
    ret = 300.0 + x + 2.0 * y + 0.1 * x * x + 0.1 * x * y + 0.1 * math.sqrt(abs(x))
    ret += (20.0 * math.sin(6.0 * x * PI) + 20.0 * math.sin(2.0 * x * PI)) * 2.0 / 3.0
    ret += (20.0 * math.sin(x * PI) + 40.0 * math.sin(x / 3.0 * PI)) * 2.0 / 3.0
    ret += (150.0 * math.sin(x / 12.0 * PI) + 300.0 * math.sin(x / 30.0 * PI)) * 2.0 / 3.0
    return ret


def is_out_of_china(lat: float, lon: float) -> bool:
    return lon < 72.004 or lon > 137.8347 or lat < 0.8293 or lat > 55.8271


def wgs84_to_gcj02(lat: float, lon: float) -> Tuple[float, float]:
    if is_out_of_china(lat, lon):
        return lat, lon
    dlat = _transform_lat(lon - 105.0, lat - 35.0)
    dlon = _transform_lon(lon - 105.0, lat - 35.0)
    radlat = deg2rad(lat)
    magic = math.sin(radlat)
    magic = 1.0 - GCJ_EE * magic * magic
    sqrt_magic = math.sqrt(magic)
    dlat = (dlat * 180.0) / ((GCJ_A * (1.0 - GCJ_EE)) / (magic * sqrt_magic) * PI)
    dlon = (dlon * 180.0) / (GCJ_A / sqrt_magic * math.cos(radlat) * PI)
    return lat + dlat, lon + dlon


def gcj02_to_wgs84(lat: float, lon: float) -> Tuple[float, float]:
    if is_out_of_china(lat, lon):
        return lat, lon
    wlat, wlon = lat, lon
    for _ in range(8):
        glat, glon = wgs84_to_gcj02(wlat, wlon)
        dlat = glat - lat
        dlon = glon - lon
        wlat -= dlat
        wlon -= dlon
        if abs(dlat) < 1e-11 and abs(dlon) < 1e-11:
            break
    return wlat, wlon


def gcj02_to_bd09(lat: float, lon: float) -> Tuple[float, float]:
    if is_out_of_china(lat, lon):
        return lat, lon
    x_pi = PI * 3000.0 / 180.0
    z = math.hypot(lon, lat) + 0.00002 * math.sin(lat * x_pi)
    theta = math.atan2(lat, lon) + 0.000003 * math.cos(lon * x_pi)
    return z * math.sin(theta) + 0.006, z * math.cos(theta) + 0.0065


def bd09_to_gcj02(lat: float, lon: float) -> Tuple[float, float]:
    if is_out_of_china(lat, lon):
        return lat, lon
    x_pi = PI * 3000.0 / 180.0
    x = lon - 0.0065
    y = lat - 0.006
    z = math.hypot(x, y) - 0.00002 * math.sin(y * x_pi)
    theta = math.atan2(y, x) - 0.000003 * math.cos(x * x_pi)
    glat, glon = z * math.sin(theta), z * math.cos(theta)
    for _ in range(8):
        blat, blon = gcj02_to_bd09(glat, glon)
        dlat = lat - blat
        dlon = lon - blon
        glat += dlat
        glon += dlon
        if abs(dlat) < 1e-12 and abs(dlon) < 1e-12:
            break
    return glat, glon


def wgs84_to_bd09(lat: float, lon: float) -> Tuple[float, float]:
    return gcj02_to_bd09(*wgs84_to_gcj02(lat, lon))


def bd09_to_wgs84(lat: float, lon: float) -> Tuple[float, float]:
    return gcj02_to_wgs84(*bd09_to_gcj02(lat, lon))


def geodetic_to_ecef(lat: float, lon: float, alt: float = 0.0) -> Tuple[float, float, float]:
    rlat, rlon = deg2rad(lat), deg2rad(lon)
    sin_lat, cos_lat = math.sin(rlat), math.cos(rlat)
    n = WGS84_A / math.sqrt(1.0 - WGS84_E2 * sin_lat * sin_lat)
    x = (n + alt) * cos_lat * math.cos(rlon)
    y = (n + alt) * cos_lat * math.sin(rlon)
    z = (n * (1.0 - WGS84_E2) + alt) * sin_lat
    return x, y, z


def ecef_to_geodetic(x: float, y: float, z: float) -> Tuple[float, float, float]:
    p = math.hypot(x, y)
    if p < 1e-9:
        return (90.0 if z >= 0 else -90.0), 0.0, abs(z) - WGS84_B
    lon = math.atan2(y, x)
    ep2 = (WGS84_A * WGS84_A - WGS84_B * WGS84_B) / (WGS84_B * WGS84_B)
    theta = math.atan2(z * WGS84_A, p * WGS84_B)
    st, ct = math.sin(theta), math.cos(theta)
    lat = math.atan2(z + ep2 * WGS84_B * st**3, p - WGS84_E2 * WGS84_A * ct**3)
    alt = 0.0
    for _ in range(10):
        sl = math.sin(lat)
        n = WGS84_A / math.sqrt(1.0 - WGS84_E2 * sl * sl)
        alt = p / math.cos(lat) - n
        nxt = math.atan2(z, p * (1.0 - WGS84_E2 * n / (n + alt)))
        if abs(nxt - lat) < 1e-14:
            lat = nxt
            break
        lat = nxt
    return rad2deg(lat), rad2deg(lon), alt


def geodetic_to_enu(
    lat: float, lon: float, alt: float, lat0: float, lon0: float, alt0: float = 0.0
) -> Tuple[float, float, float]:
    x, y, z = geodetic_to_ecef(lat, lon, alt)
    x0, y0, z0 = geodetic_to_ecef(lat0, lon0, alt0)
    dx, dy, dz = x - x0, y - y0, z - z0
    rlat0, rlon0 = deg2rad(lat0), deg2rad(lon0)
    slat, clat = math.sin(rlat0), math.cos(rlat0)
    slon, clon = math.sin(rlon0), math.cos(rlon0)
    east = -slon * dx + clon * dy
    north = -slat * clon * dx - slat * slon * dy + clat * dz
    up = clat * clon * dx + clat * slon * dy + slat * dz
    return east, north, up


def enu_to_geodetic(
    east: float, north: float, up: float, lat0: float, lon0: float, alt0: float = 0.0
) -> Tuple[float, float, float]:
    x0, y0, z0 = geodetic_to_ecef(lat0, lon0, alt0)
    rlat0, rlon0 = deg2rad(lat0), deg2rad(lon0)
    slat, clat = math.sin(rlat0), math.cos(rlat0)
    slon, clon = math.sin(rlon0), math.cos(rlon0)
    dx = -slon * east - slat * clon * north + clat * clon * up
    dy = clon * east - slat * slon * north + clat * slon * up
    dz = clat * north + slat * up
    return ecef_to_geodetic(x0 + dx, y0 + dy, z0 + dz)


def haversine_m(lat1: float, lon1: float, lat2: float, lon2: float) -> float:
    p1, p2 = deg2rad(lat1), deg2rad(lat2)
    dp = p2 - p1
    dl = deg2rad(lon2 - lon1)
    h = math.sin(dp / 2) ** 2 + math.cos(p1) * math.cos(p2) * math.sin(dl / 2) ** 2
    return 2.0 * WGS84_A * math.asin(math.sqrt(min(1.0, max(0.0, h))))


def vincenty_m(lat1: float, lon1: float, lat2: float, lon2: float) -> float:
    f = WGS84_F
    a, b = WGS84_A, WGS84_B
    phi1, phi2 = deg2rad(lat1), deg2rad(lat2)
    l = deg2rad(lon2 - lon1)
    u1 = math.atan((1 - f) * math.tan(phi1))
    u2 = math.atan((1 - f) * math.tan(phi2))
    su1, cu1 = math.sin(u1), math.cos(u1)
    su2, cu2 = math.sin(u2), math.cos(u2)
    lam = l
    for _ in range(200):
        sl, cl = math.sin(lam), math.cos(lam)
        sin_sigma = math.sqrt((cu2 * sl) ** 2 + (cu1 * su2 - su1 * cu2 * cl) ** 2)
        if sin_sigma < 1e-15:
            return 0.0
        cos_sigma = su1 * su2 + cu1 * cu2 * cl
        sigma = math.atan2(sin_sigma, cos_sigma)
        sin_alpha = cu1 * cu2 * sl / sin_sigma
        cos_sq_alpha = 1.0 - sin_alpha * sin_alpha
        cos_2sm = cos_sigma - 2.0 * su1 * su2 / cos_sq_alpha if cos_sq_alpha > 1e-15 else 0.0
        c = f / 16.0 * cos_sq_alpha * (4.0 + f * (4.0 - 3.0 * cos_sq_alpha))
        prev = lam
        lam = l + (1.0 - c) * f * sin_alpha * (
            sigma + c * sin_sigma * (cos_2sm + c * cos_sigma * (-1.0 + 2.0 * cos_2sm * cos_2sm))
        )
        if abs(lam - prev) < 1e-12:
            break
    else:
        return haversine_m(lat1, lon1, lat2, lon2)
    u_sq = cos_sq_alpha * (a * a - b * b) / (b * b)
    cap_a = 1.0 + u_sq / 16384.0 * (4096.0 + u_sq * (-768.0 + u_sq * (320.0 - 175.0 * u_sq)))
    cap_b = u_sq / 1024.0 * (256.0 + u_sq * (-128.0 + u_sq * (74.0 - 47.0 * u_sq)))
    delta_sigma = cap_b * sin_sigma * (
        cos_2sm
        + cap_b / 4.0 * (cos_sigma * (-1.0 + 2.0 * cos_2sm * cos_2sm)
                         - cap_b / 6.0 * cos_2sm * (-3.0 + 4.0 * sin_sigma**2) * (-3.0 + 4.0 * cos_2sm**2))
    )
    return b * cap_a * (sigma - delta_sigma)


def distance_m(lat1: float, lon1: float, lat2: float, lon2: float) -> float:
    return vincenty_m(lat1, lon1, lat2, lon2)