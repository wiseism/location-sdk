#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include "location_sdk/algorithm_registry.hpp"
#include "location_sdk/location_engine.hpp"
#include "test_framework.hpp"

namespace {
using namespace location_sdk;

PositionMeasurement gnss_at(const GeoPoint& origin, double t, double east_m, double north_m,
                            double acc = 5.0, PositionSource source = PositionSource::kGnss) {
  const GeoPoint geo = local_to_geodetic(LocalPoint{east_m, north_m, 0.0}, origin);
  PositionMeasurement m;
  m.timestamp_s = t;
  m.geo = geo;
  m.horizontal_accuracy_m = acc;
  m.source = source;
  return m;
}

bool has_descriptor(const std::vector<AlgorithmDescriptor>& all, AlgorithmCategory category,
                    const std::string& name, bool is_default) {
  for (const auto& descriptor : all) {
    if (descriptor.category == category && descriptor.name == name &&
        descriptor.is_default == is_default) {
      return true;
    }
  }
  return false;
}

class AcceptAllOutlier : public OutlierAlgorithm {
 public:
  const char* name() const noexcept override { return "test_accept_all"; }
  void reset() noexcept override {
    has_reference_ = false;
    last_ = TimedLocalPoint{};
    checks = 0;
  }
  OutlierDecision check(const TimedLocalPoint& sample, double /*predicted_sigma_m*/) override {
    ++checks;
    last_ = sample;
    has_reference_ = true;
    return OutlierDecision{};
  }
  bool has_reference() const noexcept override { return has_reference_; }
  const TimedLocalPoint& last_accepted() const noexcept override { return last_; }

  int checks = 0;

 private:
  bool has_reference_ = false;
  TimedLocalPoint last_{};
};

}  // namespace

TEST_CASE(algorithm_registry_lists_builtin_plugins) {
  AlgorithmRegistry& registry = AlgorithmRegistry::instance();
  const std::vector<AlgorithmDescriptor> all = registry.list_all();
  CHECK_GE(all.size(), static_cast<std::size_t>(10));

  CHECK(has_descriptor(all, AlgorithmCategory::kOutlier, "hampel_speed_gate", true));
  CHECK(has_descriptor(all, AlgorithmCategory::kOutlier, "speed_gate", false));
  CHECK(has_descriptor(all, AlgorithmCategory::kFusion, "weighted_irls", true));
  CHECK(has_descriptor(all, AlgorithmCategory::kFusion, "weighted_mean", false));
  CHECK(has_descriptor(all, AlgorithmCategory::kFilter, "kalman_cv", true));
  CHECK(has_descriptor(all, AlgorithmCategory::kFilter, "kalman_cv_fixed_q", false));
  CHECK(has_descriptor(all, AlgorithmCategory::kPdr, "weinberg_pdr", true));
  CHECK(has_descriptor(all, AlgorithmCategory::kPdr, "fixed_stride_pdr", false));
  CHECK(has_descriptor(all, AlgorithmCategory::kGeofence, "hysteresis_sdf", true));
  CHECK(has_descriptor(all, AlgorithmCategory::kGeofence, "instant_geofence", false));

  CHECK_EQ(registry.default_name(AlgorithmCategory::kOutlier), std::string("hampel_speed_gate"));
  CHECK_EQ(registry.default_name(AlgorithmCategory::kFusion), std::string("weighted_irls"));
  CHECK_EQ(registry.default_name(AlgorithmCategory::kFilter), std::string("kalman_cv"));
  CHECK_EQ(registry.default_name(AlgorithmCategory::kPdr), std::string("weinberg_pdr"));
  CHECK_EQ(registry.default_name(AlgorithmCategory::kGeofence), std::string("hysteresis_sdf"));
  CHECK(registry.has(AlgorithmCategory::kFilter, "kalman_cv_fixed_q"));
  CHECK(!registry.has(AlgorithmCategory::kFilter, "does_not_exist"));
}

