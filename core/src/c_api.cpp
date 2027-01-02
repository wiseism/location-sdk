#include "location_sdk/c_api.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <exception>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "location_sdk/algorithm_registry.hpp"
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

thread_local std::string g_last_error;

void set_last_error(const std::string& message) { g_last_error = message; }
void clear_last_error() { g_last_error.clear(); }

template <std::size_t N>
void copy_cstr(char (&dst)[N], const std::string& src) {
  std::memset(dst, 0, N);
  if (N == 0) return;
  const std::size_t copy_len = std::min<std::size_t>(src.size(), N - 1);
  std::memcpy(dst, src.data(), copy_len);
  dst[copy_len] = '\0';
}

bool copy_cstr_n(char* dst, std::size_t size, const std::string& src) {
  if (dst == nullptr || size == 0) return false;
  std::memset(dst, 0, size);
  const std::size_t copy_len = std::min<std::size_t>(src.size(), size - 1);
  std::memcpy(dst, src.data(), copy_len);
  dst[copy_len] = '\0';
  return true;
}

std::string optional_cstr(const char* text) { return text == nullptr ? std::string() : std::string(text); }

location_sdk::EngineConfig make_engine_config(const ls_engine_config* config) {
  location_sdk::EngineConfig cfg;
  if (config != nullptr) {
    cfg.enable_pdr = config->enable_pdr != 0;
    if (config->fusion_window_s > 0.0) cfg.fusion_window_s = config->fusion_window_s;
    if (config->gnss_gap_pdr_after_s > 0.0) cfg.gnss_gap_pdr_after_s = config->gnss_gap_pdr_after_s;
  }
  return cfg;
}

bool validate_engine_plugins(const location_sdk::EngineConfig& cfg) {
  const location_sdk::AlgorithmRegistry& registry = location_sdk::AlgorithmRegistry::instance();
  auto check = [&registry](location_sdk::AlgorithmCategory category, const std::string& name,
                           const char* label) -> bool {
    const std::string resolved = name.empty() ? registry.default_name(category) : name;
    if (resolved.empty() || !registry.has(category, resolved)) {
      set_last_error(std::string("unknown ") + label + " algorithm: " + resolved);
      return false;
    }
    return true;
  };
  return check(location_sdk::AlgorithmCategory::kOutlier, cfg.outlier_algorithm, "outlier") &&
         check(location_sdk::AlgorithmCategory::kFusion, cfg.fusion_algorithm, "fusion") &&
         check(location_sdk::AlgorithmCategory::kFilter, cfg.filter_algorithm, "filter") &&
         check(location_sdk::AlgorithmCategory::kPdr, cfg.pdr_algorithm, "pdr") &&
         check(location_sdk::AlgorithmCategory::kGeofence, cfg.geofence_algorithm, "geofence") &&
         check(location_sdk::AlgorithmCategory::kCorrection, cfg.correction_algorithm, "correction") &&
         check(location_sdk::AlgorithmCategory::kSourcePolicy, cfg.source_policy_algorithm,
               "source_policy") &&
         check(location_sdk::AlgorithmCategory::kIndoor, cfg.indoor_algorithm, "indoor");
}

ls_engine* create_engine(const ls_geo_point* origin, const location_sdk::EngineConfig& cfg) {
  if (origin == nullptr) {
    set_last_error("origin is null");
    return nullptr;
  }
  // Validate before invoking the C++ constructor so the C ABI remains safe in
  // Emscripten builds where C++ exceptions are disabled.
  if (!validate_engine_plugins(cfg)) return nullptr;
  try {
    location_sdk::GeoPoint o{origin->latitude_deg, origin->longitude_deg, origin->altitude_m};
    return new ls_engine(o, cfg);
  } catch (const std::exception& error) {
    set_last_error(error.what());
    return nullptr;
  } catch (...) {
    set_last_error("failed to create location engine");
    return nullptr;
  }
}

bool valid_algorithm_category(int category, location_sdk::AlgorithmCategory* out) {
  if (out == nullptr || category < 0 || category > 8) return false;
  *out = static_cast<location_sdk::AlgorithmCategory>(category);
  return true;
}

