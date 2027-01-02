// Emscripten/embind wrapper around the stable C API.

#include <emscripten/bind.h>
#include <emscripten/val.h>

#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "location_sdk/c_api.h"

namespace {

struct EstimateJs {
  bool valid = false;
  double timestamp_s = 0.0;
  double east_m = 0.0;
  double north_m = 0.0;
  double velocity_east_mps = 0.0;
  double velocity_north_mps = 0.0;
  double accuracy_m = 0.0;
  double latitude_deg = 0.0;
  double longitude_deg = 0.0;
  double altitude_m = 0.0;
  double nis = 0.0;
  bool accepted = false;
  bool outlier_rejected = false;
  int outlier_reason = 0;
  bool kalman_gated = false;
  bool pdr_only = false;
  int source = 0;
};

struct EventJs {
  std::string geofence_id;
  int type = 0;
  double timestamp_ms = 0.0;
  double east_m = 0.0;
  double north_m = 0.0;
  double signed_distance_m = 0.0;
  double inside_probability = 0.0;
  double inside_duration_ms = 0.0;
};

struct AlgorithmInfoJs {
  int category = 0;
  std::string name;
  std::string summary;
  bool is_default = false;
};

struct EnginePluginsJs {
  std::string outlier;
  std::string fusion;
  std::string filter;
  std::string pdr;
  std::string geofence;
  std::string correction;
  std::string sourcePolicy;
  std::string indoor;
};

struct IndoorStateJs {
  bool valid = false;
  bool floorKnown = false;
  int floor = 0;
  std::string floorId;
  bool indoor = false;
  double indoorConfidence = 0.0;
  double relativeAltitudeM = 0.0;
  double pressureHpa = 0.0;
  std::string source;
};

struct IntegrityDecisionJs {
  bool allowed = false;
  double riskScore = 0.0;
  std::string integrity;
  std::string reason;
  int observedFlags = 0;
  int blockingFlags = 0;
};

struct AttendanceResultJs {
  bool success = false;
  std::string status;
  std::string reason;
  std::string user_id;
  std::string timestamp;
  std::string address;
  std::string office_name;
  double distance_m = 0.0;
  double radius_m = 0.0;
  double accuracy_m = 0.0;
  double latitude_deg = 0.0;
  double longitude_deg = 0.0;
  double altitude_m = 0.0;
  std::string integrity;
  std::string plain_text;
  double integrity_risk_score = 0.0;
};

std::string fixed_string(const char* data, std::size_t capacity) {
  std::size_t length = 0;
  while (length < capacity && data[length] != '\0') ++length;
  return std::string(data, length);
}

EstimateJs convert_estimate(const ls_estimate& est) {
  EstimateJs out;
  out.valid = est.valid != 0;
  out.timestamp_s = est.timestamp_s;
  out.east_m = est.east_m;
  out.north_m = est.north_m;
  out.velocity_east_mps = est.velocity_east_mps;
  out.velocity_north_mps = est.velocity_north_mps;
  out.accuracy_m = est.accuracy_m;
  out.latitude_deg = est.geo.latitude_deg;
  out.longitude_deg = est.geo.longitude_deg;
  out.altitude_m = est.geo.altitude_m;
  out.nis = est.nis;
  out.accepted = est.measurement_accepted != 0;
  out.outlier_rejected = est.outlier_rejected != 0;
  out.outlier_reason = est.outlier_reason;
  out.kalman_gated = est.kalman_gated != 0;
  out.pdr_only = est.pdr_only != 0;
  out.source = est.source;
  return out;
}

IndoorStateJs convert_indoor_state(const ls_indoor_state& state) {
  IndoorStateJs out;
  out.valid = state.valid != 0;
  out.floorKnown = state.floor_known != 0;
  out.floor = state.floor;
  out.floorId = fixed_string(state.floor_id, sizeof(state.floor_id));
  out.indoor = state.indoor != 0;
  out.indoorConfidence = state.indoor_confidence;
  out.relativeAltitudeM = state.relative_altitude_m;
  out.pressureHpa = state.pressure_hpa;
  out.source = fixed_string(state.source, sizeof(state.source));
  return out;
}

class Engine {
 public:
  Engine(double lat, double lon, double alt)
      : Engine(lat, lon, alt, false, 0.0, 0.0, std::string(), std::string(), std::string(), std::string(),
               std::string()) {}

