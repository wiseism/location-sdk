#pragma once

#include "location_sdk/types.hpp"

namespace location_sdk {

// ---------------------------------------------------------------------------
// WGS-84 ellipsoid constants
// ---------------------------------------------------------------------------
inline constexpr double kPi = 3.14159265358979323846;
inline constexpr double kWgs84SemiMajorAxisM = 6378137.0;
inline constexpr double kWgs84Flattening = 1.0 / 298.257223563;
inline constexpr double kWgs84SemiMinorAxisM = 6356752.3142451793;
inline constexpr double kWgs84EccentricitySq = 0.0066943799901413165;

double deg_to_rad(double deg) noexcept;
double rad_to_deg(double rad) noexcept;
double normalize_angle_deg(double deg) noexcept;

// ---------------------------------------------------------------------------
// Geodetic <-> ECEF <-> local ENU
// ---------------------------------------------------------------------------
Vec3 geodetic_to_ecef(const GeoPoint& point) noexcept;
GeoPoint ecef_to_geodetic(const Vec3& ecef) noexcept;

Vec3 ecef_to_enu(const Vec3& ecef, const Vec3& origin_ecef, double origin_lat_rad,
                 double origin_lon_rad) noexcept;
Vec3 enu_to_ecef(const Vec3& enu, const Vec3& origin_ecef, double origin_lat_rad,
                 double origin_lon_rad) noexcept;

/// Convert WGS-84 geographic point into local ENU coordinates relative to `origin`.
LocalPoint geodetic_to_local(const GeoPoint& point, const GeoPoint& origin) noexcept;

/// Convert local ENU coordinates back to WGS-84 geographic point.
GeoPoint local_to_geodetic(const LocalPoint& local, const GeoPoint& origin) noexcept;

// ---------------------------------------------------------------------------
// Distance and bearing on WGS-84
// ---------------------------------------------------------------------------
double haversine_distance_m(const GeoPoint& a, const GeoPoint& b) noexcept;

/// Vincenty inverse formula (millimeter-level on WGS-84). Falls back to haversine
/// for coincident or nearly antipodal points where Vincenty does not converge.
double vincenty_distance_m(const GeoPoint& a, const GeoPoint& b) noexcept;

/// Primary distance API: Vincenty with haversine fallback.
double distance_m(const GeoPoint& a, const GeoPoint& b) noexcept;

/// Forward azimuth at `a` towards `b`, degrees in [0, 360).
double initial_bearing_deg(const GeoPoint& a, const GeoPoint& b) noexcept;

/// Spherical destination point given start, bearing (degrees) and distance (meters).
GeoPoint destination_point(const GeoPoint& start, double bearing_deg, double distance_m) noexcept;

// ---------------------------------------------------------------------------
// Chinese datum offsets: WGS-84 <-> GCJ-02 <-> BD-09
// ---------------------------------------------------------------------------
/// Rough bounding check used by GCJ-02 offset: points outside China are unchanged.
bool is_out_of_china(const GeoPoint& wgs84) noexcept;

GeoPoint wgs84_to_gcj02(const GeoPoint& wgs84) noexcept;
/// Iterative inverse of wgs84_to_gcj02, converges below 1e-9 degrees.
GeoPoint gcj02_to_wgs84(const GeoPoint& gcj02) noexcept;

GeoPoint gcj02_to_bd09(const GeoPoint& gcj02) noexcept;
GeoPoint bd09_to_gcj02(const GeoPoint& bd09) noexcept;

GeoPoint wgs84_to_bd09(const GeoPoint& wgs84) noexcept;
GeoPoint bd09_to_wgs84(const GeoPoint& bd09) noexcept;

/// GCJ-02 -> WGS-84 correction magnitude in meters (useful for diagnostics).
double datum_offset_m(const GeoPoint& wgs84) noexcept;

}  // namespace location_sdk