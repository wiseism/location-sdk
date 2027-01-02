#pragma once

#include <cstdint>
#include <string>

#include "location_sdk/coordinates.hpp"
#include "location_sdk/integrity.hpp"
#include "location_sdk/types.hpp"

namespace location_sdk {

/// Attendance check-in configuration.
///
/// The office location and radius are configuration items; `radius_m` is the
/// "x meters" range configured by the caller. A punch succeeds when the
/// LocationSDK estimate is accepted and falls inside the circle of radius
/// `radius_m` centered on `office` (WGS-84 horizontal plane).
struct AttendanceConfig {
  GeoPoint office;          ///< Office center in WGS-84.
  double radius_m = 50.0;   ///< Allowed radius x in meters (must be finite and > 0).
  std::string office_name;  ///< Optional human-readable office label.
  IntegrityConfig integrity;  ///< Anti-cheat rule configuration.
  /// Pluggable integrity evaluator name; empty selects the category default.
  std::string integrity_algorithm = algorithm_names::kIntegrityDefault;
};

/// One check-in request passed to AttendanceService.
struct AttendancePunch {
  std::string user_id;            ///< User identifier (required, non-blank).
  GeoPoint position;              ///< Reported location in WGS-84.
  double timestamp_s = 0.0;       ///< Unix timestamp in seconds.
  std::string timestamp_text;     ///< Optional ISO-8601 text; UTC format used when empty.
  double horizontal_accuracy_m = 10.0;
  PositionSource source = PositionSource::kGnss;
  double trust = 1.0;
  std::uint32_t integrity_flags = kIntegrityOk;  ///< Client device integrity flags.
  /// GNSS/Wi-Fi/IMU consistency check result from the evidence chain.
  bool gnss_wifi_imu_consistent = true;
  /// Whether the punch timestamp was checked against a trusted server clock.
  bool server_time_verified = true;
  std::string address_text;  ///< Optional reverse-geocoded address; coordinate text used when blank.
};

struct AttendanceResult {
  bool success = false;
  std::string status;     ///< SUCCESS / OUTSIDE / INVALID_MEASUREMENT / INVALID_REQUEST / INVALID_CONFIG
  std::string reason;     ///< Machine-readable detail (e.g. within_radius, invalid_accuracy).
  std::string user_id;
  std::string timestamp;  ///< Punch time text.
  std::string address;    ///< Geographic address text: reverse-geocoded text or "latitude,longitude".
  std::string office_name;
  double distance_m = 0.0;  ///< Horizontal ENU distance to office center.
  double radius_m = 0.0;
  double accuracy_m = 0.0;
  GeoPoint position;
  std::string integrity;  ///< "ok" or first integrity flag (e.g. "mock_location").
  double integrity_risk_score = 0.0;  ///< Heuristic risk in [0, 1].
  std::string plain_text;  ///< One-line plain-text record, no trailing newline.
};

/// Attendance check-in service built on LocationSDK's LocationEngine.
///
/// Each check-in creates a fresh LocationEngine whose origin is the office,
/// registers a circle geofence of radius `radius_m`, and feeds the reported
/// measurement through the SDK's outlier gate, fusion and Kalman filter.
/// Geofence hysteresis/confidence gates are disabled so the boundary is the
/// exact configured radius rather than a probabilistic threshold.
class AttendanceService {
 public:
  explicit AttendanceService(const AttendanceConfig& config);

  bool config_valid() const noexcept;
  AttendanceResult check_in(const AttendancePunch& punch) const;
  const AttendanceConfig& config() const noexcept { return config_; }

 private:
  AttendanceConfig config_;
};

/// Format Unix timestamp seconds as UTC ISO-8601 "YYYY-MM-DDTHH:MM:SSZ".
std::string format_utc_iso8601(double timestamp_s);

/// Format a result as a tab-separated plain-text record line:
/// time=<...>\tuser_id=<...>\taddress=<lat,lon>\tresult=<...>\tdistance_m=<...>...
std::string format_attendance_record(const AttendanceResult& result);

/// Append one plain-text record line to `path` (creates/appends; adds '\n').
bool append_attendance_record(const std::string& path, const AttendanceResult& result);
bool append_attendance_text(const std::string& path, const std::string& line);

}  // namespace location_sdk