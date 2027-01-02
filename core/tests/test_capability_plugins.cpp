#include <cmath>
#include <cstring>
#include <memory>
#include <string>

#include "location_sdk/algorithm_registry.hpp"
#include "location_sdk/attendance.hpp"
#include "location_sdk/c_api.h"
#include "location_sdk/cloud.hpp"
#include "location_sdk/location_client.hpp"
#include "location_sdk/location_engine.hpp"
#include "test_framework.hpp"

namespace {
using namespace location_sdk;

PositionMeasurement measurement_at(const GeoPoint& origin, double t, double east_m, double north_m,
                                   double accuracy_m = 5.0,
                                   PositionSource source = PositionSource::kGnss) {
  const GeoPoint geo = local_to_geodetic(LocalPoint{east_m, north_m, 0.0}, origin);
  PositionMeasurement measurement;
  measurement.timestamp_s = t;
  measurement.geo = geo;
  measurement.horizontal_accuracy_m = accuracy_m;
  measurement.source = source;
  measurement.trust = 1.0;
  return measurement;
}

double pressure_for_relative_altitude(double reference_pressure_hpa, double altitude_m) {
  return reference_pressure_hpa * std::pow(1.0 - altitude_m / 44330.0, 5.255);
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

AttendanceConfig make_attendance_config() {
  AttendanceConfig config;
  config.office = GeoPoint{31.8206, 117.2272, 30.0};
  config.radius_m = 50.0;
  config.office_name = "Hefei HQ";
  return config;
}

AttendancePunch make_attendance_punch(const AttendanceConfig& config) {
  AttendancePunch punch;
  punch.user_id = "U1001";
  punch.position = destination_point(config.office, 90.0, 10.0);
  punch.timestamp_s = 1766974530.0;
  punch.timestamp_text = "2026-12-29T10:15:30+08:00";
  punch.horizontal_accuracy_m = 5.0;
  punch.source = PositionSource::kGnss;
  return punch;
}

class RecordingCloudVerifier final : public CloudFenceVerifier {
 public:
  CloudGeofenceResponse verify(const CloudGeofenceRequest& request) const override {
    last_request = request;
    CloudGeofenceResponse response;
    response.status = CloudVerificationStatus::kVerified;
    response.inside = true;
    response.confidence = 0.98;
    response.reason = "ok";
    response.signature = "sig-test";
    return response;
  }
  mutable CloudGeofenceRequest last_request;
};

}  // namespace

TEST_CASE(capability_plugins_registered_with_defaults) {
  AlgorithmRegistry& registry = AlgorithmRegistry::instance();
  const std::vector<AlgorithmDescriptor> all = registry.list_all();
  CHECK_GE(all.size(), static_cast<std::size_t>(18));

  CHECK(has_descriptor(all, AlgorithmCategory::kCorrection, "pass_through_correction", true));
  CHECK(has_descriptor(all, AlgorithmCategory::kCorrection, "enu_bias_correction", false));
  CHECK(has_descriptor(all, AlgorithmCategory::kSourcePolicy, "strict_source_policy", true));
  CHECK(has_descriptor(all, AlgorithmCategory::kSourcePolicy, "network_fallback_policy", false));
  CHECK(has_descriptor(all, AlgorithmCategory::kIndoor, "pass_through_indoor", true));
  CHECK(has_descriptor(all, AlgorithmCategory::kIndoor, "barometric_floor_indoor", false));
  CHECK(has_descriptor(all, AlgorithmCategory::kIntegrity, "rule_based_integrity", true));
  CHECK(has_descriptor(all, AlgorithmCategory::kIntegrity, "strict_integrity", false));

  CHECK_EQ(registry.default_name(AlgorithmCategory::kCorrection), std::string("pass_through_correction"));
  CHECK_EQ(registry.default_name(AlgorithmCategory::kSourcePolicy), std::string("strict_source_policy"));
  CHECK_EQ(registry.default_name(AlgorithmCategory::kIndoor), std::string("pass_through_indoor"));
  CHECK_EQ(registry.default_name(AlgorithmCategory::kIntegrity), std::string("rule_based_integrity"));
  CHECK(registry.has(AlgorithmCategory::kIntegrity, "strict_integrity"));
  CHECK(!registry.has(AlgorithmCategory::kCorrection, "does_not_exist"));
}

TEST_CASE(engine_applies_correction_plugin_before_fusion) {
  const GeoPoint origin{31.8206, 117.2272, 30.0};
  EngineConfig cfg;
  cfg.correction_algorithm = algorithm_names::kCorrectionEnuBias;
  cfg.correction.east_offset_m = 5.0;
  cfg.correction.north_offset_m = 3.0;
  cfg.correction.accuracy_scale = 0.5;
  LocationEngine engine(origin, cfg);
  CHECK_EQ(std::string(engine.correction_algorithm().name()), std::string("enu_bias_correction"));
  const LocationEstimate est = engine.ingest(measurement_at(origin, 0.0, 0.0, 0.0, 10.0));
  CHECK(est.measurement_accepted);
  CHECK_NEAR(est.position_m.x, 5.0, 0.1);
  CHECK_NEAR(est.position_m.y, 3.0, 0.1);

  EngineConfig default_cfg;
  LocationEngine pass_through(origin, default_cfg);
  const LocationEstimate raw = pass_through.ingest(measurement_at(origin, 0.0, 0.0, 0.0, 10.0));
  CHECK(raw.measurement_accepted);
  CHECK_NEAR(raw.position_m.x, 0.0, 0.1);
  CHECK_NEAR(raw.position_m.y, 0.0, 0.1);
}

TEST_CASE(source_policy_network_fallback_controls_sources) {
  SourcePolicyConfig config;
  config.fallback_after_s = 2.0;
  config.network_trust_scale = 0.5;
  config.network_accuracy_scale = 2.0;
  NetworkFallbackPolicy policy(config);

  SourcePolicyInput wifi;
  wifi.source = PositionSource::kWifi;
  wifi.accuracy_m = 10.0;
  wifi.trust = 1.0;
  wifi.has_gnss_fix = false;
  SourcePolicyDecision decision = policy.evaluate(wifi);
  CHECK(decision.accept);
  CHECK_EQ(decision.reason, std::string("gnss_gap_network_fallback"));
  CHECK_NEAR(decision.trust_scale, 0.5, 1e-9);
  CHECK_NEAR(decision.accuracy_scale, 2.0, 1e-9);

  wifi.has_gnss_fix = true;
  wifi.gnss_age_s = 0.5;
  decision = policy.evaluate(wifi);
  CHECK(decision.accept);
  CHECK_EQ(decision.reason, std::string("gnss_available"));
  CHECK_NEAR(decision.trust_scale, 1.0, 1e-9);

  SourcePolicyConfig disabled = config;
  disabled.allow_network_sources = false;
  NetworkFallbackPolicy rejecting(disabled);
  decision = rejecting.evaluate(wifi);
  CHECK(!decision.accept);
  CHECK_EQ(decision.reason, std::string("network_source_disabled"));

  const GeoPoint origin{31.8206, 117.2272, 30.0};
  EngineConfig engine_cfg;
  engine_cfg.source_policy_algorithm = algorithm_names::kSourcePolicyNetworkFallback;
  engine_cfg.source_policy.allow_network_sources = false;
  LocationEngine engine(origin, engine_cfg);
  CHECK_EQ(std::string(engine.source_policy_algorithm().name()),
           std::string("network_fallback_policy"));
  const LocationEstimate wifi_est =
      engine.ingest(measurement_at(origin, 0.0, 0.0, 0.0, 10.0, PositionSource::kWifi));
  CHECK(!wifi_est.measurement_accepted);
  CHECK(!wifi_est.outlier_rejected);

  // Default strict policy accepts network sources unchanged.
  EngineConfig default_cfg;
  LocationEngine default_engine(origin, default_cfg);
  const LocationEstimate accepted =
      default_engine.ingest(measurement_at(origin, 0.0, 0.0, 0.0, 10.0, PositionSource::kWifi));
  CHECK(accepted.measurement_accepted);
}

TEST_CASE(indoor_barometric_floor_plugin_estimates_floor_and_hint) {
  const GeoPoint origin{31.8206, 117.2272, 30.0};
  EngineConfig cfg;
  cfg.indoor_algorithm = algorithm_names::kIndoorBarometricFloor;
  LocationEngine engine(origin, cfg);
  CHECK_EQ(std::string(engine.indoor_algorithm().name()), std::string("barometric_floor_indoor"));
  CHECK(!engine.indoor_state().valid);

  EnvironmentSample ground;
  ground.has_pressure = true;
  ground.pressure_hpa = 1013.25;
  ground.indoor_hint = 1;
  IndoorState state = engine.ingest_environment(ground);
  CHECK(state.valid);
  CHECK(state.floor_known);
  CHECK_EQ(state.floor, 0);
  CHECK(state.indoor);
  CHECK_GT(state.indoor_confidence, 0.8);

  EnvironmentSample third_floor;
  third_floor.has_pressure = true;
  third_floor.pressure_hpa = pressure_for_relative_altitude(1013.25, 9.0);
  third_floor.indoor_hint = 1;
  state = engine.ingest_environment(third_floor);
  CHECK(state.valid);
  CHECK(state.floor_known);
  CHECK_EQ(state.floor, 3);
  CHECK_NEAR(state.relative_altitude_m, 9.0, 0.2);

  EnvironmentSample outdoor;
  outdoor.has_pressure = true;
  outdoor.pressure_hpa = 1013.25;
  outdoor.indoor_hint = 0;
  state = engine.ingest_environment(outdoor);
  CHECK(state.valid);
  CHECK(!state.indoor);
  CHECK_GT(state.indoor_confidence, 0.7);

  // Default pass-through indoor plugin stays invalid.
  EngineConfig default_cfg;
  LocationEngine default_engine(origin, default_cfg);
  const IndoorState invalid = default_engine.ingest_environment(ground);
  CHECK(!invalid.valid);
}

TEST_CASE(attendance_integrity_plugins_evidence_chain) {
  const AttendanceConfig config = make_attendance_config();
  const AttendanceService service(config);
  AttendancePunch punch = make_attendance_punch(config);

  punch.integrity_flags = kIntegrityDeveloperOptions;
  const AttendanceResult audited = service.check_in(punch);
  CHECK(audited.success);
  CHECK_EQ(audited.integrity, std::string("developer_options"));
  CHECK_GT(audited.integrity_risk_score, 0.0);

  punch.integrity_flags = kIntegrityVpnOrProxy;
  const AttendanceResult vpn = service.check_in(punch);
  CHECK(vpn.success);
  CHECK_EQ(vpn.integrity, std::string("vpn_or_proxy"));
  CHECK_GT(vpn.integrity_risk_score, 0.0);

  punch.integrity_flags = kIntegrityOk;
  punch.gnss_wifi_imu_consistent = false;
  const AttendanceResult inconsistent = service.check_in(punch);
  CHECK(!inconsistent.success);
  CHECK_EQ(inconsistent.status, std::string("REJECTED_INTEGRITY"));
  CHECK_EQ(inconsistent.reason, std::string("inconsistent_sources"));
  CHECK_EQ(inconsistent.integrity, std::string("inconsistent_sources"));
  CHECK_GT(inconsistent.integrity_risk_score, 0.0);

  AttendanceConfig strict_config = config;
  strict_config.integrity_algorithm = algorithm_names::kIntegrityStrict;
  const AttendanceService strict_service(strict_config);
  punch = make_attendance_punch(config);
  punch.integrity_flags = kIntegrityDeveloperOptions;
  const AttendanceResult strict_audit = strict_service.check_in(punch);
  CHECK(!strict_audit.success);
  CHECK_EQ(strict_audit.status, std::string("REJECTED_INTEGRITY"));
  CHECK_EQ(strict_audit.reason, std::string("developer_options"));

  punch.integrity_flags = kIntegrityOk;
  punch.server_time_verified = false;
  const AttendanceResult strict_time = strict_service.check_in(punch);
  CHECK(!strict_time.success);
  CHECK_EQ(strict_time.reason, std::string("unverified_server_time"));

  AttendanceConfig unknown_config = config;
  unknown_config.integrity_algorithm = "missing_integrity_plugin";
  const AttendanceService unknown_service(unknown_config);
  const AttendanceResult unknown = unknown_service.check_in(make_attendance_punch(config));
  CHECK(!unknown.success);
  CHECK_EQ(unknown.status, std::string("INVALID_CONFIG"));
  CHECK_EQ(unknown.reason, std::string("unknown_integrity_algorithm"));
}

TEST_CASE(cloud_verifier_contract_is_optional_and_pluggable) {
  LocationClientConfig config;
  config.origin = GeoPoint{31.8206, 117.2272, 30.0};
  LocationClient local_client(config);
  CloudGeofenceResponse disabled =
      local_client.verify_fence_cloud("office", config.origin, 1.0, 5.0, "ok");
  CHECK(disabled.status == CloudVerificationStatus::kDisabled);
  CHECK_EQ(disabled.reason, std::string("no_cloud_verifier"));

  auto verifier = std::make_shared<RecordingCloudVerifier>();
  config.cloud_verifier = verifier;
  LocationClient cloud_client(config);
  const CloudGeofenceResponse verified =
      cloud_client.verify_fence_cloud("office", config.origin, 2.0, 4.0, "ok");
  CHECK(verified.status == CloudVerificationStatus::kVerified);
  CHECK(verified.inside);
  CHECK_NEAR(verified.confidence, 0.98, 1e-9);
  CHECK_EQ(verified.signature, std::string("sig-test"));
  CHECK_EQ(verifier->last_request.fence_id, std::string("office"));
  CHECK_NEAR(verifier->last_request.accuracy_m, 4.0, 1e-9);
}

TEST_CASE(c_api_extended_plugins_barometer_and_integrity) {
  CHECK_EQ(ls_algorithm_exists(LS_ALGORITHM_CORRECTION, "enu_bias_correction"), 1);
  CHECK_EQ(ls_algorithm_exists(LS_ALGORITHM_SOURCE_POLICY, "network_fallback_policy"), 1);
  CHECK_EQ(ls_algorithm_exists(LS_ALGORITHM_INDOOR, "barometric_floor_indoor"), 1);
  CHECK_EQ(ls_algorithm_exists(LS_ALGORITHM_INTEGRITY, "strict_integrity"), 1);
  CHECK(std::strcmp(ls_algorithm_default_name(LS_ALGORITHM_INDOOR), "pass_through_indoor") == 0);
  CHECK(std::strcmp(ls_algorithm_default_name(LS_ALGORITHM_INTEGRITY), "rule_based_integrity") == 0);

  const ls_geo_point origin{31.8206, 117.2272, 30.0};
  ls_engine* engine = ls_engine_create_with_plugin_names_v2(
      &origin, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, "enu_bias_correction",
      "network_fallback_policy", "barometric_floor_indoor");
  CHECK(engine != nullptr);
  if (engine != nullptr) {
    char name[48];
    CHECK_EQ(ls_engine_plugin_name(engine, LS_ALGORITHM_CORRECTION, name, sizeof(name)), 1);
    CHECK_EQ(std::string(name), std::string("enu_bias_correction"));
    CHECK_EQ(ls_engine_plugin_name(engine, LS_ALGORITHM_SOURCE_POLICY, name, sizeof(name)), 1);
    CHECK_EQ(std::string(name), std::string("network_fallback_policy"));
    CHECK_EQ(ls_engine_plugin_name(engine, LS_ALGORITHM_INDOOR, name, sizeof(name)), 1);
    CHECK_EQ(std::string(name), std::string("barometric_floor_indoor"));

    ls_indoor_state state;
    std::memset(&state, 0, sizeof(state));
    CHECK_EQ(ls_engine_ingest_barometer(engine, 0.0, 1013.25, 1, &state), 1);
    CHECK(state.valid);
    CHECK(state.floor_known);
    CHECK_EQ(state.floor, 0);
    CHECK(state.indoor);
    ls_indoor_state copied;
    CHECK_EQ(ls_engine_indoor_state(engine, &copied), 1);
    CHECK(copied.valid);
    CHECK_NEAR(copied.pressure_hpa, 1013.25, 1e-9);
  }
  ls_engine_destroy(engine);

  ls_integrity_decision decision;
  CHECK_EQ(ls_integrity_evaluate(LS_INTEGRITY_DEVELOPER_OPTIONS, 1.0, 1, 1, "strict_integrity",
                                 &decision),
           1);
  CHECK_EQ(decision.allowed, 0);
  CHECK_EQ(std::string(decision.reason), std::string("developer_options"));
  CHECK_GT(decision.risk_score, 0.0);

  CHECK_EQ(ls_integrity_evaluate(LS_INTEGRITY_DEVELOPER_OPTIONS, 1.0, 1, 1, nullptr, &decision), 1);
  CHECK_EQ(decision.allowed, 1);
  CHECK_EQ(std::string(decision.integrity), std::string("developer_options"));

  CHECK_EQ(ls_integrity_evaluate(LS_INTEGRITY_OK, 1.0, 0, 1, nullptr, &decision), 1);
  CHECK_EQ(decision.allowed, 0);
  CHECK_EQ(std::string(decision.reason), std::string("inconsistent_sources"));

  CHECK_EQ(ls_integrity_evaluate(LS_INTEGRITY_OK, 1.0, 1, 1, "missing_integrity", &decision), 0);
  CHECK(std::strstr(ls_last_error(), "missing_integrity") != nullptr);

  const ls_geo_point office{31.8206, 117.2272, 30.0};
  ls_attendance_result attendance;
  CHECK_EQ(ls_attendance_check_in_ex(&office, "Hefei HQ", 50.0, "U1001", &origin, 1700000000.0, "",
                                     5.0, LS_SOURCE_GNSS, 1.0, LS_INTEGRITY_MOCK_LOCATION, "", &attendance),
           1);
  CHECK_EQ(std::string(attendance.status), std::string("REJECTED_INTEGRITY"));
  CHECK_GT(attendance.integrity_risk_score, 0.0);
}