  Engine(double lat, double lon, double alt, const std::string& outlier, const std::string& fusion,
         const std::string& filter, const std::string& pdr, const std::string& geofence)
      : Engine(lat, lon, alt, false, 0.0, 0.0, outlier, fusion, filter, pdr, geofence) {}

  Engine(double lat, double lon, double alt, bool enable_pdr, double fusion_window_s,
         double gnss_gap_pdr_after_s, const std::string& outlier, const std::string& fusion,
         const std::string& filter, const std::string& pdr, const std::string& geofence) {
    const ls_geo_point origin{lat, lon, alt};
    ls_engine_config config{};
    config.enable_pdr = enable_pdr ? 1 : 0;
    config.fusion_window_s = fusion_window_s;
    config.gnss_gap_pdr_after_s = gnss_gap_pdr_after_s;
    engine_ = ls_engine_create_with_plugin_names(
        &origin, &config, outlier.empty() ? nullptr : outlier.c_str(),
        fusion.empty() ? nullptr : fusion.c_str(), filter.empty() ? nullptr : filter.c_str(),
        pdr.empty() ? nullptr : pdr.c_str(), geofence.empty() ? nullptr : geofence.c_str());
  }

  Engine(double lat, double lon, double alt, bool enable_pdr, double fusion_window_s,
         double gnss_gap_pdr_after_s, const std::string& outlier, const std::string& fusion,
         const std::string& filter, const std::string& pdr, const std::string& geofence,
         const std::string& correction, const std::string& source_policy, const std::string& indoor,
         double correction_east_m, double correction_north_m, double correction_accuracy_scale,
         double source_fallback_after_s, double source_network_trust_scale,
         double source_network_accuracy_scale, bool allow_network_sources,
         double indoor_reference_pressure_hpa, double indoor_floor_height_m,
         double indoor_pressure_hysteresis_hpa) {
    const ls_geo_point origin{lat, lon, alt};
    ls_extended_engine_config config{};
    config.base.enable_pdr = enable_pdr ? 1 : 0;
    config.base.fusion_window_s = fusion_window_s;
    config.base.gnss_gap_pdr_after_s = gnss_gap_pdr_after_s;
    config.outlier = outlier.empty() ? nullptr : outlier.c_str();
    config.fusion = fusion.empty() ? nullptr : fusion.c_str();
    config.filter = filter.empty() ? nullptr : filter.c_str();
    config.pdr = pdr.empty() ? nullptr : pdr.c_str();
    config.geofence = geofence.empty() ? nullptr : geofence.c_str();
    config.correction = correction.empty() ? nullptr : correction.c_str();
    config.source_policy = source_policy.empty() ? nullptr : source_policy.c_str();
    config.indoor = indoor.empty() ? nullptr : indoor.c_str();
    config.correction_east_m = correction_east_m;
    config.correction_north_m = correction_north_m;
    config.correction_accuracy_scale = correction_accuracy_scale;
    config.source_fallback_after_s = source_fallback_after_s;
    config.source_network_trust_scale = source_network_trust_scale;
    config.source_network_accuracy_scale = source_network_accuracy_scale;
    config.allow_network_sources = allow_network_sources ? 1 : 0;
    config.indoor_reference_pressure_hpa = indoor_reference_pressure_hpa;
    config.indoor_floor_height_m = indoor_floor_height_m;
    config.indoor_pressure_hysteresis_hpa = indoor_pressure_hysteresis_hpa;
    engine_ = ls_engine_create_ex(&origin, &config);
  }
  ~Engine() { ls_engine_destroy(engine_); }

  bool valid() const { return engine_ != nullptr; }

  void reset() {
    if (engine_ != nullptr) ls_engine_reset(engine_);
  }

