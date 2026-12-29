#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "location_sdk/types.hpp"

namespace location_sdk {

/// Parsed GNSS state aggregated from NMEA-0183 sentences.
struct NmeaFix {
  bool valid = false;
  GeoPoint position;
  double altitude_m = 0.0;          ///< orthometric height above MSL (GGA field 9)
  double geoid_separation_m = 0.0;  ///< geoid undulation (GGA field 11)
  double hdop = 99.99;
  double pdop = 99.99;
  double vdop = 99.99;
  double speed_mps = 0.0;  ///< ground speed (RMC, converted from knots)
  double course_deg = 0.0; ///< track angle in degrees true (RMC)
  int fix_quality = 0;     ///< 0 invalid, 1 SPS, 2 DGPS, 4 RTK fixed, 5 RTK float, 6 estimated
  int satellites = 0;      ///< satellites used in solution (GGA field 7)
  int fix_dimension = 0;   ///< GSA fix type: 1 none, 2 2D, 3 3D
  int utc_time_ms = -1;    ///< time of day in milliseconds, -1 if unknown
  int32_t date_yyyymmdd = 0;
  std::string talker;      ///< e.g. "GN", "GP", "GB", "BD"
};

/// Incremental NMEA-0183 parser. Feed line by line; keeps latest merged fix.
class NmeaParser {
 public:
  /// Verify `*HH` XOR checksum of a full sentence (`$...*HH`).
  static bool verify_checksum(std::string_view line);

  /// Parse one sentence. Returns true when checksum is valid and the sentence
  /// type is supported (GGA/RMC/GSA). State is updated in place.
  bool parse_line(std::string_view line);

  const NmeaFix& current_fix() const noexcept { return fix_; }
  void reset() noexcept { fix_ = NmeaFix{}; }

  /// Convert NMEA ddmm.mmmm + hemisphere to signed decimal degrees.
  static bool parse_coordinate(std::string_view value, std::string_view hemisphere, double* out_deg);
  /// Convert hhmmss.sss to milliseconds of day.
  static bool parse_utc_time(std::string_view value, int* out_ms);
  /// Convert ddmmyy to yyyymmdd.
  static bool parse_date(std::string_view value, int32_t* out_yyyymmdd);

 private:
  bool handle_gga(const std::string* fields, std::size_t count, std::string_view talker);
  bool handle_rmc(const std::string* fields, std::size_t count, std::string_view talker);
  bool handle_gsa(const std::string* fields, std::size_t count, std::string_view talker);

  NmeaFix fix_;
};

}  // namespace location_sdk