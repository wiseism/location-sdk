#include "location_sdk/location_client.hpp"

#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

#include "location_sdk/coordinates.hpp"
#include "test_framework.hpp"

namespace {
using namespace location_sdk;

PositionMeasurement gnss_at(const GeoPoint& origin, double t, double east_m, double north_m,
                            double accuracy_m = 5.0) {
  PositionMeasurement m;
  m.timestamp_s = t;
  m.geo = local_to_geodetic(LocalPoint{east_m, north_m, 0.0}, origin);
  m.horizontal_accuracy_m = accuracy_m;
  m.source = PositionSource::kGnss;
  m.trust = 1.0;
  return m;
}

std::string checked_nmea(const std::string& body) {
  unsigned char checksum = 0;
  for (char c : body) checksum = static_cast<unsigned char>(checksum ^ static_cast<unsigned char>(c));
  const char* hex = "0123456789ABCDEF";
  std::string line = "$" + body + "*";
  line.push_back(hex[(checksum >> 4) & 0xF]);
  line.push_back(hex[checksum & 0xF]);
  return line;
}

}  // namespace

TEST_CASE(unified_sdk_metadata_and_defaults) {
  CHECK(std::strcmp(LocationSdk::version(), "0.3.0") == 0);
  const std::vector<AlgorithmDescriptor> catalog = LocationSdk::available_algorithms();
  CHECK_GE(catalog.size(), static_cast<std::size_t>(10));
  CHECK_EQ(LocationSdk::default_algorithm_name(AlgorithmCategory::kOutlier),
           std::string("hampel_speed_gate"));
  CHECK_EQ(LocationSdk::default_algorithm_name(AlgorithmCategory::kFusion),
           std::string("weighted_irls"));
  CHECK_EQ(LocationSdk::default_algorithm_name(AlgorithmCategory::kFilter),
           std::string("kalman_cv"));
  CHECK_EQ(LocationSdk::default_algorithm_name(AlgorithmCategory::kPdr),
           std::string("weinberg_pdr"));
  CHECK_EQ(LocationSdk::default_algorithm_name(AlgorithmCategory::kGeofence),
           std::string("hysteresis_sdf"));

  const EngineConfig defaults = LocationSdk::default_config();
  CHECK_EQ(defaults.filter_algorithm, std::string("kalman_cv"));
  CHECK(!defaults.enable_pdr);
  CHECK_NEAR(defaults.fusion_window_s, 0.75, 1e-12);
  CHECK_NEAR(defaults.gnss_gap_pdr_after_s, 3.0, 1e-12);
}

TEST_CASE(unified_client_full_workflow) {
  const GeoPoint origin{31.8206, 117.2272, 30.0};
  LocationClientConfig config;
  config.origin = origin;
  config.engine.outlier_algorithm = "speed_gate";
  config.engine.fusion_algorithm = "weighted_mean";
  config.engine.filter_algorithm = "kalman_cv_fixed_q";
  config.engine.pdr_algorithm = "fixed_stride_pdr";
  config.engine.geofence_algorithm = "instant_geofence";
  config.engine.enable_pdr = true;
  config.engine.fusion_window_s = 0.5;
  config.engine.gnss_gap_pdr_after_s = 2.0;

  LocationClient client(config);
  CHECK_EQ(client.config().outlier_algorithm, std::string("speed_gate"));
  CHECK_EQ(client.config().fusion_algorithm, std::string("weighted_mean"));
  CHECK_EQ(client.config().filter_algorithm, std::string("kalman_cv_fixed_q"));
  CHECK_EQ(client.config().pdr_algorithm, std::string("fixed_stride_pdr"));
  CHECK_EQ(client.config().geofence_algorithm, std::string("instant_geofence"));
  CHECK(client.config().enable_pdr);

  FenceOptions options;
  options.enter_margin_m = 2.0;
  options.exit_margin_m = 2.0;
  CHECK(client.add_circle_fence("office", Vec2{0.0, 0.0}, 20.0, options));
  CHECK(client.has_fence("office"));
  CHECK(client.geofence_state("office") == GeofenceState::kUnknown);

  // 30 m north is outside; origin is inside and queues an ENTER event.
  const LocationEstimate outside = client.ingest(gnss_at(origin, 0.0, 0.0, 30.0));
  CHECK(outside.measurement_accepted);
  CHECK(client.geofence_state("office") == GeofenceState::kOutside);

  const LocationEstimate inside = client.ingest(gnss_at(origin, 2.0, 0.0, 0.0));
  CHECK(inside.measurement_accepted);
  CHECK(client.geofence_state("office") == GeofenceState::kInside);

  std::vector<GeofenceEvent> events = client.poll_events(4);
  CHECK_EQ(events.size(), static_cast<std::size_t>(1));
  CHECK_EQ(events[0].geofence_id, std::string("office"));
  CHECK(events[0].type == GeofenceEventType::kEntered);
  CHECK(client.poll_events(4).empty());

  // Polygon fence, remove, and reset lifecycle.
  const std::vector<Vec2> square = {{-10.0, -10.0}, {10.0, -10.0}, {10.0, 10.0}, {-10.0, 10.0}};
  CHECK(client.add_polygon_fence("square", square));
  CHECK(client.has_fence("square"));
  const LocationEstimate polygon_inside = client.ingest(gnss_at(origin, 3.0, 0.0, 0.0));
  CHECK(polygon_inside.measurement_accepted);
  CHECK(client.geofence_state("square") == GeofenceState::kInside);
  CHECK(client.remove_fence("square"));
  CHECK(!client.has_fence("square"));
  CHECK(!client.remove_fence("square"));

  client.reset();
  CHECK(client.geofence_state("office") == GeofenceState::kUnknown);
  CHECK(client.poll_events(4).empty());

  // NMEA and IMU share the same client lifecycle.
  const std::string line = checked_nmea("GNGGA,120000.00,3149.23600,N,11713.63200,E,1,12,0.9,30.0,M,-5.0,M,,");
  const LocationEstimate nmea = client.ingest_nmea(line, 10.0);
  CHECK(nmea.valid);
  CHECK(nmea.measurement_accepted);

  ImuSample imu;
  imu.timestamp_s = 10.0;
  imu.accel_mps2 = Vec3{0.0, 0.0, 9.80665};
  const LocationEstimate imu_est = client.ingest_imu(imu);
  (void)imu_est;  // IMU-only estimates may be invalid unless PDR is triggered.

  client.reset();
  CHECK(client.poll_events(8).empty());
}

TEST_CASE(unified_client_rejects_unknown_plugin) {
  LocationClientConfig config;
  config.origin = GeoPoint{31.8206, 117.2272, 30.0};
  config.engine.filter_algorithm = "missing_filter";
  bool threw = false;
  try {
    LocationClient client(config);
    (void)client;
  } catch (const std::invalid_argument& error) {
    threw = true;
    CHECK(std::string(error.what()).find("missing_filter") != std::string::npos);
  }
  CHECK(threw);
}
