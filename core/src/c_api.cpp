#include "location_sdk/c_api.h"

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

#include "location_sdk/attendance.hpp"
#include "location_sdk/location_engine.hpp"
#include "location_sdk/version.hpp"

struct ls_engine {
  location_sdk::LocationEngine engine;
  std::vector<location_sdk::GeofenceEvent> pending_events;

  ls_engine(const location_sdk::GeoPoint& origin, const location_sdk::EngineConfig& config)
      : engine(origin, config) {}
};

namespace {

void fill_estimate(const location_sdk::LocationEstimate& src, ls_estimate* dst) {
  if (dst == nullptr) return;
  std::memset(dst, 0, sizeof(*dst));
  dst->valid = src.valid ? 1 : 0;
  dst->timestamp_s = src.timestamp_s;
  dst->geo.latitude_deg = src.geo.latitude_deg;
  dst->geo.longitude_deg = src.geo.longitude_deg;
  dst->geo.altitude_m = src.geo.altitude_m;
  dst->east_m = src.position_m.x;
  dst->north_m = src.position_m.y;
  dst->velocity_east_mps = src.velocity_mps.x;
  dst->velocity_north_mps = src.velocity_mps.y;
  dst->accuracy_m = src.accuracy_m;
  dst->nis = src.nis;
  dst->measurement_accepted = src.measurement_accepted ? 1 : 0;
  dst->outlier_rejected = src.outlier_rejected ? 1 : 0;
  dst->outlier_reason = static_cast<int>(src.outlier_reason);
  dst->kalman_gated = src.kalman_gated ? 1 : 0;
  dst->pdr_only = src.pdr_only ? 1 : 0;
  dst->source = static_cast<int>(src.source);
}

location_sdk::GeofenceConfig make_geofence_config(int64_t min_dwell_ms, int64_t exit_grace_ms,
                                                 double enter_margin_m, double exit_margin_m) {
  location_sdk::GeofenceConfig cfg;
  cfg.min_dwell_ms = min_dwell_ms < 0 ? 0 : min_dwell_ms;
  cfg.exit_grace_ms = exit_grace_ms < 0 ? 0 : exit_grace_ms;
  cfg.enter_margin_m = enter_margin_m;
  cfg.exit_margin_m = exit_margin_m;
  return cfg;
}

template <std::size_t N>
void copy_cstr(char (&dst)[N], const std::string& src) {
  std::memset(dst, 0, N);
  if (N == 0) return;
  const std::size_t copy_len = std::min<std::size_t>(src.size(), N - 1);
  std::memcpy(dst, src.data(), copy_len);
  dst[copy_len] = '\0';
}

std::string optional_cstr(const char* text) { return text == nullptr ? std::string() : std::string(text); }

}  // namespace