TEST_CASE(engine_supports_pluggable_builtin_algorithms) {
  const GeoPoint origin{31.8206, 117.2272, 30.0};
  EngineConfig cfg;
  cfg.outlier_algorithm = "speed_gate";
  cfg.fusion_algorithm = "weighted_mean";
  cfg.filter_algorithm = "kalman_cv_fixed_q";
  cfg.pdr_algorithm = "fixed_stride_pdr";
  cfg.geofence_algorithm = "instant_geofence";

  LocationEngine engine(origin, cfg);
  CHECK_EQ(std::string(engine.outlier_detector().name()), std::string("speed_gate"));
  CHECK_EQ(std::string(engine.fusion_algorithm().name()), std::string("weighted_mean"));
  CHECK_EQ(std::string(engine.filter().name()), std::string("kalman_cv_fixed_q"));
  CHECK_EQ(std::string(engine.pdr().name()), std::string("fixed_stride_pdr"));
  CHECK_EQ(engine.config().geofence_algorithm, std::string("instant_geofence"));
  CHECK_EQ(std::string(engine.outlier_detector().category() == AlgorithmCategory::kOutlier ? "outlier" : ""),
           std::string("outlier"));

  CHECK(engine.add_geofence("office", Geofence::circle(Vec2{0.0, 0.0}, 20.0), GeofenceConfig{}));
  // 10 m inside the fence with a very coarse 100 m accuracy: the default
  // hysteresis policy would wait for confidence, while instant_geofence enters
  // immediately based on the exact boundary.
  const LocationEstimate est = engine.ingest(gnss_at(origin, 0.0, 10.0, 0.0, 100.0));
  CHECK(est.measurement_accepted);
  CHECK(engine.geofence_state("office") == GeofenceState::kInside);

  // Empty names resolve to category defaults.
  EngineConfig empty_names;
  empty_names.outlier_algorithm.clear();
  empty_names.fusion_algorithm.clear();
  empty_names.filter_algorithm.clear();
  empty_names.pdr_algorithm.clear();
  empty_names.geofence_algorithm.clear();
  LocationEngine defaulted(origin, empty_names);
  CHECK_EQ(defaulted.config().outlier_algorithm, std::string("hampel_speed_gate"));
  CHECK_EQ(defaulted.config().fusion_algorithm, std::string("weighted_irls"));
  CHECK_EQ(defaulted.config().filter_algorithm, std::string("kalman_cv"));
  CHECK_EQ(defaulted.config().pdr_algorithm, std::string("weinberg_pdr"));
  CHECK_EQ(defaulted.config().geofence_algorithm, std::string("hysteresis_sdf"));
}

TEST_CASE(engine_uses_custom_registered_outlier_plugin) {
  AlgorithmRegistry::instance().register_outlier(
      "test_accept_all", "accepts every sample (test plugin)",
      [](const OutlierConfig&) { return std::make_unique<AcceptAllOutlier>(); });

  const GeoPoint origin{31.8206, 117.2272, 30.0};
  EngineConfig cfg;
  cfg.outlier_algorithm = "test_accept_all";
  LocationEngine engine(origin, cfg);
  CHECK_EQ(std::string(engine.outlier_detector().name()), std::string("test_accept_all"));
  CHECK(engine.ingest(gnss_at(origin, 0.0, 0.0, 0.0)).measurement_accepted);

  // The custom outlier gate lets the 1000 m jump through to the motion filter,
  // whereas the default Hampel/speed gate rejects it before fusion.
  const LocationEstimate jump = engine.ingest(gnss_at(origin, 1.0, 1000.0, 0.0));
  CHECK(!jump.outlier_rejected);
  CHECK(jump.outlier_reason == OutlierReason::kNone);
  CHECK(!jump.measurement_accepted);
  CHECK(jump.kalman_gated);

  LocationEngine defaults(origin);
  CHECK(defaults.ingest(gnss_at(origin, 0.0, 0.0, 0.0)).measurement_accepted);
  const LocationEstimate default_jump = defaults.ingest(gnss_at(origin, 1.0, 1000.0, 0.0));
  CHECK(default_jump.outlier_rejected);
  CHECK(!default_jump.measurement_accepted);
}

TEST_CASE(engine_rejects_unknown_plugin_names) {
  const GeoPoint origin{31.8206, 117.2272, 30.0};
  EngineConfig cfg;
  cfg.filter_algorithm = "does_not_exist";
  bool threw = false;
  try {
    LocationEngine engine(origin, cfg);
    (void)engine;
  } catch (const std::invalid_argument& error) {
    threw = true;
    CHECK(std::string(error.what()).find("does_not_exist") != std::string::npos);
  }
  CHECK(threw);

  EngineConfig geofence_cfg;
  geofence_cfg.geofence_algorithm = "bad_geofence";
  bool geofence_threw = false;
  try {
    LocationEngine engine(origin, geofence_cfg);
    (void)engine;
  } catch (const std::invalid_argument& error) {
    geofence_threw = true;
    CHECK(std::string(error.what()).find("bad_geofence") != std::string::npos);
  }
  CHECK(geofence_threw);
}
