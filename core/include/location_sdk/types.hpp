#pragma once

#include <cstdint>

namespace location_sdk {

/// Geographic point in WGS-84 (or in the datum implied by the API that consumes it).
struct GeoPoint {
  double latitude_deg = 0.0;
  double longitude_deg = 0.0;
  double altitude_m = 0.0;
};

/// 2D vector (local horizontal plane, or generic math vector).
struct Vec2 {
  double x = 0.0;
  double y = 0.0;
};

/// 3D vector (ECEF / ENU / generic math vector).
struct Vec3 {
  double x = 0.0;
  double y = 0.0;
  double z = 0.0;
};

/// Local tangent-plane point in meters (East, North, Up).
struct LocalPoint {
  double east_m = 0.0;
  double north_m = 0.0;
  double up_m = 0.0;
};

/// Source of a position measurement.
enum class PositionSource : std::uint8_t {
  kUnknown = 0,
  kGnss = 1,
  kWifi = 2,
  kCell = 3,
  kBluetooth = 4,
  kPdr = 5,
  kFused = 6,
};

inline const char* to_string(PositionSource source) noexcept {
  switch (source) {
    case PositionSource::kUnknown:
      return "unknown";
    case PositionSource::kGnss:
      return "gnss";
    case PositionSource::kWifi:
      return "wifi";
    case PositionSource::kCell:
      return "cell";
    case PositionSource::kBluetooth:
      return "bluetooth";
    case PositionSource::kPdr:
      return "pdr";
    case PositionSource::kFused:
      return "fused";
  }
  return "unknown";
}

}  // namespace location_sdk