  EnginePluginsJs activePlugins() const {
    EnginePluginsJs out;
    if (engine_ == nullptr) return out;
    auto read_name = [this](int category) {
      char buffer[64] = {0};
      if (!ls_engine_plugin_name(engine_, category, buffer, static_cast<int>(sizeof(buffer)))) {
        return std::string();
      }
      return std::string(buffer);
    };
    out.outlier = read_name(LS_ALGORITHM_OUTLIER);
    out.fusion = read_name(LS_ALGORITHM_FUSION);
    out.filter = read_name(LS_ALGORITHM_FILTER);
    out.pdr = read_name(LS_ALGORITHM_PDR);
    out.geofence = read_name(LS_ALGORITHM_GEOFENCE);
    out.correction = read_name(LS_ALGORITHM_CORRECTION);
    out.sourcePolicy = read_name(LS_ALGORITHM_SOURCE_POLICY);
    out.indoor = read_name(LS_ALGORITHM_INDOOR);
    return out;
  }

  bool setCorrection(double east_m, double north_m, double up_m, double accuracy_scale) {
    return engine_ != nullptr &&
           ls_engine_set_correction(engine_, east_m, north_m, up_m, accuracy_scale) == 1;
  }

  bool setSourcePolicy(double fallback_after_s, double network_trust_scale,
                       double network_accuracy_scale, bool allow_network_sources) {
    return engine_ != nullptr &&
           ls_engine_set_source_policy(engine_, fallback_after_s, network_trust_scale,
                                       network_accuracy_scale, allow_network_sources ? 1 : 0) == 1;
  }

  bool calibrateBarometer(double reference_pressure_hpa) {
    return engine_ != nullptr && ls_engine_calibrate_barometer(engine_, reference_pressure_hpa) == 1;
  }

  IndoorStateJs ingestBarometer(double timestamp_s, double pressure_hpa, int indoor_hint) {
    ls_indoor_state state;
    std::memset(&state, 0, sizeof(state));
    if (engine_ != nullptr) {
      ls_engine_ingest_barometer(engine_, timestamp_s, pressure_hpa, indoor_hint, &state);
    }
    return convert_indoor_state(state);
  }

  IndoorStateJs ingestFingerprint(double timestamp_s, const std::string& fingerprint_key) {
    ls_indoor_state state;
    std::memset(&state, 0, sizeof(state));
    if (engine_ != nullptr) {
      ls_engine_ingest_fingerprint(engine_, timestamp_s,
                                   fingerprint_key.empty() ? nullptr : fingerprint_key.c_str(), &state);
    }
    return convert_indoor_state(state);
  }

  IndoorStateJs indoorState() const {
    ls_indoor_state state;
    std::memset(&state, 0, sizeof(state));
    if (engine_ != nullptr) ls_engine_indoor_state(engine_, &state);
    return convert_indoor_state(state);
  }

  bool addCircleFence(const std::string& id, double cx, double cy, double radius, double min_dwell_ms,
                      double exit_grace_ms, double enter_margin_m, double exit_margin_m) {
    if (engine_ == nullptr) return false;
    return ls_engine_add_circle_geofence(engine_, id.c_str(), ls_vec2{cx, cy}, radius,
                                         static_cast<int64_t>(min_dwell_ms),
                                         static_cast<int64_t>(exit_grace_ms), enter_margin_m,
                                         exit_margin_m) == 1;
  }

  bool addPolygonFence(const std::string& id, const emscripten::val& xy_val, double min_dwell_ms,
                       double exit_grace_ms, double enter_margin_m, double exit_margin_m) {
    if (engine_ == nullptr) return false;
    std::vector<double> xy;
    try {
      xy = emscripten::convertJSArrayToNumberVector<double>(xy_val);
    } catch (...) {
      return false;
    }
    if (xy.size() < 6 || xy.size() % 2 != 0) return false;
    std::vector<ls_vec2> vertices;
    for (std::size_t i = 0; i < xy.size(); i += 2) vertices.push_back(ls_vec2{xy[i], xy[i + 1]});
    return ls_engine_add_polygon_geofence(engine_, id.c_str(), vertices.data(),
                                          static_cast<int>(vertices.size()),
                                          static_cast<int64_t>(min_dwell_ms),
                                          static_cast<int64_t>(exit_grace_ms), enter_margin_m,
                                          exit_margin_m) == 1;
  }