std::string plugin_name_for(const location_sdk::EngineConfig& cfg, location_sdk::AlgorithmCategory category) {
  switch (category) {
    case location_sdk::AlgorithmCategory::kOutlier:
      return cfg.outlier_algorithm;
    case location_sdk::AlgorithmCategory::kFusion:
      return cfg.fusion_algorithm;
    case location_sdk::AlgorithmCategory::kFilter:
      return cfg.filter_algorithm;
    case location_sdk::AlgorithmCategory::kPdr:
      return cfg.pdr_algorithm;
    case location_sdk::AlgorithmCategory::kGeofence:
      return cfg.geofence_algorithm;
    case location_sdk::AlgorithmCategory::kCorrection:
      return cfg.correction_algorithm;
    case location_sdk::AlgorithmCategory::kSourcePolicy:
      return cfg.source_policy_algorithm;
    case location_sdk::AlgorithmCategory::kIndoor:
      return cfg.indoor_algorithm;
    case location_sdk::AlgorithmCategory::kIntegrity:
      return {};
  }
  return {};
}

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

void fill_indoor_state(const location_sdk::IndoorState& src, ls_indoor_state* dst) {
  if (dst == nullptr) return;
  std::memset(dst, 0, sizeof(*dst));
  dst->valid = src.valid ? 1 : 0;
  dst->floor_known = src.floor_known ? 1 : 0;
  dst->floor = src.floor;
  dst->indoor = src.indoor ? 1 : 0;
  dst->indoor_confidence = src.indoor_confidence;
  dst->relative_altitude_m = src.relative_altitude_m;
  dst->pressure_hpa = src.pressure_hpa;
  copy_cstr(dst->floor_id, src.floor_id);
  copy_cstr(dst->source, src.source);
}

}  // namespace

