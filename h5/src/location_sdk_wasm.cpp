// Emscripten/embind wrapper around the stable C API.

#include <emscripten/bind.h>
#include <emscripten/val.h>

#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "location_sdk/attendance.hpp"
#include "location_sdk/c_api.h"

namespace {

struct EstimateJs {
  bool valid = false;
  double timestamp_s = 0.0;
  double east_m = 0.0;
  double north_m = 0.0;
  double accuracy_m = 0.0;
  double latitude_deg = 0.0;
  double longitude_deg = 0.0;
  bool accepted = false;
  bool outlier_rejected = false;
  int outlier_reason = 0;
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
};

EstimateJs convert_estimate(const ls_estimate& est) {
  EstimateJs out;
  out.valid = est.valid != 0;
  out.timestamp_s = est.timestamp_s;
  out.east_m = est.east_m;
  out.north_m = est.north_m;
  out.accuracy_m = est.accuracy_m;
  out.latitude_deg = est.geo.latitude_deg;
  out.longitude_deg = est.geo.longitude_deg;
  out.accepted = est.measurement_accepted != 0;
  out.outlier_rejected = est.outlier_rejected != 0;
  out.outlier_reason = est.outlier_reason;
  out.pdr_only = est.pdr_only != 0;
  out.source = est.source;
  return out;
}

class Engine {
 public:
  Engine(double lat, double lon, double alt)
      : Engine(lat, lon, alt, std::string(), std::string(), std::string(), std::string(), std::string()) {}

  Engine(double lat, double lon, double alt, const std::string& outlier, const std::string& fusion,
         const std::string& filter, const std::string& pdr, const std::string& geofence) {
    const ls_geo_point origin{lat, lon, alt};
    engine_ = ls_engine_create_with_plugin_names(
        &origin, nullptr, outlier.empty() ? nullptr : outlier.c_str(),
        fusion.empty() ? nullptr : fusion.c_str(), filter.empty() ? nullptr : filter.c_str(),
        pdr.empty() ? nullptr : pdr.c_str(), geofence.empty() ? nullptr : geofence.c_str());
  }
  ~Engine() { ls_engine_destroy(engine_); }

  bool valid() const { return engine_ != nullptr; }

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
    return out;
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

  std::vector<EventJs> pollEvents(int max_events) {
    std::vector<EventJs> out;
    if (engine_ == nullptr || max_events <= 0) return out;
    std::vector<ls_geofence_event> buffer(static_cast<std::size_t>(max_events));
    const int n = ls_engine_poll_geofence_events(engine_, buffer.data(), max_events);
    for (int i = 0; i < n; ++i) {
      const auto& ev = buffer[static_cast<std::size_t>(i)];
      EventJs js;
      js.geofence_id.assign(ev.geofence_id, strnlen(ev.geofence_id, sizeof(ev.geofence_id)));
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
    js.name = info.name;
    js.summary = info.description;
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
  return out;
}

std::string attendanceCheckIn(double office_lat, double office_lon, double office_alt,
                              double radius_m, const std::string& office_name,
                              const std::string& user_id, double lat, double lon, double alt,
                              double timestamp_s, const std::string& timestamp_text,
                              double accuracy_m, int source, double trust,
                              const std::string& address_text) {
  location_sdk::AttendanceConfig config;
  config.office.latitude_deg = office_lat;
  config.office.longitude_deg = office_lon;
  config.office.altitude_m = office_alt;
  config.radius_m = radius_m;
  config.office_name = office_name;

  location_sdk::AttendancePunch punch;
  punch.user_id = user_id;
  punch.position.latitude_deg = lat;
  punch.position.longitude_deg = lon;
  punch.position.altitude_m = alt;
  punch.timestamp_s = timestamp_s;
  punch.timestamp_text = timestamp_text;
  punch.horizontal_accuracy_m = accuracy_m;
  punch.source = (source >= 0 && source <= 6)
                     ? static_cast<location_sdk::PositionSource>(source)
                     : location_sdk::PositionSource::kUnknown;
  punch.trust = trust;
  punch.address_text = address_text;

  const location_sdk::AttendanceService service(config);
  return service.check_in(punch).plain_text;
}

}  // namespace

EMSCRIPTEN_BINDINGS(location_sdk) {
  using namespace emscripten;
  value_object<EstimateJs>("Estimate")
      .field("valid", &EstimateJs::valid)
      .field("timestampS", &EstimateJs::timestamp_s)
      .field("eastM", &EstimateJs::east_m)
      .field("northM", &EstimateJs::north_m)
      .field("accuracyM", &EstimateJs::accuracy_m)
      .field("latitudeDeg", &EstimateJs::latitude_deg)
      .field("longitudeDeg", &EstimateJs::longitude_deg)
      .field("accepted", &EstimateJs::accepted)
      .field("outlierRejected", &EstimateJs::outlier_rejected)
      .field("outlierReason", &EstimateJs::outlier_reason)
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
      .field("geofence", &EnginePluginsJs::geofence);
  register_vector<EventJs>("GeofenceEventList");
  register_vector<AlgorithmInfoJs>("AlgorithmInfoList");
  class_<Engine>("Engine")
      .constructor<double, double, double>()
      .constructor<double, double, double, const std::string&, const std::string&,
                   const std::string&, const std::string&, const std::string&>()
      .function("valid", &Engine::valid)
      .function("activePlugins", &Engine::activePlugins)
      .function("addCircleFence", &Engine::addCircleFence)
      .function("addPolygonFence", &Engine::addPolygonFence)
      .function("geofenceState", &Engine::geofenceState)
      .function("ingest", &Engine::ingest)
      .function("pollEvents", &Engine::pollEvents);
  function("sdkVersion", &sdkVersion);
  function("lastError", &lastError);
  function("algorithmCatalog", &algorithmCatalog);
  function("defaultPlugins", &defaultPlugins);
  function("attendanceCheckIn", &attendanceCheckIn);
}