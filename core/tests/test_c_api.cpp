#include "location_sdk/c_api.h"

#include <cstring>

#include "test_framework.hpp"

TEST_CASE(c_api_version_and_lifecycle) {
  CHECK(std::strcmp(ls_version(), "0.1.0") == 0);
  const ls_geo_point origin{31.8206, 117.2272, 30.0};
  ls_engine* engine = ls_engine_create(&origin);
  CHECK(engine != nullptr);
  ls_engine_destroy(engine);
  CHECK(ls_engine_create(nullptr) == nullptr);

  ls_engine_config cfg{};
  cfg.enable_pdr = 1;
  cfg.fusion_window_s = 0.5;
  cfg.gnss_gap_pdr_after_s = 2.0;
  engine = ls_engine_create_with_config(&origin, &cfg);
  CHECK(engine != nullptr);
  ls_engine_destroy(engine);
}

TEST_CASE(c_api_ingest_and_geofence_events) {
  const ls_geo_point origin{31.8206, 117.2272, 30.0};
  ls_engine* engine = ls_engine_create(&origin);
  CHECK(engine != nullptr);

  CHECK_EQ(ls_engine_geofence_state(engine, "missing"), LS_GEOFENCE_STATE_NOT_FOUND);
  CHECK_EQ(ls_engine_add_circle_geofence(engine, "office", ls_vec2{0.0, 0.0}, 20.0, 0, 0, 2.0, 2.0), 1);
  CHECK_EQ(ls_engine_geofence_state(engine, "office"), LS_GEOFENCE_STATE_UNKNOWN);

  // Ingest a position 30 m north of origin: outside fence (radius 20).
  ls_estimate est;
  std::memset(&est, 0, sizeof(est));
  CHECK_EQ(ls_engine_ingest(engine, 0.0, 31.8206 + 30.0 / 111319.49, 117.2272, 30.0, 5.0, LS_SOURCE_GNSS, 1.0, &est), 1);
  CHECK(est.valid);
  CHECK(est.measurement_accepted);
  CHECK(est.source == LS_SOURCE_GNSS);
  CHECK_NEAR(est.north_m, 30.0, 0.5);
  CHECK_EQ(ls_engine_geofence_state(engine, "office"), LS_GEOFENCE_STATE_OUTSIDE);

  // Move to origin (inside): ENTER event queued.
  CHECK_EQ(ls_engine_ingest(engine, 2.0, 31.8206, 117.2272, 30.0, 5.0, LS_SOURCE_GNSS, 1.0, &est), 1);
  CHECK(est.measurement_accepted);
  CHECK_EQ(ls_engine_geofence_state(engine, "office"), LS_GEOFENCE_STATE_INSIDE);
  ls_geofence_event events[4];
  const int count = ls_engine_poll_geofence_events(engine, events, 4);
  CHECK_EQ(count, 1);
  CHECK_EQ(std::string(events[0].geofence_id), std::string("office"));
  CHECK_EQ(events[0].type, LS_GEOFENCE_EVENT_ENTERED);
  CHECK_GT(events[0].inside_probability, 0.9);
  // Queue drained.
  CHECK_EQ(ls_engine_poll_geofence_events(engine, events, 4), 0);

  // Invalid source rejected.
  CHECK_EQ(ls_engine_ingest(engine, 3.0, 31.8206, 117.2272, 30.0, 5.0, 99, 1.0, &est), 0);
  CHECK_EQ(ls_engine_remove_geofence(engine, "office"), 1);
  CHECK_EQ(ls_engine_geofence_state(engine, "office"), LS_GEOFENCE_STATE_NOT_FOUND);
  ls_engine_destroy(engine);
}

