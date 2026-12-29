#include "location_sdk/coordinates.hpp"

#include <algorithm>
#include <cmath>

namespace location_sdk {
namespace {

constexpr double kGcjSemiMajorAxisM = 6378245.0;
constexpr double kGcjEccentricitySq = 0.00669342162296594323;
constexpr double kMetresPerDegreeLat = 111319.49079327358;  // at equator on WGS-84

double transform_latitude(double x, double y) noexcept {
  double ret = -100.0 + 2.0 * x + 3.0 * y + 0.2 * y * y + 0.1 * x * y + 0.2 * std::sqrt(std::fabs(x));
  ret += (20.0 * std::sin(6.0 * x * kPi) + 20.0 * std::sin(2.0 * x * kPi)) * 2.0 / 3.0;
  ret += (20.0 * std::sin(y * kPi) + 40.0 * std::sin(y / 3.0 * kPi)) * 2.0 / 3.0;
  ret += (160.0 * std::sin(y / 12.0 * kPi) + 320.0 * std::sin(y * kPi / 30.0)) * 2.0 / 3.0;
  return ret;
}

double transform_longitude(double x, double y) noexcept {
  double ret =
      300.0 + x + 2.0 * y + 0.1 * x * x + 0.1 * x * y + 0.1 * std::sqrt(std::fabs(x));
  ret += (20.0 * std::sin(6.0 * x * kPi) + 20.0 * std::sin(2.0 * x * kPi)) * 2.0 / 3.0;
  ret += (20.0 * std::sin(x * kPi) + 40.0 * std::sin(x / 3.0 * kPi)) * 2.0 / 3.0;
  ret += (150.0 * std::sin(x / 12.0 * kPi) + 300.0 * std::sin(x / 30.0 * kPi)) * 2.0 / 3.0;
  return ret;
}

GeoPoint wgs84_offset_once(const GeoPoint& wgs84) noexcept {
  double dlat = transform_latitude(wgs84.longitude_deg - 105.0, wgs84.latitude_deg - 35.0);
  double dlon = transform_longitude(wgs84.longitude_deg - 105.0, wgs84.latitude_deg - 35.0);
  const double rad_lat = deg_to_rad(wgs84.latitude_deg);
  double magic = std::sin(rad_lat);
  magic = 1.0 - kGcjEccentricitySq * magic * magic;
  const double sqrt_magic = std::sqrt(magic);
  dlat = (dlat * 180.0) /
         ((kGcjSemiMajorAxisM * (1.0 - kGcjEccentricitySq)) / (magic * sqrt_magic) * kPi);
  dlon = (dlon * 180.0) / (kGcjSemiMajorAxisM / sqrt_magic * std::cos(rad_lat) * kPi);
  return GeoPoint{wgs84.latitude_deg + dlat, wgs84.longitude_deg + dlon, wgs84.altitude_m};
}

}  // namespace

double deg_to_rad(double deg) noexcept { return deg * kPi / 180.0; }
double rad_to_deg(double rad) noexcept { return rad * 180.0 / kPi; }

double normalize_angle_deg(double deg) noexcept {
  double result = std::fmod(deg, 360.0);
  if (result < 0.0) result += 360.0;
  return result;
}

Vec3 geodetic_to_ecef(const GeoPoint& p) noexcept {
  const double lat = deg_to_rad(p.latitude_deg);
  const double lon = deg_to_rad(p.longitude_deg);
  const double sin_lat = std::sin(lat);
  const double cos_lat = std::cos(lat);
  const double n = kWgs84SemiMajorAxisM / std::sqrt(1.0 - kWgs84EccentricitySq * sin_lat * sin_lat);
  const double x = (n + p.altitude_m) * cos_lat * std::cos(lon);
  const double y = (n + p.altitude_m) * cos_lat * std::sin(lon);
  const double z = (n * (1.0 - kWgs84EccentricitySq) + p.altitude_m) * sin_lat;
  return Vec3{x, y, z};
}

GeoPoint ecef_to_geodetic(const Vec3& ecef) noexcept {
  const double x = ecef.x;
  const double y = ecef.y;
  const double z = ecef.z;
  const double p = std::sqrt(x * x + y * y);
  if (p < 1e-9) {
    const double lat = z >= 0.0 ? 90.0 : -90.0;
    const double alt = std::fabs(z) - kWgs84SemiMinorAxisM;
    return GeoPoint{lat, 0.0, alt};
  }
  const double lon = std::atan2(y, x);
  // Bowring initial estimate followed by fixed-point refinement.
  const double ep2 = (kWgs84SemiMajorAxisM * kWgs84SemiMajorAxisM -
                      kWgs84SemiMinorAxisM * kWgs84SemiMinorAxisM) /
                     (kWgs84SemiMinorAxisM * kWgs84SemiMinorAxisM);
  const double theta = std::atan2(z * kWgs84SemiMajorAxisM, p * kWgs84SemiMinorAxisM);
  const double sin_theta = std::sin(theta);
  const double cos_theta = std::cos(theta);
  double lat = std::atan2(z + ep2 * kWgs84SemiMinorAxisM * sin_theta * sin_theta * sin_theta,
                          p - kWgs84EccentricitySq * kWgs84SemiMajorAxisM * cos_theta * cos_theta *
                                  cos_theta);
  double alt = 0.0;
  for (int i = 0; i < 8; ++i) {
    const double sin_lat = std::sin(lat);
    const double n = kWgs84SemiMajorAxisM / std::sqrt(1.0 - kWgs84EccentricitySq * sin_lat * sin_lat);
    alt = p / std::cos(lat) - n;
    const double next_lat = std::atan2(z, p * (1.0 - kWgs84EccentricitySq * n / (n + alt)));
    if (std::fabs(next_lat - lat) < 1e-14) {
      lat = next_lat;
      break;
    }
    lat = next_lat;
  }
  return GeoPoint{rad_to_deg(lat), rad_to_deg(lon), alt};
}

Vec3 ecef_to_enu(const Vec3& ecef, const Vec3& origin_ecef, double origin_lat_rad,
                 double origin_lon_rad) noexcept {
  const double dx = ecef.x - origin_ecef.x;
  const double dy = ecef.y - origin_ecef.y;
  const double dz = ecef.z - origin_ecef.z;
  const double sin_lat = std::sin(origin_lat_rad);
  const double cos_lat = std::cos(origin_lat_rad);
  const double sin_lon = std::sin(origin_lon_rad);
  const double cos_lon = std::cos(origin_lon_rad);
  const double east = -sin_lon * dx + cos_lon * dy;
  const double north = -sin_lat * cos_lon * dx - sin_lat * sin_lon * dy + cos_lat * dz;
  const double up = cos_lat * cos_lon * dx + cos_lat * sin_lon * dy + sin_lat * dz;
  return Vec3{east, north, up};
}

Vec3 enu_to_ecef(const Vec3& enu, const Vec3& origin_ecef, double origin_lat_rad,
                 double origin_lon_rad) noexcept {
  const double sin_lat = std::sin(origin_lat_rad);
  const double cos_lat = std::cos(origin_lat_rad);
  const double sin_lon = std::sin(origin_lon_rad);
  const double cos_lon = std::cos(origin_lon_rad);
  const double dx = -sin_lon * enu.x - sin_lat * cos_lon * enu.y + cos_lat * cos_lon * enu.z;
  const double dy = cos_lon * enu.x - sin_lat * sin_lon * enu.y + cos_lat * sin_lon * enu.z;
  const double dz = cos_lat * enu.y + sin_lat * enu.z;
  return Vec3{origin_ecef.x + dx, origin_ecef.y + dy, origin_ecef.z + dz};
}

LocalPoint geodetic_to_local(const GeoPoint& point, const GeoPoint& origin) noexcept {
  const Vec3 origin_ecef = geodetic_to_ecef(origin);
  const Vec3 ecef = geodetic_to_ecef(point);
  const Vec3 enu = ecef_to_enu(ecef, origin_ecef, deg_to_rad(origin.latitude_deg),
                               deg_to_rad(origin.longitude_deg));
  return LocalPoint{enu.x, enu.y, enu.z};
}

GeoPoint local_to_geodetic(const LocalPoint& local, const GeoPoint& origin) noexcept {
  const Vec3 origin_ecef = geodetic_to_ecef(origin);
  const Vec3 ecef = enu_to_ecef(Vec3{local.east_m, local.north_m, local.up_m}, origin_ecef,
                                deg_to_rad(origin.latitude_deg), deg_to_rad(origin.longitude_deg));
  return ecef_to_geodetic(ecef);
}

double haversine_distance_m(const GeoPoint& a, const GeoPoint& b) noexcept {
  const double lat1 = deg_to_rad(a.latitude_deg);
  const double lat2 = deg_to_rad(b.latitude_deg);
  const double dlat = lat2 - lat1;
  const double dlon = deg_to_rad(b.longitude_deg - a.longitude_deg);
  const double sin_dlat = std::sin(dlat / 2.0);
  const double sin_dlon = std::sin(dlon / 2.0);
  const double h = sin_dlat * sin_dlat + std::cos(lat1) * std::cos(lat2) * sin_dlon * sin_dlon;
  const double clamped = std::clamp(h, 0.0, 1.0);
  return 2.0 * kWgs84SemiMajorAxisM * std::asin(std::sqrt(clamped));
}

double vincenty_distance_m(const GeoPoint& a, const GeoPoint& b) noexcept {
  const double f = kWgs84Flattening;
  const double a_axis = kWgs84SemiMajorAxisM;
  const double b_axis = kWgs84SemiMinorAxisM;
  const double phi1 = deg_to_rad(a.latitude_deg);
  const double phi2 = deg_to_rad(b.latitude_deg);
  const double l = deg_to_rad(b.longitude_deg - a.longitude_deg);
  const double u1 = std::atan((1.0 - f) * std::tan(phi1));
  const double u2 = std::atan((1.0 - f) * std::tan(phi2));
  const double sin_u1 = std::sin(u1);
  const double cos_u1 = std::cos(u1);
  const double sin_u2 = std::sin(u2);
  const double cos_u2 = std::cos(u2);

  double lambda = l;
  double sin_sigma = 0.0;
  double cos_sigma = 0.0;
  double sigma = 0.0;
  double cos_sq_alpha = 0.0;
  double cos_2sigma_m = 0.0;
  bool converged = false;
  for (int iter = 0; iter < 200; ++iter) {
    const double sin_lambda = std::sin(lambda);
    const double cos_lambda = std::cos(lambda);
    sin_sigma = std::sqrt((cos_u2 * sin_lambda) * (cos_u2 * sin_lambda) +
                          (cos_u1 * sin_u2 - sin_u1 * cos_u2 * cos_lambda) *
                              (cos_u1 * sin_u2 - sin_u1 * cos_u2 * cos_lambda));
    if (sin_sigma < 1e-15) return 0.0;
    cos_sigma = sin_u1 * sin_u2 + cos_u1 * cos_u2 * cos_lambda;
    sigma = std::atan2(sin_sigma, cos_sigma);
    const double sin_alpha = cos_u1 * cos_u2 * sin_lambda / sin_sigma;
    cos_sq_alpha = 1.0 - sin_alpha * sin_alpha;
    cos_2sigma_m = cos_sq_alpha > 1e-15 ? cos_sigma - 2.0 * sin_u1 * sin_u2 / cos_sq_alpha : 0.0;
    const double c = f / 16.0 * cos_sq_alpha * (4.0 + f * (4.0 - 3.0 * cos_sq_alpha));
    const double lambda_prev = lambda;
    lambda = l + (1.0 - c) * f * sin_alpha *
                     (sigma + c * sin_sigma *
                                  (cos_2sigma_m + c * cos_sigma *
                                                       (-1.0 + 2.0 * cos_2sigma_m * cos_2sigma_m)));
    if (std::fabs(lambda - lambda_prev) < 1e-12) {
      converged = true;
      break;
    }
  }
  if (!converged) return haversine_distance_m(a, b);

  const double u_sq = cos_sq_alpha * (a_axis * a_axis - b_axis * b_axis) / (b_axis * b_axis);
  const double cap_a = 1.0 + u_sq / 16384.0 * (4096.0 + u_sq * (-768.0 + u_sq * (320.0 - 175.0 * u_sq)));
  const double cap_b = u_sq / 1024.0 * (256.0 + u_sq * (-128.0 + u_sq * (74.0 - 47.0 * u_sq)));
  const double delta_sigma =
      cap_b * sin_sigma *
      (cos_2sigma_m +
       cap_b / 4.0 *
           (cos_sigma * (-1.0 + 2.0 * cos_2sigma_m * cos_2sigma_m) -
            cap_b / 6.0 * cos_2sigma_m * (-3.0 + 4.0 * sin_sigma * sin_sigma) *
                (-3.0 + 4.0 * cos_2sigma_m * cos_2sigma_m)));
  return b_axis * cap_a * (sigma - delta_sigma);
}

double distance_m(const GeoPoint& a, const GeoPoint& b) noexcept {
  return vincenty_distance_m(a, b);
}

double initial_bearing_deg(const GeoPoint& a, const GeoPoint& b) noexcept {
  const double lat1 = deg_to_rad(a.latitude_deg);
  const double lat2 = deg_to_rad(b.latitude_deg);
  const double dlon = deg_to_rad(b.longitude_deg - a.longitude_deg);
  const double y = std::sin(dlon) * std::cos(lat2);
  const double x = std::cos(lat1) * std::sin(lat2) - std::sin(lat1) * std::cos(lat2) * std::cos(dlon);
  return normalize_angle_deg(rad_to_deg(std::atan2(y, x)));
}

GeoPoint destination_point(const GeoPoint& start, double bearing_deg, double distance_m) noexcept {
  const double delta = distance_m / kWgs84SemiMajorAxisM;
  const double theta = deg_to_rad(bearing_deg);
  const double phi1 = deg_to_rad(start.latitude_deg);
  const double lambda1 = deg_to_rad(start.longitude_deg);
  const double sin_phi1 = std::sin(phi1);
  const double cos_phi1 = std::cos(phi1);
  const double sin_delta = std::sin(delta);
  const double cos_delta = std::cos(delta);
  const double sin_phi2 = std::clamp(sin_phi1 * cos_delta + cos_phi1 * sin_delta * std::cos(theta), -1.0, 1.0);
  const double phi2 = std::asin(sin_phi2);
  const double lambda2 =
      lambda1 + std::atan2(std::sin(theta) * sin_delta * cos_phi1,
                           cos_delta - sin_phi1 * std::sin(phi2));
  return GeoPoint{rad_to_deg(phi2), rad_to_deg(lambda2), start.altitude_m};
}

bool is_out_of_china(const GeoPoint& p) noexcept {
  return p.longitude_deg < 72.004 || p.longitude_deg > 137.8347 || p.latitude_deg < 0.8293 ||
         p.latitude_deg > 55.8271;
}

GeoPoint wgs84_to_gcj02(const GeoPoint& wgs84) noexcept {
  if (is_out_of_china(wgs84)) return wgs84;
  return wgs84_offset_once(wgs84);
}

GeoPoint gcj02_to_wgs84(const GeoPoint& gcj02) noexcept {
  if (is_out_of_china(gcj02)) return gcj02;
  // Fixed-point iteration: wgs <- wgs + (gcj - f(wgs)).
  GeoPoint wgs = gcj02;
  for (int i = 0; i < 8; ++i) {
    const GeoPoint projected = wgs84_to_gcj02(wgs);
    const double dlat = projected.latitude_deg - gcj02.latitude_deg;
    const double dlon = projected.longitude_deg - gcj02.longitude_deg;
    wgs.latitude_deg -= dlat;
    wgs.longitude_deg -= dlon;
    if (std::fabs(dlat) < 1e-11 && std::fabs(dlon) < 1e-11) break;
  }
  wgs.altitude_m = gcj02.altitude_m;
  return wgs;
}

GeoPoint gcj02_to_bd09(const GeoPoint& gcj02) noexcept {
  if (is_out_of_china(gcj02)) return gcj02;
  constexpr double x_pi = kPi * 3000.0 / 180.0;
  const double z = std::hypot(gcj02.longitude_deg, gcj02.latitude_deg) +
                   0.00002 * std::sin(gcj02.latitude_deg * x_pi);
  const double theta = std::atan2(gcj02.latitude_deg, gcj02.longitude_deg) +
                       0.000003 * std::cos(gcj02.longitude_deg * x_pi);
  return GeoPoint{z * std::sin(theta) + 0.006, z * std::cos(theta) + 0.0065, gcj02.altitude_m};
}

GeoPoint bd09_to_gcj02(const GeoPoint& bd09) noexcept {
  if (is_out_of_china(bd09)) return bd09;
  constexpr double x_pi = kPi * 3000.0 / 180.0;
  const double x = bd09.longitude_deg - 0.0065;
  const double y = bd09.latitude_deg - 0.006;
  const double z = std::hypot(x, y) - 0.00002 * std::sin(y * x_pi);
  const double theta = std::atan2(y, x) - 0.000003 * std::cos(x * x_pi);
  GeoPoint gcj{z * std::sin(theta), z * std::cos(theta), bd09.altitude_m};
  // The closed-form BD-09 -> GCJ-02 formula is only an approximation (~0.1 m error).
  // Refine with fixed-point iterations so the inverse is numerically exact.
  for (int i = 0; i < 8; ++i) {
    const GeoPoint projected = gcj02_to_bd09(gcj);
    const double dlat = bd09.latitude_deg - projected.latitude_deg;
    const double dlon = bd09.longitude_deg - projected.longitude_deg;
    gcj.latitude_deg += dlat;
    gcj.longitude_deg += dlon;
    if (std::fabs(dlat) < 1e-12 && std::fabs(dlon) < 1e-12) break;
  }
  return gcj;
}

GeoPoint wgs84_to_bd09(const GeoPoint& wgs84) noexcept { return gcj02_to_bd09(wgs84_to_gcj02(wgs84)); }

GeoPoint bd09_to_wgs84(const GeoPoint& bd09) noexcept { return gcj02_to_wgs84(bd09_to_gcj02(bd09)); }

double datum_offset_m(const GeoPoint& wgs84) noexcept {
  const GeoPoint gcj = wgs84_to_gcj02(wgs84);
  return haversine_distance_m(wgs84, gcj);
}

}  // namespace location_sdk