extern "C" {

const char* ls_version(void) { return location_sdk::version_string(); }

const char* ls_last_error(void) { return g_last_error.c_str(); }

int ls_algorithm_count(void) {
  return static_cast<int>(location_sdk::AlgorithmRegistry::instance().list_all().size());
}

int ls_algorithm_list(ls_algorithm_info* out, int max_count) {
  if (out == nullptr || max_count <= 0) return 0;
  const std::vector<location_sdk::AlgorithmDescriptor> all =
      location_sdk::AlgorithmRegistry::instance().list_all();
  const int limit = std::min<int>(max_count, static_cast<int>(all.size()));
  for (int i = 0; i < limit; ++i) {
    ls_algorithm_info& dst = out[i];
    std::memset(&dst, 0, sizeof(dst));
    dst.category = static_cast<int>(all[static_cast<std::size_t>(i)].category);
    copy_cstr(dst.name, all[static_cast<std::size_t>(i)].name);
    copy_cstr(dst.description, all[static_cast<std::size_t>(i)].description);
    dst.is_default = all[static_cast<std::size_t>(i)].is_default ? 1 : 0;
  }
  return limit;
}

int ls_algorithm_exists(int category, const char* name) {
  location_sdk::AlgorithmCategory parsed{};
  if (!valid_algorithm_category(category, &parsed) || name == nullptr || name[0] == '\0') return 0;
  return location_sdk::AlgorithmRegistry::instance().has(parsed, name) ? 1 : 0;
}

const char* ls_algorithm_default_name(int category) {
  location_sdk::AlgorithmCategory parsed{};
  if (!valid_algorithm_category(category, &parsed)) return nullptr;
  static thread_local std::string name;
  name = location_sdk::AlgorithmRegistry::instance().default_name(parsed);
  return name.empty() ? nullptr : name.c_str();
}

ls_engine* ls_engine_create(const ls_geo_point* origin) {
  clear_last_error();
  return create_engine(origin, location_sdk::EngineConfig{});
}

ls_engine* ls_engine_create_with_config(const ls_geo_point* origin, const ls_engine_config* config) {
  clear_last_error();
  return create_engine(origin, make_engine_config(config));
}

ls_engine* ls_engine_create_with_plugin_names(const ls_geo_point* origin, const ls_engine_config* config,
                                              const char* outlier, const char* fusion, const char* filter,
                                              const char* pdr, const char* geofence) {
  return ls_engine_create_with_plugin_names_v2(origin, config, outlier, fusion, filter, pdr, geofence,
                                               nullptr, nullptr, nullptr);
}

ls_engine* ls_engine_create_with_plugin_names_v2(const ls_geo_point* origin,
                                                 const ls_engine_config* config, const char* outlier,
                                                 const char* fusion, const char* filter, const char* pdr,
                                                 const char* geofence, const char* correction,
                                                 const char* source_policy, const char* indoor) {
  clear_last_error();
  location_sdk::EngineConfig cfg = make_engine_config(config);
  cfg.outlier_algorithm = optional_cstr(outlier);
  cfg.fusion_algorithm = optional_cstr(fusion);
  cfg.filter_algorithm = optional_cstr(filter);
  cfg.pdr_algorithm = optional_cstr(pdr);
  cfg.geofence_algorithm = optional_cstr(geofence);
  cfg.correction_algorithm = optional_cstr(correction);
  cfg.source_policy_algorithm = optional_cstr(source_policy);
  cfg.indoor_algorithm = optional_cstr(indoor);
  return create_engine(origin, cfg);
}

ls_engine* ls_engine_create_ex(const ls_geo_point* origin, const ls_extended_engine_config* config) {
  clear_last_error();
  if (config == nullptr) return create_engine(origin, location_sdk::EngineConfig{});
  location_sdk::EngineConfig cfg = make_engine_config(&config->base);
  cfg.outlier_algorithm = optional_cstr(config->outlier);
  cfg.fusion_algorithm = optional_cstr(config->fusion);
  cfg.filter_algorithm = optional_cstr(config->filter);
  cfg.pdr_algorithm = optional_cstr(config->pdr);
  cfg.geofence_algorithm = optional_cstr(config->geofence);
  cfg.correction_algorithm = optional_cstr(config->correction);
  cfg.source_policy_algorithm = optional_cstr(config->source_policy);
  cfg.indoor_algorithm = optional_cstr(config->indoor);

  cfg.correction.east_offset_m = config->correction_east_m;
  cfg.correction.north_offset_m = config->correction_north_m;
  cfg.correction.up_offset_m = config->correction_up_m;
  if (config->correction_accuracy_scale > 0.0 && std::isfinite(config->correction_accuracy_scale)) {
    cfg.correction.accuracy_scale = config->correction_accuracy_scale;
  }
  if (config->source_fallback_after_s > 0.0 && std::isfinite(config->source_fallback_after_s)) {
    cfg.source_policy.fallback_after_s = config->source_fallback_after_s;
  }
  if (config->source_network_trust_scale > 0.0 && std::isfinite(config->source_network_trust_scale)) {
    cfg.source_policy.network_trust_scale = config->source_network_trust_scale;
  }
  if (config->source_network_accuracy_scale > 0.0 &&
      std::isfinite(config->source_network_accuracy_scale)) {
    cfg.source_policy.network_accuracy_scale = config->source_network_accuracy_scale;
  }
  cfg.source_policy.allow_network_sources = config->allow_network_sources >= 0;
  if (config->indoor_reference_pressure_hpa > 0.0 &&
      std::isfinite(config->indoor_reference_pressure_hpa)) {
    cfg.indoor.reference_pressure_hpa = config->indoor_reference_pressure_hpa;
  }
  if (config->indoor_floor_height_m > 0.0 && std::isfinite(config->indoor_floor_height_m)) {
    cfg.indoor.floor_height_m = config->indoor_floor_height_m;
  }
  if (config->indoor_pressure_hysteresis_hpa >= 0.0 &&
      std::isfinite(config->indoor_pressure_hysteresis_hpa)) {
    cfg.indoor.pressure_hysteresis_hpa = config->indoor_pressure_hysteresis_hpa;
  }
  return create_engine(origin, cfg);
}

int ls_engine_set_correction(ls_engine* engine, double east_m, double north_m, double up_m,
                             double accuracy_scale) {
  if (engine == nullptr) return 0;
  location_sdk::CorrectionConfig config;
  config.east_offset_m = east_m;
  config.north_offset_m = north_m;
  config.up_offset_m = up_m;
  config.accuracy_scale = accuracy_scale > 0.0 ? accuracy_scale : 1.0;
  return engine->engine.update_correction_config(config) ? 1 : 0;
}

int ls_engine_set_source_policy(ls_engine* engine, double fallback_after_s,
                                double network_trust_scale, double network_accuracy_scale,
                                int allow_network_sources) {
  if (engine == nullptr) return 0;
  location_sdk::SourcePolicyConfig config;
  if (std::isfinite(fallback_after_s) && fallback_after_s > 0.0) config.fallback_after_s = fallback_after_s;
  if (std::isfinite(network_trust_scale) && network_trust_scale > 0.0) {
    config.network_trust_scale = network_trust_scale;
  }
  if (std::isfinite(network_accuracy_scale) && network_accuracy_scale > 0.0) {
    config.network_accuracy_scale = network_accuracy_scale;
  }
  config.allow_network_sources = allow_network_sources != 0;
  return engine->engine.update_source_policy_config(config) ? 1 : 0;
}

int ls_engine_calibrate_barometer(ls_engine* engine, double reference_pressure_hpa) {
  if (engine == nullptr) return 0;
  return engine->engine.calibrate_barometer(reference_pressure_hpa) ? 1 : 0;
}

int ls_engine_plugin_name(const ls_engine* engine, int category, char* out, int out_size) {
  if (engine == nullptr || out == nullptr || out_size <= 0) return 0;
  location_sdk::AlgorithmCategory parsed{};
  if (!valid_algorithm_category(category, &parsed)) return 0;
  return copy_cstr_n(out, static_cast<std::size_t>(out_size),
                     plugin_name_for(engine->engine.config(), parsed))
             ? 1
             : 0;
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

int ls_engine_ingest_barometer(ls_engine* engine, double timestamp_s, double pressure_hpa,
                               int indoor_hint, ls_indoor_state* out) {
  if (engine == nullptr || out == nullptr) return 0;
  location_sdk::EnvironmentSample sample;
  sample.timestamp_s = timestamp_s;
  sample.pressure_hpa = pressure_hpa;
  sample.has_pressure = true;
  sample.indoor_hint = indoor_hint;
  const location_sdk::IndoorState state = engine->engine.ingest_environment(sample);
  fill_indoor_state(state, out);
  return 1;
}

int ls_engine_ingest_fingerprint(ls_engine* engine, double timestamp_s, const char* fingerprint_key,
                                 ls_indoor_state* out) {
  if (engine == nullptr || out == nullptr || fingerprint_key == nullptr || fingerprint_key[0] == '\0') {
    return 0;
  }
  location_sdk::EnvironmentSample sample;
  sample.timestamp_s = timestamp_s;
  sample.fingerprint_key = fingerprint_key;
  const location_sdk::IndoorState state = engine->engine.ingest_environment(sample);
  fill_indoor_state(state, out);
  return 1;
}

int ls_engine_indoor_state(const ls_engine* engine, ls_indoor_state* out) {
  if (engine == nullptr || out == nullptr) return 0;
  fill_indoor_state(engine->engine.indoor_state(), out);
  return 1;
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
  return ls_attendance_check_in_ex2(office, office_name, radius_m, user_id, position, timestamp_s,
                                    timestamp_text, horizontal_accuracy_m, source, trust,
                                    integrity_flags, 1, 1, address_text, nullptr, out);
}

int ls_attendance_check_in_ex2(const ls_geo_point* office, const char* office_name, double radius_m,
                               const char* user_id, const ls_geo_point* position, double timestamp_s,
                               const char* timestamp_text, double horizontal_accuracy_m, int source,
                               double trust, int integrity_flags, int gnss_wifi_imu_consistent,
                               int server_time_verified, const char* address_text,
                               const char* integrity_algorithm, ls_attendance_result* out) {
  if (office == nullptr || position == nullptr || user_id == nullptr || out == nullptr) return 0;
  if (source < 0 || source > 6) return 0;
  clear_last_error();
  try {
    location_sdk::AttendanceConfig config;
    config.office = location_sdk::GeoPoint{office->latitude_deg, office->longitude_deg, office->altitude_m};
    config.radius_m = radius_m;
    config.office_name = optional_cstr(office_name);
    config.integrity_algorithm = optional_cstr(integrity_algorithm);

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
    punch.gnss_wifi_imu_consistent = gnss_wifi_imu_consistent != 0;
    punch.server_time_verified = server_time_verified != 0;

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
    out->integrity_risk_score = result.integrity_risk_score;
    copy_cstr(out->plain_text, result.plain_text);
    return 1;
  } catch (const std::exception& error) {
    set_last_error(error.what());
    return 0;
  } catch (...) {
    set_last_error("failed to check in");
    return 0;
  }
}

int ls_integrity_evaluate(int integrity_flags, double trust, int gnss_wifi_imu_consistent,
                          int server_time_verified, const char* algorithm_name,
                          ls_integrity_decision* out) {
  return ls_integrity_evaluate_ex(integrity_flags, trust, gnss_wifi_imu_consistent,
                                  server_time_verified, 0.0, 0, algorithm_name, out);
}

int ls_integrity_evaluate_ex(int integrity_flags, double trust, int gnss_wifi_imu_consistent,
                             int server_time_verified, double min_trust, int blocking_flags,
                             const char* algorithm_name, ls_integrity_decision* out) {
  if (out == nullptr) return 0;
  clear_last_error();
  const std::string requested = optional_cstr(algorithm_name);
  try {
    location_sdk::IntegrityConfig config;
    if (std::isfinite(min_trust) && min_trust > 0.0 && min_trust <= 1.0) config.min_trust = min_trust;
    if (blocking_flags > 0) {
      config.blocking_flags = static_cast<std::uint32_t>(blocking_flags) &
                              ((1u << 8) - 1u);
    }
    std::unique_ptr<location_sdk::IntegrityAlgorithm> evaluator =
        location_sdk::AlgorithmRegistry::instance().create_integrity(requested, config);
    if (!evaluator) {
      const std::string resolved = requested.empty()
                                       ? location_sdk::AlgorithmRegistry::instance().default_name(
                                             location_sdk::AlgorithmCategory::kIntegrity)
                                       : requested;
      set_last_error("unknown integrity algorithm: " + resolved);
      return 0;
    }
    location_sdk::IntegritySignals signals;
    signals.flags = static_cast<std::uint32_t>(integrity_flags);
    signals.trust = trust;
    signals.gnss_wifi_imu_consistent = gnss_wifi_imu_consistent != 0;
    signals.server_time_verified = server_time_verified != 0;
    const location_sdk::IntegrityDecision decision = evaluator->evaluate(signals);
    std::memset(out, 0, sizeof(*out));
    out->allowed = decision.allowed ? 1 : 0;
    out->risk_score = decision.risk_score;
    copy_cstr(out->integrity, decision.integrity);
    copy_cstr(out->reason, decision.reason);
    out->observed_flags = static_cast<int>(decision.observed_flags);
    out->blocking_flags = static_cast<int>(decision.blocking_flags);
    return 1;
  } catch (...) {
    set_last_error("failed to evaluate integrity");
    return 0;
  }
}

double ls_rtk_accuracy_scale(int fix_quality) {
  return location_sdk::rtk_accuracy_scale(static_cast<location_sdk::RtkFixQuality>(fix_quality));
}

int ls_source_consistency_check(int has_gnss, double gnss_east_m, double gnss_north_m,
                                double gnss_timestamp_s, int has_network, double network_east_m,
                                double network_north_m, double network_timestamp_s,
                                double max_position_gap_m, double max_time_gap_s,
                                int* out_consistent, double* out_position_gap_m) {
  if (out_consistent == nullptr) return 0;
  location_sdk::ConsistencyInput input;
  input.has_gnss = has_gnss != 0;
  input.gnss_position_m = location_sdk::Vec2{gnss_east_m, gnss_north_m};
  input.gnss_timestamp_s = gnss_timestamp_s;
  input.has_network = has_network != 0;
  input.network_position_m = location_sdk::Vec2{network_east_m, network_north_m};
  input.network_timestamp_s = network_timestamp_s;
  location_sdk::ConsistencyConfig config;
  if (std::isfinite(max_position_gap_m) && max_position_gap_m > 0.0) {
    config.max_position_gap_m = max_position_gap_m;
  }
  if (std::isfinite(max_time_gap_s) && max_time_gap_s > 0.0) config.max_time_gap_s = max_time_gap_s;
  const location_sdk::ConsistencyResult result =
      location_sdk::evaluate_source_consistency(input, config);
  *out_consistent = result.consistent ? 1 : 0;
  if (out_position_gap_m != nullptr) *out_position_gap_m = result.position_gap_m;
  return 1;
}

}  // extern "C"