extern "C" {

const char* ls_version(void) { return location_sdk::version_string(); }

ls_engine* ls_engine_create(const ls_geo_point* origin) {
  if (origin == nullptr) return nullptr;
  try {
    location_sdk::GeoPoint o{origin->latitude_deg, origin->longitude_deg, origin->altitude_m};
    return new ls_engine(o, location_sdk::EngineConfig{});
  } catch (...) {
    return nullptr;
  }
}

ls_engine* ls_engine_create_with_config(const ls_geo_point* origin, const ls_engine_config* config) {
  if (origin == nullptr) return nullptr;
  try {
    location_sdk::GeoPoint o{origin->latitude_deg, origin->longitude_deg, origin->altitude_m};
    location_sdk::EngineConfig cfg;
    if (config != nullptr) {
      cfg.enable_pdr = config->enable_pdr != 0;
      if (config->fusion_window_s > 0.0) cfg.fusion_window_s = config->fusion_window_s;
      if (config->gnss_gap_pdr_after_s > 0.0) cfg.gnss_gap_pdr_after_s = config->gnss_gap_pdr_after_s;
    }
    return new ls_engine(o, cfg);
  } catch (...) {
    return nullptr;
  }
}

void ls_engine_destroy(ls_engine* engine) { delete engine; }

void ls_engine_reset(ls_engine* engine) {
  if (engine == nullptr) return;
  engine->engine.reset();
  engine->pending_events.clear();
}

int ls_engine_add_circle_geofence(ls_engine* engine, const char* id, ls_vec2 center_m, double radius_m,
                                  int64_t min_dwell_ms, int64_t exit_grace_ms, double enter_margin_m,
                                  double exit_margin_m) {
  if (engine == nullptr || id == nullptr || id[0] == '\0') return 0;
  const auto fence = location_sdk::Geofence::circle(location_sdk::Vec2{center_m.x, center_m.y}, radius_m);
  const auto cfg = make_geofence_config(min_dwell_ms, exit_grace_ms, enter_margin_m, exit_margin_m);
  return engine->engine.add_geofence(id, fence, cfg) ? 1 : 0;
}

int ls_engine_add_polygon_geofence(ls_engine* engine, const char* id, const ls_vec2* vertices_m,
                                   int vertex_count, int64_t min_dwell_ms, int64_t exit_grace_ms,
                                   double enter_margin_m, double exit_margin_m) {
  if (engine == nullptr || id == nullptr || id[0] == '\0' || vertices_m == nullptr || vertex_count < 3) {
    return 0;
  }
  std::vector<location_sdk::Vec2> vertices;
  vertices.reserve(static_cast<std::size_t>(vertex_count));
  for (int i = 0; i < vertex_count; ++i) {
    vertices.push_back(location_sdk::Vec2{vertices_m[i].x, vertices_m[i].y});
  }
  const auto fence = location_sdk::Geofence::polygon(std::move(vertices));
  const auto cfg = make_geofence_config(min_dwell_ms, exit_grace_ms, enter_margin_m, exit_margin_m);
  return engine->engine.add_geofence(id, fence, cfg) ? 1 : 0;
}

int ls_engine_remove_geofence(ls_engine* engine, const char* id) {
  if (engine == nullptr || id == nullptr) return 0;
  return engine->engine.remove_geofence(id) ? 1 : 0;
}

int ls_engine_geofence_state(const ls_engine* engine, const char* id) {
  if (engine == nullptr || id == nullptr) return LS_GEOFENCE_STATE_NOT_FOUND;
  if (!engine->engine.has_geofence(id)) return LS_GEOFENCE_STATE_NOT_FOUND;
  return static_cast<int>(engine->engine.geofence_state(id));
}

int ls_engine_ingest(ls_engine* engine, double timestamp_s, double latitude_deg, double longitude_deg,
                     double altitude_m, double horizontal_accuracy_m, int source, double trust,
                     ls_estimate* out) {
  if (engine == nullptr) return 0;
  location_sdk::PositionMeasurement m;
  m.timestamp_s = timestamp_s;
  m.geo = location_sdk::GeoPoint{latitude_deg, longitude_deg, altitude_m};
  m.horizontal_accuracy_m = horizontal_accuracy_m;
  if (source < 0 || source > 6) return 0;
  m.source = static_cast<location_sdk::PositionSource>(source);
  m.trust = trust;
  const location_sdk::LocationEstimate est = engine->engine.ingest(m, &engine->pending_events);
  fill_estimate(est, out);
  return 1;
}

int ls_engine_ingest_nmea(ls_engine* engine, const char* nmea_line, double timestamp_s, ls_estimate* out) {
  if (engine == nullptr || nmea_line == nullptr) return 0;
  const location_sdk::LocationEstimate est =
      engine->engine.ingest_nmea(std::string_view(nmea_line), timestamp_s, &engine->pending_events);
  fill_estimate(est, out);
  return 1;
}

int ls_engine_ingest_imu(ls_engine* engine, double timestamp_s, double ax, double ay, double az, double gx,
                         double gy, double gz, ls_estimate* out) {
  if (engine == nullptr) return 0;
  location_sdk::ImuSample sample;
  sample.timestamp_s = timestamp_s;
  sample.accel_mps2 = location_sdk::Vec3{ax, ay, az};
  sample.gyro_radps = location_sdk::Vec3{gx, gy, gz};
  const location_sdk::LocationEstimate est = engine->engine.ingest_imu(sample);
  fill_estimate(est, out);
  return 1;
}

int ls_engine_poll_geofence_events(ls_engine* engine, ls_geofence_event* out_events, int max_events) {
  if (engine == nullptr || out_events == nullptr || max_events <= 0) return 0;
  int written = 0;
  while (written < max_events && !engine->pending_events.empty()) {
    const auto& src = engine->pending_events.front();
    ls_geofence_event& dst = out_events[written];
    std::memset(&dst, 0, sizeof(dst));
    const std::size_t copy_len = std::min<std::size_t>(src.geofence_id.size(), sizeof(dst.geofence_id) - 1);
    std::memcpy(dst.geofence_id, src.geofence_id.data(), copy_len);
    dst.geofence_id[copy_len] = '\0';
    switch (src.type) {
      case location_sdk::GeofenceEventType::kEntered:
        dst.type = LS_GEOFENCE_EVENT_ENTERED;
        break;
      case location_sdk::GeofenceEventType::kExited:
        dst.type = LS_GEOFENCE_EVENT_EXITED;
        break;
      default:
        dst.type = LS_GEOFENCE_EVENT_NONE;
        break;
    }
    dst.timestamp_ms = src.timestamp_ms;
    dst.east_m = src.position_m.x;
    dst.north_m = src.position_m.y;
    dst.signed_distance_m = src.signed_distance_m;
    dst.inside_probability = src.inside_probability;
    dst.inside_duration_ms = src.inside_duration_ms;
    engine->pending_events.erase(engine->pending_events.begin());
    ++written;
  }
  return written;
}

int ls_attendance_check_in(const ls_geo_point* office, const char* office_name, double radius_m,
                           const char* user_id, const ls_geo_point* position, double timestamp_s,
                           const char* timestamp_text, double horizontal_accuracy_m, int source,
                           double trust, const char* address_text, ls_attendance_result* out) {
  return ls_attendance_check_in_ex(office, office_name, radius_m, user_id, position, timestamp_s,
                                   timestamp_text, horizontal_accuracy_m, source, trust,
                                   LS_INTEGRITY_OK, address_text, out);
}

int ls_attendance_check_in_ex(const ls_geo_point* office, const char* office_name, double radius_m,
                              const char* user_id, const ls_geo_point* position, double timestamp_s,
                              const char* timestamp_text, double horizontal_accuracy_m, int source,
                              double trust, int integrity_flags, const char* address_text,
                              ls_attendance_result* out) {
  if (office == nullptr || position == nullptr || user_id == nullptr || out == nullptr) return 0;
  if (source < 0 || source > 6) return 0;
  try {
    location_sdk::AttendanceConfig config;
    config.office = location_sdk::GeoPoint{office->latitude_deg, office->longitude_deg, office->altitude_m};
    config.radius_m = radius_m;
    config.office_name = optional_cstr(office_name);

    location_sdk::AttendancePunch punch;
    punch.user_id = optional_cstr(user_id);
    punch.position = location_sdk::GeoPoint{position->latitude_deg, position->longitude_deg, position->altitude_m};
    punch.timestamp_s = timestamp_s;
    punch.timestamp_text = optional_cstr(timestamp_text);
    punch.horizontal_accuracy_m = horizontal_accuracy_m;
    punch.source = static_cast<location_sdk::PositionSource>(source);
    punch.trust = trust;
    punch.integrity_flags = static_cast<std::uint32_t>(integrity_flags);
    punch.address_text = optional_cstr(address_text);

    const location_sdk::AttendanceService service(config);
    const location_sdk::AttendanceResult result = service.check_in(punch);
    std::memset(out, 0, sizeof(*out));
    out->success = result.success ? 1 : 0;
    copy_cstr(out->status, result.status);
    copy_cstr(out->reason, result.reason);
    copy_cstr(out->user_id, result.user_id);
    copy_cstr(out->timestamp, result.timestamp);
    copy_cstr(out->address, result.address);
    copy_cstr(out->office_name, result.office_name);
    out->distance_m = result.distance_m;
    out->radius_m = result.radius_m;
    out->accuracy_m = result.accuracy_m;
    out->latitude_deg = result.position.latitude_deg;
    out->longitude_deg = result.position.longitude_deg;
    out->altitude_m = result.position.altitude_m;
    copy_cstr(out->integrity, result.integrity);
    copy_cstr(out->plain_text, result.plain_text);
    return 1;
  } catch (...) {
    return 0;
  }
}

}  // extern "C"