#include "location_sdk/attendance.hpp"

#include <cmath>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <memory>
#include <sstream>

#include "location_sdk/algorithm_registry.hpp"
#include "location_sdk/geofence.hpp"
#include "location_sdk/location_engine.hpp"
#include "location_sdk/outlier_detector.hpp"

namespace location_sdk {
namespace {

bool is_valid_geo(const GeoPoint& point) noexcept {
  return std::isfinite(point.latitude_deg) && std::isfinite(point.longitude_deg) &&
         std::isfinite(point.altitude_m) && point.latitude_deg >= -90.0 &&
         point.latitude_deg <= 90.0 && point.longitude_deg >= -180.0 &&
         point.longitude_deg <= 180.0;
}

bool is_blank(const std::string& text) {
  for (const char c : text) {
    if (c != ' ' && c != '\t' && c != '\r' && c != '\n') {
      return false;
    }
  }
  return true;
}

std::string sanitize_field(const std::string& text) {
  std::string out = text;
  for (char& c : out) {
    if (c == '\t' || c == '\r' || c == '\n') {
      c = ' ';
    }
  }
  return out;
}

std::string format_address(const GeoPoint& point) {
  std::ostringstream out;
  out << std::fixed << std::setprecision(6) << point.latitude_deg << "," << point.longitude_deg;
  return out.str();
}

std::string normalize_address_text(const std::string& text, const GeoPoint& point) {
  std::string clean = sanitize_field(text);
  const std::size_t first = clean.find_first_not_of(' ');
  if (first == std::string::npos) {
    return format_address(point);
  }
  const std::size_t last = clean.find_last_not_of(' ');
  return clean.substr(first, last - first + 1);
}

}  // namespace

std::string format_utc_iso8601(double timestamp_s) {
  if (!std::isfinite(timestamp_s)) {
    return "1970-01-01T00:00:00Z";
  }
  const std::time_t seconds = static_cast<std::time_t>(std::floor(timestamp_s));
  std::tm tm{};
#if defined(_WIN32)
  if (gmtime_s(&tm, &seconds) != 0) {
    return "1970-01-01T00:00:00Z";
  }
#else
  if (gmtime_r(&seconds, &tm) == nullptr) {
    return "1970-01-01T00:00:00Z";
  }
#endif
  char buffer[32]{};
  if (std::strftime(buffer, sizeof(buffer), "%Y-%m-%dT%H:%M:%SZ", &tm) == 0) {
    return "1970-01-01T00:00:00Z";
  }
  return std::string(buffer);
}

std::string format_attendance_record(const AttendanceResult& result) {
  std::ostringstream out;
  const std::string timestamp = result.timestamp.empty() ? "unknown" : result.timestamp;
  out << "time=" << sanitize_field(timestamp) << "\tuser_id=" << sanitize_field(result.user_id)
      << "\taddress=" << sanitize_field(result.address) << "\tresult=" << sanitize_field(result.status)
      << "\tdistance_m=" << std::fixed << std::setprecision(3) << result.distance_m
      << "\tradius_m=" << result.radius_m << "\toffice=" << sanitize_field(result.office_name)
      << "\taccuracy_m=" << result.accuracy_m
      << "\tintegrity=" << sanitize_field(result.integrity.empty() ? "ok" : result.integrity);
  return out.str();
}

bool append_attendance_text(const std::string& path, const std::string& line) {
  if (path.empty()) {
    return false;
  }
  std::ofstream out(path, std::ios::app | std::ios::binary);
  if (!out) {
    return false;
  }
  out << line;
  if (line.empty() || line.back() != '\n') {
    out << '\n';
  }
  return static_cast<bool>(out);
}

bool append_attendance_record(const std::string& path, const AttendanceResult& result) {
  return append_attendance_text(path, format_attendance_record(result));
}

AttendanceService::AttendanceService(const AttendanceConfig& config) : config_(config) {}

bool AttendanceService::config_valid() const noexcept {
  return is_valid_geo(config_.office) && std::isfinite(config_.radius_m) && config_.radius_m > 0.0;
}

AttendanceResult AttendanceService::check_in(const AttendancePunch& punch) const {
  AttendanceResult result;
  result.user_id = punch.user_id;
  result.position = punch.position;
  result.radius_m = config_.radius_m;
  result.accuracy_m = punch.horizontal_accuracy_m;
  result.office_name = config_.office_name;
  result.integrity = integrity_flag_name(punch.integrity_flags);
  result.timestamp =
      punch.timestamp_text.empty() ? format_utc_iso8601(punch.timestamp_s) : punch.timestamp_text;
  result.address = normalize_address_text(punch.address_text, punch.position);

  const auto finalize = [&result]() {
    result.plain_text = format_attendance_record(result);
    return result;
  };

  if (!config_valid()) {
    result.status = "INVALID_CONFIG";
    result.reason = "invalid_office_or_radius";
    return finalize();
  }
  if (is_blank(punch.user_id) || !is_valid_geo(punch.position) || !std::isfinite(punch.timestamp_s) ||
      !std::isfinite(punch.horizontal_accuracy_m) || !std::isfinite(punch.trust)) {
    result.status = "INVALID_REQUEST";
    result.reason = "invalid_user_or_position_or_accuracy";
    return finalize();
  }
  const std::string integrity_name =
      config_.integrity_algorithm.empty()
          ? AlgorithmRegistry::instance().default_name(AlgorithmCategory::kIntegrity)
          : config_.integrity_algorithm;
  std::unique_ptr<IntegrityAlgorithm> integrity =
      AlgorithmRegistry::instance().create_integrity(integrity_name, config_.integrity);
  if (!integrity) {
    result.status = "INVALID_CONFIG";
    result.reason = "unknown_integrity_algorithm";
    return finalize();
  }
  IntegritySignals signals;
  signals.flags = punch.integrity_flags;
  signals.trust = punch.trust;
  signals.gnss_wifi_imu_consistent = punch.gnss_wifi_imu_consistent;
  signals.server_time_verified = punch.server_time_verified;
  const IntegrityDecision decision = integrity->evaluate(signals);
  result.integrity = decision.integrity;
  result.integrity_risk_score = decision.risk_score;
  if (!decision.allowed) {
    result.status = "REJECTED_INTEGRITY";
    result.reason = decision.reason;
    return finalize();
  }

  LocationEngine engine(config_.office);
  GeofenceConfig fence_config;
  fence_config.enter_margin_m = 0.0;
  fence_config.exit_margin_m = 0.0;
  fence_config.use_confidence = false;
  fence_config.min_dwell_ms = 0;
  fence_config.exit_grace_ms = 0;
  if (!engine.add_geofence("office",
                           Geofence::circle(Vec2{0.0, 0.0}, config_.radius_m),
                           fence_config)) {
    result.status = "INVALID_CONFIG";
    result.reason = "geofence_rejected";
    return finalize();
  }

  const LocalPoint local = geodetic_to_local(punch.position, config_.office);
  result.distance_m = std::hypot(local.east_m, local.north_m);

  PositionMeasurement measurement;
  measurement.timestamp_s = punch.timestamp_s;
  measurement.geo = punch.position;
  measurement.horizontal_accuracy_m = punch.horizontal_accuracy_m;
  measurement.source = punch.source;
  measurement.trust = punch.trust;

  const LocationEstimate estimate = engine.ingest(measurement);
  if (!estimate.measurement_accepted) {
    result.status = "INVALID_MEASUREMENT";
    result.reason = to_string(estimate.outlier_reason);
    return finalize();
  }

  result.distance_m = std::hypot(estimate.position_m.x, estimate.position_m.y);
  const bool inside = engine.geofence_state("office") == GeofenceState::kInside;
  result.success = inside;
  result.status = inside ? "SUCCESS" : "OUTSIDE";
  result.reason = inside ? "within_radius" : "outside_radius";
  return finalize();
}

}  // namespace location_sdk