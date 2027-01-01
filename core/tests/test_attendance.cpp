#include "location_sdk/attendance.hpp"

#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

#include "test_framework.hpp"

namespace {
using namespace location_sdk;

AttendanceConfig make_config(double radius_m = 50.0) {
  AttendanceConfig config;
  config.office.latitude_deg = 31.8206;
  config.office.longitude_deg = 117.2272;
  config.office.altitude_m = 30.0;
  config.radius_m = radius_m;
  config.office_name = "Hefei HQ";
  return config;
}

AttendancePunch make_punch(const AttendanceConfig& config, double distance_m) {
  AttendancePunch punch;
  punch.user_id = "U1001";
  punch.position = destination_point(config.office, 90.0, distance_m);
  punch.timestamp_s = 1766974530.0;
  punch.timestamp_text = "2026-12-29T10:15:30+08:00";
  punch.horizontal_accuracy_m = 5.0;
  punch.source = PositionSource::kGnss;
  return punch;
}

bool contains(const std::string& text, const std::string& needle) {
  return text.find(needle) != std::string::npos;
}
}  // namespace

TEST_CASE(attendance_inside_radius_succeeds_and_records_plain_text) {
  const AttendanceConfig config = make_config(50.0);
  const AttendanceService service(config);
  CHECK(service.config_valid());
  const AttendanceResult result = service.check_in(make_punch(config, 30.0));
  CHECK(result.success);
  CHECK_EQ(result.status, std::string("SUCCESS"));
  CHECK_EQ(result.reason, std::string("within_radius"));
  CHECK_EQ(result.user_id, std::string("U1001"));
  CHECK_EQ(result.timestamp, std::string("2026-12-29T10:15:30+08:00"));
  CHECK_NEAR(result.radius_m, 50.0, 1e-9);
  CHECK_NEAR(result.distance_m, 30.0, 0.05);
  CHECK(result.address.find("31.82") != std::string::npos);
  CHECK(result.address.find(',') != std::string::npos);
  CHECK(contains(result.plain_text, "time=2026-12-29T10:15:30+08:00"));
  CHECK(contains(result.plain_text, "user_id=U1001"));
  CHECK(contains(result.plain_text, "address="));
  CHECK(contains(result.plain_text, "result=SUCCESS"));
  CHECK(contains(result.plain_text, "radius_m=50.000"));
  CHECK(contains(result.plain_text, "office=Hefei HQ"));
  CHECK(result.plain_text.find('\n') == std::string::npos);
}

TEST_CASE(attendance_uses_reverse_geocoded_address_text) {
  const AttendanceConfig config = make_config(50.0);
  const AttendanceService service(config);
  AttendancePunch punch = make_punch(config, 10.0);
  punch.address_text = " 安徽省合肥市蜀山区某路1号\tA\nB ";
  const AttendanceResult result = service.check_in(punch);
  CHECK(result.success);
  CHECK_EQ(result.address, std::string("安徽省合肥市蜀山区某路1号 A B"));
  CHECK(contains(result.plain_text, "address=安徽省合肥市蜀山区某路1号 A B"));
  CHECK(result.plain_text.find('\n') == std::string::npos);

  punch.address_text = " \t\n ";
  const AttendanceResult fallback = service.check_in(punch);
  CHECK(fallback.address.find("31.82") != std::string::npos);
  CHECK(fallback.address.find(',') != std::string::npos);
}

TEST_CASE(attendance_outside_radius_is_rejected) {
  const AttendanceConfig config = make_config(50.0);
  const AttendanceService service(config);
  const AttendanceResult result = service.check_in(make_punch(config, 51.0));
  CHECK(!result.success);
  CHECK_EQ(result.status, std::string("OUTSIDE"));
  CHECK_EQ(result.reason, std::string("outside_radius"));
  CHECK_NEAR(result.distance_m, 51.0, 0.05);
  CHECK(contains(result.plain_text, "result=OUTSIDE"));
}

TEST_CASE(attendance_radius_configuration_controls_boundary) {
  const AttendancePunch punch = make_punch(make_config(), 30.0);
  const AttendanceService strict(make_config(20.0));
  const AttendanceService relaxed(make_config(40.0));
  const AttendanceResult strict_result = strict.check_in(punch);
  const AttendanceResult relaxed_result = relaxed.check_in(punch);
  CHECK(!strict_result.success);
  CHECK_EQ(strict_result.status, std::string("OUTSIDE"));
  CHECK(relaxed_result.success);
  CHECK_EQ(relaxed_result.status, std::string("SUCCESS"));
  CHECK_NEAR(strict_result.radius_m, 20.0, 1e-9);
  CHECK_NEAR(relaxed_result.radius_m, 40.0, 1e-9);
}

TEST_CASE(attendance_invalid_measurement_is_not_a_success) {
  const AttendanceConfig config = make_config(50.0);
  const AttendanceService service(config);
  AttendancePunch punch = make_punch(config, 10.0);
  punch.horizontal_accuracy_m = 150.0;  // exceeds SDK outlier accuracy gate
  const AttendanceResult result = service.check_in(punch);
  CHECK(!result.success);
  CHECK_EQ(result.status, std::string("INVALID_MEASUREMENT"));
  CHECK_EQ(result.reason, std::string("invalid_accuracy"));
  CHECK(contains(result.plain_text, "result=INVALID_MEASUREMENT"));
}