  bool removeFence(const std::string& id) {
    if (engine_ == nullptr) return false;
    return ls_engine_remove_geofence(engine_, id.c_str()) == 1;
  }

  int geofenceState(const std::string& id) const {
    return engine_ == nullptr ? LS_GEOFENCE_STATE_NOT_FOUND : ls_engine_geofence_state(engine_, id.c_str());
  }

  EstimateJs ingest(double timestamp_s, double lat, double lon, double alt, double accuracy_m, int source,
                    double trust) {
    ls_estimate est;
    std::memset(&est, 0, sizeof(est));
    if (engine_ != nullptr) {
      ls_engine_ingest(engine_, timestamp_s, lat, lon, alt, accuracy_m, source, trust, &est);
    }
    return convert_estimate(est);
  }

  EstimateJs ingestNmea(const std::string& line, double timestamp_s) {
    ls_estimate est;
    std::memset(&est, 0, sizeof(est));
    if (engine_ != nullptr) {
      ls_engine_ingest_nmea(engine_, line.c_str(), timestamp_s, &est);
    }
    return convert_estimate(est);
  }

  EstimateJs ingestImu(double timestamp_s, double ax, double ay, double az, double gx, double gy,
                       double gz) {
    ls_estimate est;
    std::memset(&est, 0, sizeof(est));
    if (engine_ != nullptr) {
      ls_engine_ingest_imu(engine_, timestamp_s, ax, ay, az, gx, gy, gz, &est);
    }
    return convert_estimate(est);
  }

  std::vector<EventJs> pollEvents(int max_events) {
    std::vector<EventJs> out;
    if (engine_ == nullptr || max_events <= 0) return out;
    std::vector<ls_geofence_event> buffer(static_cast<std::size_t>(max_events));
    const int n = ls_engine_poll_geofence_events(engine_, buffer.data(), max_events);
    for (int i = 0; i < n; ++i) {
      const auto& ev = buffer[static_cast<std::size_t>(i)];
      EventJs js;
      js.geofence_id = fixed_string(ev.geofence_id, sizeof(ev.geofence_id));
      js.type = ev.type;
      js.timestamp_ms = static_cast<double>(ev.timestamp_ms);
      js.east_m = ev.east_m;
      js.north_m = ev.north_m;
      js.signed_distance_m = ev.signed_distance_m;
      js.inside_probability = ev.inside_probability;
      js.inside_duration_ms = static_cast<double>(ev.inside_duration_ms);
      out.push_back(js);
    }
    return out;
  }