TEST_CASE(c_api_polygon_nmea_and_imu) {
  const ls_geo_point origin{31.8206, 117.2272, 30.0};
  ls_engine_config cfg{};
  cfg.enable_pdr = 1;
  cfg.gnss_gap_pdr_after_s = 1.0;
  ls_engine* engine = ls_engine_create_with_config(&origin, &cfg);
  CHECK(engine != nullptr);

  const ls_vec2 vertices[4] = {{-10.0, -10.0}, {10.0, -10.0}, {10.0, 10.0}, {-10.0, 10.0}};
  CHECK_EQ(ls_engine_add_polygon_geofence(engine, "square", vertices, 4, 0, 0, 0.0, 0.0), 1);
  CHECK_EQ(ls_engine_add_polygon_geofence(engine, "bad", vertices, 2, 0, 0, 0.0, 0.0), 0);

  // NMEA line for a position inside the polygon.
  ls_estimate est;
  CHECK_EQ(ls_engine_ingest_nmea(engine, "$GNGGA,120000.00,3149.23600,N,11713.63200,E,1,12,0.9,30.0,M,-5.0,M,,*00", 0.0, &est), 1);
  CHECK(!est.valid);  // invalid checksum
  // Compute the correct checksum for the same body.
  const std::string body = "GNGGA,120000.00,3149.23600,N,11713.63200,E,1,12,0.9,30.0,M,-5.0,M,,";
  unsigned char cs = 0;
  for (char c : body) cs = static_cast<unsigned char>(cs ^ static_cast<unsigned char>(c));
  const char* hex = "0123456789ABCDEF";
  std::string line = "$" + body + "*";
  line.push_back(hex[(cs >> 4) & 0xF]);
  line.push_back(hex[cs & 0xF]);
  CHECK_EQ(ls_engine_ingest_nmea(engine, line.c_str(), 1.0, &est), 1);
  CHECK(est.valid);
  CHECK(est.measurement_accepted);

  // IMU fallback without GNSS gap returns invalid valid flag.
  ls_estimate imu_est;
  CHECK_EQ(ls_engine_ingest_imu(engine, 1.0, 0.0, 0.0, 9.80665, 0.0, 0.0, 0.0, &imu_est), 1);
  ls_engine_destroy(engine);
}

TEST_CASE(c_api_attendance_check_in) {
  const ls_geo_point office{31.8206, 117.2272, 30.0};
  const ls_geo_point inside{31.8206 + 10.0 / 111319.49, 117.2272, 30.0};
  ls_attendance_result result;
  CHECK_EQ(ls_attendance_check_in(&office, "Hefei HQ", 50.0, "U1001", &inside, 1700000000.0, "",
                                  5.0, LS_SOURCE_GNSS, 1.0, "安徽省合肥市蜀山区黄山路1号", &result),
           1);
  CHECK_EQ(result.success, 1);
  CHECK_EQ(std::string(result.status), std::string("SUCCESS"));
  CHECK_EQ(std::string(result.address), std::string("安徽省合肥市蜀山区黄山路1号"));
  CHECK_NEAR(result.distance_m, 10.0, 0.5);
  CHECK(std::strstr(result.plain_text, "result=SUCCESS") != nullptr);
  CHECK(std::strstr(result.plain_text, "address=安徽省合肥市蜀山区黄山路1号") != nullptr);
  CHECK(std::strstr(result.plain_text, "integrity=ok") != nullptr);

  CHECK_EQ(ls_attendance_check_in_ex(&office, "Hefei HQ", 50.0, "U1001", &inside, 1700000002.0, "", 5.0,
                                     LS_SOURCE_GNSS, 1.0, LS_INTEGRITY_MOCK_LOCATION,
                                     "安徽省合肥市蜀山区黄山路1号", &result),
           1);
  CHECK_EQ(result.success, 0);
  CHECK_EQ(std::string(result.status), std::string("REJECTED_INTEGRITY"));
  CHECK_EQ(std::string(result.reason), std::string("mock_location"));
  CHECK_EQ(std::string(result.integrity), std::string("mock_location"));
  CHECK(std::strstr(result.plain_text, "integrity=mock_location") != nullptr);

  const ls_geo_point outside{31.85, 117.36, 30.0};
  CHECK_EQ(ls_attendance_check_in(&office, "Hefei HQ", 50.0, "U1001", &outside, 1700000001.0, "",
                                  5.0, LS_SOURCE_GNSS, 1.0, "", &result),
           1);
  CHECK_EQ(result.success, 0);
  CHECK_EQ(std::string(result.status), std::string("OUTSIDE"));
  CHECK(std::strstr(result.address, "31.850000,117.360000") != nullptr);

  CHECK_EQ(ls_attendance_check_in(nullptr, "x", 50.0, "U1001", &inside, 0.0, "", 5.0, LS_SOURCE_GNSS, 1.0,
                                  "", &result),
           0);
}