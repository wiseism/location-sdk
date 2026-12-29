#include "location_sdk/location_engine.hpp"

#include <cmath>
#include <string>
#include <vector>

#include "test_framework.hpp"

namespace {
using namespace location_sdk;

std::string with_checksum(const std::string& body) {
  unsigned char cs = 0;
  for (char c : body) cs = static_cast<unsigned char>(cs ^ static_cast<unsigned char>(c));
  const char* hex = "0123456789ABCDEF";
  std::string out = "$" + body + "*";
  out.push_back(hex[(cs >> 4) & 0xF]);
  out.push_back(hex[cs & 0xF]);
  return out;
}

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
}  // namespace

TEST_CASE(engine_first_fix_produces_geographic_estimate) {
  const GeoPoint origin{31.8206, 117.2272, 30.0};
  LocationEngine engine(origin);
  const PositionMeasurement m = gnss_at(origin, 10.0, 30.0, 40.0, 5.0);
  std::vector<GeofenceEvent> events;
  const LocationEstimate est = engine.ingest(m, &events);
  CHECK(est.valid);
  CHECK(est.measurement_accepted);
  CHECK(!est.outlier_rejected);
  CHECK(est.source == PositionSource::kGnss);
  CHECK_NEAR(est.position_m.x, 30.0, 1e-6);
  CHECK_NEAR(est.position_m.y, 40.0, 1e-6);
  CHECK_NEAR(est.geo.latitude_deg, m.geo.latitude_deg, 1e-9);
  CHECK_NEAR(est.geo.longitude_deg, m.geo.longitude_deg, 1e-9);
  CHECK_GT(est.accuracy_m, 0.0);
  CHECK(events.empty());
}

TEST_CASE(engine_rejects_teleport_and_keeps_filter_state) {
  const GeoPoint origin{31.8206, 117.2272, 30.0};
  LocationEngine engine(origin);
  CHECK(engine.ingest(gnss_at(origin, 0.0, 0.0, 0.0, 5.0)).measurement_accepted);
  const Vec2 before = engine.filter().position();
  // Teleport 1 km east in one second: rejected.
  const LocationEstimate bad = engine.ingest(gnss_at(origin, 1.0, 1000.0, 0.0, 5.0));
  CHECK(bad.outlier_rejected);
  CHECK(!bad.measurement_accepted);
  CHECK(bad.valid);
  CHECK(bad.outlier_reason == OutlierReason::kJump || bad.outlier_reason == OutlierReason::kImpliedSpeed);
  CHECK_NEAR(engine.filter().position().x, before.x, 1e-6);
  CHECK_NEAR(engine.filter().position().y, before.y, 1e-6);
  // Normal walking sample still accepted afterwards.
  const LocationEstimate good = engine.ingest(gnss_at(origin, 2.0, 1.5, 0.0, 5.0));
  CHECK(good.measurement_accepted);
  CHECK_NEAR(good.position_m.x, 1.5, 2.0);
}

TEST_CASE(engine_fuses_multiple_sources_within_window) {
  const GeoPoint origin{31.8206, 117.2272, 30.0};
  LocationEngine engine(origin);
  // GNSS at (0,0) accuracy 5 m.
  CHECK(engine.ingest(gnss_at(origin, 0.0, 0.0, 0.0, 5.0, PositionSource::kGnss)).measurement_accepted);
  // WiFi 0.2 s later at (10,0) accuracy 10 m.
  const LocationEstimate wifi = engine.ingest(gnss_at(origin, 0.2, 10.0, 0.0, 10.0, PositionSource::kWifi));
  CHECK(wifi.measurement_accepted);
  CHECK(wifi.source == PositionSource::kFused);
  // Fused measurement leans toward the more reliable GNSS (x should be well below 10).
  CHECK_GT(wifi.position_m.x, 0.0);
  CHECK_LT(wifi.position_m.x, 5.0);

  // A measurement after the fusion window is not blended with stale ones.
  LocationEngine fresh(origin);
  CHECK(fresh.ingest(gnss_at(origin, 0.0, 0.0, 0.0, 10.0, PositionSource::kGnss)).measurement_accepted);
  const LocationEstimate late = fresh.ingest(gnss_at(origin, 5.0, 50.0, 0.0, 10.0, PositionSource::kGnss));
  CHECK(late.measurement_accepted);
  CHECK(late.source == PositionSource::kGnss);
  CHECK_GT(late.position_m.x, 5.0);  // moves with new GNSS sample, no stale blend
}

TEST_CASE(engine_geofence_enter_and_exit_events_along_track) {
  const GeoPoint origin{31.8206, 117.2272, 30.0};
  EngineConfig cfg;
  cfg.kalman.accel_noise_psd = 0.5;
  cfg.kalman.adaptive_process_noise = false;
  LocationEngine engine(origin, cfg);
  CHECK(engine.add_geofence("office", Geofence::circle(Vec2{0.0, 0.0}, 20.0)));

  std::vector<GeofenceEvent> events;
  // Walk east at 5 m/s from -80 m to +80 m, one sample per second with small bias.
  for (int i = 0; i <= 32; ++i) {
    const double x = -80.0 + 5.0 * i;
    const LocationEstimate est = engine.ingest(gnss_at(origin, static_cast<double>(i), x, 0.0, 4.0), &events);
    CHECK(est.measurement_accepted);
  }
  CHECK_EQ(events.size(), static_cast<std::size_t>(2));
  if (events.size() == 2) {
    CHECK(events[0].type == GeofenceEventType::kEntered);
    CHECK(events[1].type == GeofenceEventType::kExited);
    CHECK_EQ(events[0].geofence_id, std::string("office"));
    CHECK_GT(events[0].position_m.x, -22.0);
    CHECK_LT(events[0].position_m.x, -10.0);
    CHECK_GT(events[1].position_m.x, 10.0);
    CHECK_LT(events[1].position_m.x, 25.0);
    CHECK(events[0].inside_probability >= 0.85);
  }
  CHECK(engine.geofence_state("office") == GeofenceState::kOutside);
}