 private:
  ls_engine* engine_ = nullptr;
};

std::string sdkVersion() { return ls_version(); }

std::string lastError() { return ls_last_error(); }

std::vector<AlgorithmInfoJs> algorithmCatalog() {
  std::vector<AlgorithmInfoJs> out;
  const int count = ls_algorithm_count();
  if (count <= 0) return out;
  std::vector<ls_algorithm_info> infos(static_cast<std::size_t>(count));
  const int written = ls_algorithm_list(infos.data(), count);
  out.reserve(static_cast<std::size_t>(written));
  for (int i = 0; i < written; ++i) {
    const ls_algorithm_info& info = infos[static_cast<std::size_t>(i)];
    AlgorithmInfoJs js;
    js.category = info.category;
    js.name = fixed_string(info.name, sizeof(info.name));
    js.summary = fixed_string(info.description, sizeof(info.description));
    js.is_default = info.is_default != 0;
    out.push_back(std::move(js));
  }
  return out;
}

EnginePluginsJs defaultPlugins() {
  EnginePluginsJs out;
  auto read_default = [](int category) {
    const char* name = ls_algorithm_default_name(category);
    return name == nullptr ? std::string() : std::string(name);
  };
  out.outlier = read_default(LS_ALGORITHM_OUTLIER);
  out.fusion = read_default(LS_ALGORITHM_FUSION);
  out.filter = read_default(LS_ALGORITHM_FILTER);
  out.pdr = read_default(LS_ALGORITHM_PDR);
  out.geofence = read_default(LS_ALGORITHM_GEOFENCE);
  out.correction = read_default(LS_ALGORITHM_CORRECTION);
  out.sourcePolicy = read_default(LS_ALGORITHM_SOURCE_POLICY);
  out.indoor = read_default(LS_ALGORITHM_INDOOR);
  return out;
}

IntegrityDecisionJs integrityEvaluate(int integrity_flags, double trust, bool gnss_wifi_imu_consistent,
                                      bool server_time_verified, double min_trust, int blocking_flags,
                                      const std::string& algorithm_name) {
  IntegrityDecisionJs out;
  ls_integrity_decision raw;
  std::memset(&raw, 0, sizeof(raw));
  if (!ls_integrity_evaluate_ex(integrity_flags, trust, gnss_wifi_imu_consistent ? 1 : 0,
                                server_time_verified ? 1 : 0, min_trust, blocking_flags,
                                algorithm_name.empty() ? nullptr : algorithm_name.c_str(), &raw)) {
    return out;
  }
  out.allowed = raw.allowed != 0;
  out.riskScore = raw.risk_score;
  out.integrity = fixed_string(raw.integrity, sizeof(raw.integrity));
  out.reason = fixed_string(raw.reason, sizeof(raw.reason));
  out.observedFlags = raw.observed_flags;
  out.blockingFlags = raw.blocking_flags;
  return out;
}

AttendanceResultJs attendanceCheckInResultEx(
    double office_lat, double office_lon, double office_alt, double radius_m,
    const std::string& office_name, const std::string& user_id, double lat, double lon, double alt,
    double timestamp_s, const std::string& timestamp_text, double accuracy_m, int source,
    double trust, int integrity_flags, bool gnss_wifi_imu_consistent, bool server_time_verified,
    const std::string& address_text, const std::string& integrity_algorithm) {
  AttendanceResultJs out;
  ls_geo_point office{office_lat, office_lon, office_alt};
  ls_geo_point position{lat, lon, alt};
  ls_attendance_result raw;
  std::memset(&raw, 0, sizeof(raw));
  if (!ls_attendance_check_in_ex2(
          &office, office_name.c_str(), radius_m, user_id.c_str(), &position, timestamp_s,
          timestamp_text.c_str(), accuracy_m, source, trust, integrity_flags,
          gnss_wifi_imu_consistent ? 1 : 0, server_time_verified ? 1 : 0,
          address_text.empty() ? nullptr : address_text.c_str(),
          integrity_algorithm.empty() ? nullptr : integrity_algorithm.c_str(), &raw)) {
    return out;
  }
  out.success = raw.success != 0;
  out.status = fixed_string(raw.status, sizeof(raw.status));
  out.reason = fixed_string(raw.reason, sizeof(raw.reason));
  out.user_id = fixed_string(raw.user_id, sizeof(raw.user_id));
  out.timestamp = fixed_string(raw.timestamp, sizeof(raw.timestamp));
  out.address = fixed_string(raw.address, sizeof(raw.address));
  out.office_name = fixed_string(raw.office_name, sizeof(raw.office_name));
  out.distance_m = raw.distance_m;
  out.radius_m = raw.radius_m;
  out.accuracy_m = raw.accuracy_m;
  out.latitude_deg = raw.latitude_deg;
  out.longitude_deg = raw.longitude_deg;
  out.altitude_m = raw.altitude_m;
  out.integrity = fixed_string(raw.integrity, sizeof(raw.integrity));
  out.plain_text = fixed_string(raw.plain_text, sizeof(raw.plain_text));
  out.integrity_risk_score = raw.integrity_risk_score;
  return out;
}

AttendanceResultJs attendanceCheckInResult(double office_lat, double office_lon, double office_alt,
                                           double radius_m, const std::string& office_name,
                                           const std::string& user_id, double lat, double lon, double alt,
                                           double timestamp_s, const std::string& timestamp_text,
                                           double accuracy_m, int source, double trust,
                                           int integrity_flags, const std::string& address_text) {
  return attendanceCheckInResultEx(office_lat, office_lon, office_alt, radius_m, office_name, user_id,
                                   lat, lon, alt, timestamp_s, timestamp_text, accuracy_m, source,
                                   trust, integrity_flags, true, true, address_text, "");
}

std::string attendanceCheckIn(double office_lat, double office_lon, double office_alt,
                              double radius_m, const std::string& office_name,
                              const std::string& user_id, double lat, double lon, double alt,
                              double timestamp_s, const std::string& timestamp_text,
                              double accuracy_m, int source, double trust,
                              const std::string& address_text) {
  return attendanceCheckInResult(office_lat, office_lon, office_alt, radius_m, office_name, user_id,
                                 lat, lon, alt, timestamp_s, timestamp_text, accuracy_m, source,
                                 trust, LS_INTEGRITY_OK, address_text)
      .plain_text;
}

}  // namespace

