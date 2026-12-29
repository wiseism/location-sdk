#include "location_sdk/nmea.hpp"

#include "test_framework.hpp"

namespace {
using namespace location_sdk;

// Helper: build a sentence with a correct checksum for synthetic tests.
std::string with_checksum(const std::string& body) {
  unsigned char cs = 0;
  for (char c : body) cs = static_cast<unsigned char>(cs ^ static_cast<unsigned char>(c));
  const char* hex = "0123456789ABCDEF";
  std::string out = "$" + body + "*";
  out.push_back(hex[(cs >> 4) & 0xF]);
  out.push_back(hex[cs & 0xF]);
  return out;
}
}  // namespace

TEST_CASE(nmea_checksum_validation) {
  CHECK(NmeaParser::verify_checksum("$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*47"));
  CHECK(!NmeaParser::verify_checksum("$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*48"));
  CHECK(!NmeaParser::verify_checksum("garbage"));
  CHECK(!NmeaParser::verify_checksum("$GPGGA*"));
}

TEST_CASE(nmea_parse_gga_classic_sample) {
  NmeaParser parser;
  CHECK(parser.parse_line("$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*47\r\n"));
  const NmeaFix& fix = parser.current_fix();
  CHECK(fix.valid);
  CHECK_NEAR(fix.position.latitude_deg, 48.0 + 7.038 / 60.0, 1e-9);
  CHECK_NEAR(fix.position.longitude_deg, 11.0 + 31.0 / 60.0, 1e-9);
  CHECK_NEAR(fix.altitude_m, 545.4, 1e-9);
  CHECK_NEAR(fix.geoid_separation_m, 46.9, 1e-9);
  CHECK_NEAR(fix.hdop, 0.9, 1e-9);
  CHECK_EQ(fix.satellites, 8);
  CHECK_EQ(fix.fix_quality, 1);
  CHECK_EQ(fix.utc_time_ms, 12 * 3600000 + 35 * 60000 + 19000);
  CHECK_EQ(fix.talker, std::string("GP"));
}

TEST_CASE(nmea_parse_rmc_and_merge) {
  NmeaParser parser;
  CHECK(parser.parse_line("$GPRMC,123519,A,4807.038,N,01131.000,E,022.4,084.4,230394,003.1,W*6A"));
  NmeaFix fix = parser.current_fix();
  CHECK(fix.valid);
  CHECK_NEAR(fix.speed_mps, 22.4 * 0.514444, 1e-6);
  CHECK_NEAR(fix.course_deg, 84.4, 1e-9);
  CHECK_EQ(fix.date_yyyymmdd, 19940323);
  CHECK_EQ(fix.utc_time_ms, 12 * 3600000 + 35 * 60000 + 19000);
  CHECK_NEAR(fix.position.latitude_deg, 48.1173, 1e-4);

  // GGA after RMC updates position/quality without losing RMC data.
  CHECK(parser.parse_line(with_checksum("GPGGA,123520,4807.100,N,01131.100,E,4,12,0.7,550.0,M,46.9,M,,")));
  fix = parser.current_fix();
  CHECK(fix.valid);
  CHECK_EQ(fix.fix_quality, 4);
  CHECK_EQ(fix.satellites, 12);
  CHECK_NEAR(fix.speed_mps, 22.4 * 0.514444, 1e-6);
  CHECK_EQ(fix.date_yyyymmdd, 19940323);
  CHECK_NEAR(fix.position.latitude_deg, 48.0 + 7.1 / 60.0, 1e-9);
}

TEST_CASE(nmea_parse_gsa_and_multi_constellation) {
  NmeaParser parser;
  CHECK(parser.parse_line(with_checksum("GNGSA,A,3,04,05,,09,12,,,24,,,,,2.5,1.3,2.1")));
  const NmeaFix& fix = parser.current_fix();
  CHECK_EQ(fix.fix_dimension, 3);
  CHECK_NEAR(fix.pdop, 2.5, 1e-9);
  CHECK_NEAR(fix.hdop, 1.3, 1e-9);
  CHECK_NEAR(fix.vdop, 2.1, 1e-9);
  CHECK_EQ(fix.talker, std::string("GN"));

  // BeiDou talker and RTK-fixed solution.
  const std::string bd_gga = with_checksum(
      "GBGGA,010203.50,3118.32407,N,11717.06264,E,4,18,0.8,30.0,M,-5.0,M,,");
  CHECK(parser.parse_line(bd_gga));
  CHECK(parser.current_fix().valid);
  CHECK_EQ(parser.current_fix().fix_quality, 4);
  CHECK_EQ(parser.current_fix().talker, std::string("GB"));
  CHECK_NEAR(parser.current_fix().position.latitude_deg, 31.0 + 18.32407 / 60.0, 1e-9);
  CHECK_NEAR(parser.current_fix().position.longitude_deg, 117.0 + 17.06264 / 60.0, 1e-9);
  CHECK_EQ(parser.current_fix().utc_time_ms, 1 * 3600000 + 2 * 60000 + 3500);
}

TEST_CASE(nmea_invalid_status_and_bad_sentences) {
  NmeaParser parser;
  // Void RMC marks fix invalid.
  CHECK(parser.parse_line(with_checksum("GPRMC,123519,V,4807.038,N,01131.000,E,0.0,0.0,230394,,")));
  CHECK(!parser.current_fix().valid);

  // GGA quality 0 -> invalid.
  CHECK(parser.parse_line(with_checksum("GPGGA,123519,4807.038,N,01131.000,E,0,00,99.9,0.0,M,0.0,M,,")));
  CHECK(!parser.current_fix().valid);

  // Bad checksum ignored, state untouched.
  CHECK(!parser.parse_line("$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*00"));
  // Unsupported sentence type.
  CHECK(!parser.parse_line(with_checksum("GPGSV,3,1,11,03,03,111,00,04,15,270,00,06,01,010,00,13,06,292,00")));
  // Malformed coordinate minutes >= 60 is recognized but does not produce a valid fix.
  CHECK(parser.parse_line(with_checksum("GPGGA,123519,4867.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,")));
  CHECK(!parser.current_fix().valid);
}

TEST_CASE(nmea_southern_western_hemispheres_and_helpers) {
  double deg = 0.0;
  CHECK(NmeaParser::parse_coordinate("3352.000", "S", &deg));
  CHECK_NEAR(deg, -33.8666666667, 1e-9);
  CHECK(NmeaParser::parse_coordinate("07400.560", "W", &deg));
  CHECK_NEAR(deg, -74.0093333333, 1e-9);
  CHECK(!NmeaParser::parse_coordinate("", "N", &deg));
  CHECK(!NmeaParser::parse_coordinate("1234.0", "X", &deg));

  NmeaParser parser;
  const std::string gga =
      with_checksum("GPGGA,235959.999,3352.000,S,15112.000,E,1,09,1.2,10.0,M,20.0,M,,");
  CHECK(parser.parse_line(gga));
  CHECK_NEAR(parser.current_fix().position.latitude_deg, -(33.0 + 52.0 / 60.0), 1e-9);
  CHECK_NEAR(parser.current_fix().position.longitude_deg, 151.0 + 12.0 / 60.0, 1e-9);
  CHECK_EQ(parser.current_fix().utc_time_ms, 86399999);
  parser.reset();
  CHECK(!parser.current_fix().valid);
}