TEST_CASE(engine_geofence_management) {
  LocationEngine engine(GeoPoint{31.82, 117.22, 0.0});
  CHECK(!engine.add_geofence("", Geofence::circle(Vec2{0, 0}, 10.0)));
  CHECK(!engine.add_geofence("bad", Geofence::circle(Vec2{0, 0}, -1.0)));
  CHECK(engine.add_geofence("a", Geofence::circle(Vec2{0, 0}, 10.0)));
  CHECK(engine.add_geofence("b", Geofence::polygon({Vec2{0, 0}, Vec2{10, 0}, Vec2{10, 10}})));
  CHECK_EQ(engine.geofence_count(), static_cast<std::size_t>(2));
  // Replacing an existing id keeps the count stable.
  CHECK(engine.add_geofence("a", Geofence::circle(Vec2{5, 5}, 30.0)));
  CHECK_EQ(engine.geofence_count(), static_cast<std::size_t>(2));
  CHECK(engine.geofence_state("a") == GeofenceState::kUnknown);
  CHECK(engine.remove_geofence("a"));
  CHECK(!engine.remove_geofence("a"));
  CHECK_EQ(engine.geofence_count(), static_cast<std::size_t>(1));
}

TEST_CASE(engine_ingests_nmea_gga_sentence) {
  const GeoPoint origin{31.8206, 117.2272, 30.0};
  LocationEngine engine(origin);
  // GGA near Hefei: lat 31 deg 49.236' = 31.8206, lon 117 deg 13.632' = 117.2272.
  const std::string gga = with_checksum("GNGGA,120000.00,3149.23600,N,11713.63200,E,1,12,0.9,30.0,M,-5.0,M,,");
  const LocationEstimate est = engine.ingest_nmea(gga, 5.0);
  CHECK(est.valid);
  CHECK(est.measurement_accepted);
  CHECK(est.source == PositionSource::kGnss);
  CHECK_NEAR(est.position_m.x, 0.0, 0.5);
  CHECK_NEAR(est.position_m.y, 0.0, 0.5);
  CHECK_NEAR(est.geo.latitude_deg, 31.8206, 1e-5);
  CHECK_GT(est.accuracy_m, 0.0);
  // Invalid checksum yields invalid estimate.
  CHECK(!engine.ingest_nmea("$GNGGA,120000.00,3149.23600,N,11713.63200,E,1,12,0.9,30.0,M,-5.0,M,,*00", 6.0).valid);
  // Accuracy heuristic: RTK fixed is tighter than SPS.
  NmeaFix fix;
  fix.hdop = 1.0;
  fix.fix_quality = 1;
  const double sps = LocationEngine::nmea_accuracy_m(fix);
  fix.fix_quality = 4;
  const double rtk = LocationEngine::nmea_accuracy_m(fix);
  CHECK_GT(sps, rtk);
  CHECK_GT(rtk, 0.0);
}

TEST_CASE(engine_pdr_fallback_after_gnss_gap) {
  const GeoPoint origin{31.8206, 117.2272, 30.0};
  EngineConfig cfg;
  cfg.enable_pdr = true;
  cfg.gnss_gap_pdr_after_s = 3.0;
  cfg.pdr.fixed_step_length_m = 0.7;
  cfg.pdr.gravity_tau_s = 0.25;
  LocationEngine engine(origin, cfg);
  engine.pdr().set_heading(kPi / 2.0);  // walk east
  CHECK(engine.ingest(gnss_at(origin, 0.0, 0.0, 0.0, 5.0)).measurement_accepted);

  LocationEstimate last_pdr;
  for (int i = 0; i < 1000; ++i) {  // 10 s at 100 Hz, 2 Hz steps => ~20 steps
    ImuSample s;
    s.timestamp_s = i * 0.01;
    s.accel_mps2 = Vec3{0.0, 0.0, 9.80665 + 2.5 * std::sin(2.0 * kPi * 2.0 * s.timestamp_s)};
    const LocationEstimate est = engine.ingest_imu(s);
    if (est.valid) last_pdr = est;
  }
  CHECK(last_pdr.valid);
  CHECK(last_pdr.pdr_only);
  CHECK(last_pdr.source == PositionSource::kPdr);
  CHECK_GT(last_pdr.position_m.x, 5.0);  // ~ 20 * 0.7 = 14 m east
  CHECK_NEAR(last_pdr.geo.latitude_deg, origin.latitude_deg, 1e-5);
}

TEST_CASE(engine_reset_and_smoother) {
  const GeoPoint origin{31.8206, 117.2272, 30.0};
  LocationEngine engine(origin);
  for (int i = 0; i < 10; ++i) {
    CHECK(engine.ingest(gnss_at(origin, static_cast<double>(i), 2.0 * i, 0.5 * i, 4.0)).measurement_accepted);
  }
  CHECK_EQ(engine.smooth().size(), static_cast<std::size_t>(9));
  CHECK(engine.add_geofence("f", Geofence::circle(Vec2{0, 0}, 50.0)));
  engine.reset();
  CHECK(!engine.filter().initialized());
  CHECK_EQ(engine.geofence_count(), static_cast<std::size_t>(1));
  CHECK(engine.geofence_state("f") == GeofenceState::kUnknown);
}