EMSCRIPTEN_BINDINGS(location_sdk) {
  using namespace emscripten;
  value_object<EstimateJs>("Estimate")
      .field("valid", &EstimateJs::valid)
      .field("timestampS", &EstimateJs::timestamp_s)
      .field("eastM", &EstimateJs::east_m)
      .field("northM", &EstimateJs::north_m)
      .field("velocityEastMps", &EstimateJs::velocity_east_mps)
      .field("velocityNorthMps", &EstimateJs::velocity_north_mps)
      .field("accuracyM", &EstimateJs::accuracy_m)
      .field("latitudeDeg", &EstimateJs::latitude_deg)
      .field("longitudeDeg", &EstimateJs::longitude_deg)
      .field("altitudeM", &EstimateJs::altitude_m)
      .field("nis", &EstimateJs::nis)
      .field("accepted", &EstimateJs::accepted)
      .field("outlierRejected", &EstimateJs::outlier_rejected)
      .field("outlierReason", &EstimateJs::outlier_reason)
      .field("kalmanGated", &EstimateJs::kalman_gated)
      .field("pdrOnly", &EstimateJs::pdr_only)
      .field("source", &EstimateJs::source);
  value_object<EventJs>("GeofenceEvent")
      .field("geofenceId", &EventJs::geofence_id)
      .field("type", &EventJs::type)
      .field("timestampMs", &EventJs::timestamp_ms)
      .field("eastM", &EventJs::east_m)
      .field("northM", &EventJs::north_m)
      .field("signedDistanceM", &EventJs::signed_distance_m)
      .field("insideProbability", &EventJs::inside_probability)
      .field("insideDurationMs", &EventJs::inside_duration_ms);
  value_object<AlgorithmInfoJs>("AlgorithmInfo")
      .field("category", &AlgorithmInfoJs::category)
      .field("name", &AlgorithmInfoJs::name)
      .field("summary", &AlgorithmInfoJs::summary)
      .field("isDefault", &AlgorithmInfoJs::is_default);
  value_object<EnginePluginsJs>("EnginePlugins")
      .field("outlier", &EnginePluginsJs::outlier)
      .field("fusion", &EnginePluginsJs::fusion)
      .field("filter", &EnginePluginsJs::filter)
      .field("pdr", &EnginePluginsJs::pdr)
      .field("geofence", &EnginePluginsJs::geofence)
      .field("correction", &EnginePluginsJs::correction)
      .field("sourcePolicy", &EnginePluginsJs::sourcePolicy)
      .field("indoor", &EnginePluginsJs::indoor);
  value_object<IndoorStateJs>("IndoorState")
      .field("valid", &IndoorStateJs::valid)
      .field("floorKnown", &IndoorStateJs::floorKnown)
      .field("floor", &IndoorStateJs::floor)
      .field("floorId", &IndoorStateJs::floorId)
      .field("indoor", &IndoorStateJs::indoor)
      .field("indoorConfidence", &IndoorStateJs::indoorConfidence)
      .field("relativeAltitudeM", &IndoorStateJs::relativeAltitudeM)
      .field("pressureHpa", &IndoorStateJs::pressureHpa)
      .field("source", &IndoorStateJs::source);
  value_object<IntegrityDecisionJs>("IntegrityDecision")
      .field("allowed", &IntegrityDecisionJs::allowed)
      .field("riskScore", &IntegrityDecisionJs::riskScore)
      .field("integrity", &IntegrityDecisionJs::integrity)
      .field("reason", &IntegrityDecisionJs::reason)
      .field("observedFlags", &IntegrityDecisionJs::observedFlags)
      .field("blockingFlags", &IntegrityDecisionJs::blockingFlags);
  value_object<AttendanceResultJs>("AttendanceResult")
      .field("success", &AttendanceResultJs::success)
      .field("status", &AttendanceResultJs::status)
      .field("reason", &AttendanceResultJs::reason)
      .field("userId", &AttendanceResultJs::user_id)
      .field("timestamp", &AttendanceResultJs::timestamp)
      .field("address", &AttendanceResultJs::address)
      .field("officeName", &AttendanceResultJs::office_name)
      .field("distanceM", &AttendanceResultJs::distance_m)
      .field("radiusM", &AttendanceResultJs::radius_m)
      .field("accuracyM", &AttendanceResultJs::accuracy_m)
      .field("latitudeDeg", &AttendanceResultJs::latitude_deg)
      .field("longitudeDeg", &AttendanceResultJs::longitude_deg)
      .field("altitudeM", &AttendanceResultJs::altitude_m)
      .field("integrity", &AttendanceResultJs::integrity)
      .field("plainText", &AttendanceResultJs::plain_text)
      .field("integrityRiskScore", &AttendanceResultJs::integrity_risk_score);
  register_vector<EventJs>("GeofenceEventList");
  register_vector<AlgorithmInfoJs>("AlgorithmInfoList");
  class_<Engine>("Engine")
      .constructor<double, double, double>()
      .constructor<double, double, double, const std::string&, const std::string&,
                   const std::string&, const std::string&, const std::string&>()
      .constructor<double, double, double, bool, double, double, const std::string&,
                   const std::string&, const std::string&, const std::string&,
                   const std::string&>()
      .constructor<double, double, double, bool, double, double, const std::string&,
                   const std::string&, const std::string&, const std::string&, const std::string&,
                   const std::string&, const std::string&, const std::string&, double, double,
                   double, double, double, double, bool, double, double, double>()
      .function("valid", &Engine::valid)
      .function("reset", &Engine::reset)
      .function("activePlugins", &Engine::activePlugins)
      .function("setCorrection", &Engine::setCorrection)
      .function("setSourcePolicy", &Engine::setSourcePolicy)
      .function("calibrateBarometer", &Engine::calibrateBarometer)
      .function("ingestBarometer", &Engine::ingestBarometer)
      .function("ingestFingerprint", &Engine::ingestFingerprint)
      .function("indoorState", &Engine::indoorState)
      .function("addCircleFence", &Engine::addCircleFence)
      .function("addPolygonFence", &Engine::addPolygonFence)
      .function("removeFence", &Engine::removeFence)
      .function("geofenceState", &Engine::geofenceState)
      .function("ingest", &Engine::ingest)
      .function("ingestNmea", &Engine::ingestNmea)
      .function("ingestImu", &Engine::ingestImu)
      .function("pollEvents", &Engine::pollEvents);
  function("sdkVersion", &sdkVersion);
  function("lastError", &lastError);
  function("algorithmCatalog", &algorithmCatalog);
  function("defaultPlugins", &defaultPlugins);
  function("integrityEvaluate", &integrityEvaluate);
  function("attendanceCheckIn", &attendanceCheckIn);
  function("attendanceCheckInResult", &attendanceCheckInResult);
  function("attendanceCheckInResultEx", &attendanceCheckInResultEx);
}