TEST_CASE(attendance_invalid_config_and_request_are_handled) {
  AttendanceConfig bad_config = make_config(0.0);
  AttendanceService bad_service(bad_config);
  CHECK(!bad_service.config_valid());
  AttendanceResult bad_cfg = bad_service.check_in(make_punch(bad_config, 10.0));
  CHECK(!bad_cfg.success);
  CHECK_EQ(bad_cfg.status, std::string("INVALID_CONFIG"));
  CHECK(contains(bad_cfg.plain_text, "result=INVALID_CONFIG"));

  AttendanceConfig good_config = make_config(50.0);
  AttendanceService service(good_config);
  AttendancePunch no_user = make_punch(good_config, 10.0);
  no_user.user_id = "   ";
  AttendanceResult no_user_result = service.check_in(no_user);
  CHECK(!no_user_result.success);
  CHECK_EQ(no_user_result.status, std::string("INVALID_REQUEST"));

  AttendancePunch nan_position = make_punch(good_config, 10.0);
  nan_position.position.latitude_deg = std::nan("");
  AttendanceResult nan_result = service.check_in(nan_position);
  CHECK(!nan_result.success);
  CHECK_EQ(nan_result.status, std::string("INVALID_REQUEST"));
}

TEST_CASE(attendance_plain_text_log_appends_records) {
  const std::string path = "attendance_test_log.txt";
  std::remove(path.c_str());
  const AttendanceConfig config = make_config(50.0);
  const AttendanceService service(config);
  const AttendanceResult inside = service.check_in(make_punch(config, 10.0));
  const AttendanceResult outside = service.check_in(make_punch(config, 100.0));
  CHECK(append_attendance_record(path, inside));
  CHECK(append_attendance_record(path, outside));

  std::ifstream in(path);
  CHECK(static_cast<bool>(in));
  std::string line1;
  std::string line2;
  std::string extra;
  std::getline(in, line1);
  std::getline(in, line2);
  CHECK(!std::getline(in, extra));
  CHECK(contains(line1, "user_id=U1001"));
  CHECK(contains(line1, "time=2026-12-29T10:15:30+08:00"));
  CHECK(contains(line1, "address="));
  CHECK(contains(line1, "result=SUCCESS"));
  CHECK(contains(line2, "result=OUTSIDE"));
  in.close();

  CHECK(!append_attendance_text("", "x"));
  CHECK(!append_attendance_text("missing_attendance_dir/log.txt", "x"));
  std::remove(path.c_str());
}

TEST_CASE(attendance_integrity_flags_reject_and_audit) {
  const AttendanceConfig config = make_config(50.0);
  const AttendanceService service(config);
  AttendancePunch punch = make_punch(config, 10.0);
  punch.integrity_flags = kIntegrityMockLocation;
  const AttendanceResult mocked = service.check_in(punch);
  CHECK(!mocked.success);
  CHECK_EQ(mocked.status, std::string("REJECTED_INTEGRITY"));
  CHECK_EQ(mocked.reason, std::string("mock_location"));
  CHECK_EQ(mocked.integrity, std::string("mock_location"));
  CHECK(contains(mocked.plain_text, "result=REJECTED_INTEGRITY"));
  CHECK(contains(mocked.plain_text, "integrity=mock_location"));

  punch.integrity_flags = kIntegrityVirtualLocationApp | kIntegrityRootedOrJailbroken;
  const AttendanceResult both = service.check_in(punch);
  CHECK_EQ(both.reason, std::string("virtual_location_app"));
  CHECK(contains(both.plain_text, "integrity=virtual_location_app"));

  punch.integrity_flags = kIntegrityOk;
  punch.trust = 0.2;
  const AttendanceResult low_trust = service.check_in(punch);
  CHECK(!low_trust.success);
  CHECK_EQ(low_trust.status, std::string("REJECTED_INTEGRITY"));
  CHECK_EQ(low_trust.reason, std::string("untrusted_source"));

  punch.trust = 1.0;
  const AttendanceResult ok = service.check_in(punch);
  CHECK(ok.success);
  CHECK_EQ(ok.integrity, std::string("ok"));
  CHECK(contains(ok.plain_text, "integrity=ok"));
  CHECK_EQ(std::string(integrity_flag_name(kIntegrityUsbDebugging)), std::string("usb_debugging"));

  // Developer options/USB debugging are audited (non-blocking) for developer devices.
  punch.integrity_flags = kIntegrityDeveloperOptions | kIntegrityUsbDebugging;
  const AttendanceResult audited = service.check_in(punch);
  CHECK(audited.success);
  CHECK_EQ(audited.integrity, std::string("developer_options"));
  CHECK(contains(audited.plain_text, "integrity=developer_options"));
}

TEST_CASE(attendance_utc_timestamp_formatting) {
  CHECK_EQ(format_utc_iso8601(0.0), std::string("1970-01-01T00:00:00Z"));
  CHECK_EQ(format_utc_iso8601(86400.0), std::string("1970-01-02T00:00:00Z"));
  const AttendanceConfig config = make_config(50.0);
  const AttendanceService service(config);
  AttendancePunch punch = make_punch(config, 10.0);
  punch.timestamp_text.clear();
  punch.timestamp_s = 0.0;
  const AttendanceResult result = service.check_in(punch);
  CHECK_EQ(result.timestamp, std::string("1970-01-01T00:00:00Z"));
  CHECK(contains(result.plain_text, "time=1970-01-01T00:00:00Z"));
}