#include "location_sdk/nmea.hpp"

#include <array>
#include <cmath>
#include <cstdlib>
#include <vector>

namespace location_sdk {
namespace {

std::string_view trim(std::string_view s) {
  while (!s.empty() && (s.back() == '\r' || s.back() == '\n' || s.back() == ' ' || s.back() == '\t')) {
    s.remove_suffix(1);
  }
  while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
  return s;
}

bool parse_double(std::string_view field, double* out) {
  const std::string tmp(field);
  if (tmp.empty()) return false;
  char* end = nullptr;
  const double value = std::strtod(tmp.c_str(), &end);
  if (end == tmp.c_str() || *end != '\0' || !std::isfinite(value)) return false;
  *out = value;
  return true;
}

bool parse_int(std::string_view field, int* out) {
  const std::string tmp(field);
  if (tmp.empty()) return false;
  char* end = nullptr;
  const long value = std::strtol(tmp.c_str(), &end, 10);
  if (end == tmp.c_str() || *end != '\0') return false;
  *out = static_cast<int>(value);
  return true;
}

int hex_value(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  return -1;
}

bool is_talker_char(char c) { return (c >= 'A' && c <= 'Z'); }

}  // namespace

bool NmeaParser::verify_checksum(std::string_view line) {
  line = trim(line);
  if (line.size() < 6 || line.front() != '$') return false;
  const std::size_t star = line.rfind('*');
  if (star == std::string_view::npos || star + 3 != line.size()) return false;
  const int hi = hex_value(line[star + 1]);
  const int lo = hex_value(line[star + 2]);
  if (hi < 0 || lo < 0) return false;
  unsigned char checksum = 0;
  for (std::size_t i = 1; i < star; ++i) {
    checksum = static_cast<unsigned char>(checksum ^ static_cast<unsigned char>(line[i]));
  }
  const int expected = (hi << 4) | lo;
  return expected == static_cast<int>(checksum);
}

bool NmeaParser::parse_coordinate(std::string_view value, std::string_view hemisphere, double* out_deg) {
  if (value.empty() || hemisphere.empty()) return false;
  double raw = 0.0;
  if (!parse_double(value, &raw)) return false;
  const double degrees = std::floor(raw / 100.0);
  const double minutes = raw - degrees * 100.0;
  if (minutes < 0.0 || minutes >= 60.0) return false;
  double result = degrees + minutes / 60.0;
  const char hemi = hemisphere.front();
  if (hemi == 'S' || hemi == 's' || hemi == 'W' || hemi == 'w') result = -result;
  else if (hemi != 'N' && hemi != 'n' && hemi != 'E' && hemi != 'e') return false;
  *out_deg = result;
  return true;
}

bool NmeaParser::parse_utc_time(std::string_view value, int* out_ms) {
  double raw = 0.0;
  if (!parse_double(value, &raw) || raw < 0.0) return false;
  const int hours = static_cast<int>(raw / 10000.0);
  const int minutes = static_cast<int>((raw - hours * 10000.0) / 100.0);
  const double seconds = raw - hours * 10000.0 - minutes * 100.0;
  if (hours > 23 || minutes > 59 || seconds < 0.0 || seconds >= 61.0) return false;
  *out_ms = hours * 3600000 + minutes * 60000 + static_cast<int>(std::lround(seconds * 1000.0));
  return true;
}

bool NmeaParser::parse_date(std::string_view value, int32_t* out_yyyymmdd) {
  if (value.size() != 6) return false;
  int day = 0;
  int month = 0;
  int year = 0;
  if (!parse_int(value.substr(0, 2), &day) || !parse_int(value.substr(2, 2), &month) ||
      !parse_int(value.substr(4, 2), &year)) {
    return false;
  }
  if (day < 1 || day > 31 || month < 1 || month > 12) return false;
  const int full_year = year >= 80 ? 1900 + year : 2000 + year;
  *out_yyyymmdd = full_year * 10000 + month * 100 + day;
  return true;
}

bool NmeaParser::parse_line(std::string_view line) {
  line = trim(line);
  if (!verify_checksum(line)) return false;
  const std::size_t star = line.rfind('*');
  const std::string_view body = line.substr(1, star - 1);

  std::vector<std::string> fields;
  std::size_t start = 0;
  while (start <= body.size()) {
    const std::size_t comma = body.find(',', start);
    if (comma == std::string_view::npos) {
      fields.emplace_back(body.substr(start));
      break;
    }
    fields.emplace_back(body.substr(start, comma - start));
    start = comma + 1;
  }
  if (fields.empty()) return false;
  const std::string& header = fields[0];
  if (header.size() < 5 || !is_talker_char(header[0]) || !is_talker_char(header[1])) return false;
  const std::string_view talker = std::string_view(header).substr(0, 2);
  const std::string_view type = std::string_view(header).substr(2);

  // Drop the header; handler field index i corresponds to fields[i + 1].
  const std::string* args = fields.data() + 1;
  const std::size_t count = fields.size() - 1;
  if (type == "GGA") return handle_gga(args, count, talker);
  if (type == "RMC") return handle_rmc(args, count, talker);
  if (type == "GSA") return handle_gsa(args, count, talker);
  return false;
}

bool NmeaParser::handle_gga(const std::string* f, std::size_t n, std::string_view talker) {
  // GGA: 0 time, 1 lat, 2 N/S, 3 lon, 4 E/W, 5 quality, 6 sats, 7 hdop, 8 altitude, 9 M, 10 geoid, 11 M
  if (n < 9) return false;
  int time_ms = -1;
  if (parse_utc_time(trim(f[0]), &time_ms)) fix_.utc_time_ms = time_ms;

  double lat = 0.0;
  double lon = 0.0;
  const bool has_pos = parse_coordinate(trim(f[1]), trim(f[2]), &lat) &&
                       parse_coordinate(trim(f[3]), trim(f[4]), &lon);
  int quality = 0;
  if (!parse_int(trim(f[5]), &quality)) quality = 0;
  fix_.fix_quality = quality;

  int sats = 0;
  if (parse_int(trim(f[6]), &sats)) fix_.satellites = sats;
  double hdop = 99.99;
  if (parse_double(trim(f[7]), &hdop)) fix_.hdop = hdop;
  double alt = 0.0;
  if (parse_double(trim(f[8]), &alt)) fix_.altitude_m = alt;
  if (n > 10) {
    double geoid = 0.0;
    if (parse_double(trim(f[10]), &geoid)) fix_.geoid_separation_m = geoid;
  }

  if (!has_pos || quality == 0) {
    fix_.valid = false;
    return true;
  }
  fix_.position.latitude_deg = lat;
  fix_.position.longitude_deg = lon;
  fix_.position.altitude_m = fix_.altitude_m;
  fix_.valid = true;
  fix_.talker = std::string(talker);
  return true;
}

bool NmeaParser::handle_rmc(const std::string* f, std::size_t n, std::string_view talker) {
  // RMC: 0 time, 1 status, 2 lat, 3 N/S, 4 lon, 5 E/W, 6 speed knots, 7 course, 8 date, 9 magvar, 10 E/W
  if (n < 8) return false;
  int time_ms = -1;
  if (parse_utc_time(trim(f[0]), &time_ms)) fix_.utc_time_ms = time_ms;
  const std::string_view status = trim(f[1]);
  const bool active = !status.empty() && (status.front() == 'A' || status.front() == 'a');

  double lat = 0.0;
  double lon = 0.0;
  const bool has_pos = parse_coordinate(trim(f[2]), trim(f[3]), &lat) &&
                       parse_coordinate(trim(f[4]), trim(f[5]), &lon);
  double speed_knots = 0.0;
  if (parse_double(trim(f[6]), &speed_knots)) fix_.speed_mps = speed_knots * 0.514444;
  double course = 0.0;
  if (parse_double(trim(f[7]), &course)) fix_.course_deg = course;
  if (n > 8) {
    int32_t date = 0;
    if (parse_date(trim(f[8]), &date)) fix_.date_yyyymmdd = date;
  }
  if (!active) {
    fix_.valid = false;
    return true;
  }
  if (has_pos && !fix_.valid) {
    fix_.position.latitude_deg = lat;
    fix_.position.longitude_deg = lon;
    fix_.valid = true;
    fix_.talker = std::string(talker);
  }
  return true;
}

bool NmeaParser::handle_gsa(const std::string* f, std::size_t n, std::string_view talker) {
  // GSA: 0 mode, 1 fix type, 2..13 satellite ids, 14 PDOP, 15 HDOP, 16 VDOP
  if (n < 2) return false;
  int fix_type = 0;
  if (parse_int(trim(f[1]), &fix_type)) fix_.fix_dimension = fix_type;
  if (n > 14) {
    double v = 0.0;
    if (parse_double(trim(f[14]), &v)) fix_.pdop = v;
  }
  if (n > 15) {
    double v = 0.0;
    if (parse_double(trim(f[15]), &v)) fix_.hdop = v;
  }
  if (n > 16) {
    double v = 0.0;
    if (parse_double(trim(f[16]), &v)) fix_.vdop = v;
  }
  if (fix_.talker.empty()) fix_.talker = std::string(talker);
  return true;
}

}  // namespace location_sdk