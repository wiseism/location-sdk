#include <cmath>
#include <cstdlib>
#include <ctime>
#include <iostream>
#include <string>

#include "location_sdk/attendance.hpp"

namespace {
using namespace location_sdk;

void print_usage() {
  std::cout
      << "Usage: attendance_cli --office-lat <deg> --office-lon <deg> --radius-m <m>\n"
         "                      --user-id <id> --lat <deg> --lon <deg> [options]\n"
         "Options:\n"
         "  --office-alt <m>        Office altitude (default 0)\n"
         "  --office-name <name>    Office label recorded in plain text\n"
         "  --alt <m>               User altitude (default 0)\n"
         "  --accuracy-m <m>        Horizontal accuracy 1-sigma in meters (default 10)\n"
         "  --source <name>         gnss|wifi|cell|bluetooth|pdr|fused|unknown (default gnss)\n"
         "  --trust <0..1>          Source trust factor (default 1.0)\n"
         "  --time <text>           Punch time text, e.g. 2026-12-29T10:15:30+08:00\n"
         "  --timestamp-s <sec>     Unix timestamp seconds (default: now when --time omitted)\n"
         "  --log <path>            Append plain-text record to file\n"
         "  --help                  Show this help\n";
}

bool parse_double(const std::string& text, double& value) {
  try {
    std::size_t consumed = 0;
    const double parsed = std::stod(text, &consumed);
    if (consumed != text.size() || !std::isfinite(parsed)) {
      return false;
    }
    value = parsed;
    return true;
  } catch (...) {
    return false;
  }
}

bool parse_source(const std::string& text, PositionSource& source) {
  if (text == "gnss") {
    source = PositionSource::kGnss;
  } else if (text == "wifi") {
    source = PositionSource::kWifi;
  } else if (text == "cell") {
    source = PositionSource::kCell;
  } else if (text == "bluetooth") {
    source = PositionSource::kBluetooth;
  } else if (text == "pdr") {
    source = PositionSource::kPdr;
  } else if (text == "fused") {
    source = PositionSource::kFused;
  } else if (text == "unknown") {
    source = PositionSource::kUnknown;
  } else {
    return false;
  }
  return true;
}
}  // namespace

int main(int argc, char** argv) {
  AttendanceConfig config;
  config.office.altitude_m = 0.0;
  config.radius_m = 50.0;
  AttendancePunch punch;
  punch.position.altitude_m = 0.0;
  punch.horizontal_accuracy_m = 10.0;
  punch.source = PositionSource::kGnss;
  punch.trust = 1.0;

  bool has_office_lat = false;
  bool has_office_lon = false;
  bool has_user_id = false;
  bool has_lat = false;
  bool has_lon = false;
  bool has_time_text = false;
  bool has_timestamp_s = false;
  std::string log_path;

  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    auto next = [&](std::string& out) -> bool {
      if (i + 1 >= argc) {
        std::cerr << "Missing value for " << arg << "\n";
        return false;
      }
      out = argv[++i];
      return true;
    };
    std::string value;
    if (arg == "--help" || arg == "-h") {
      print_usage();
      return 0;
    } else if (arg == "--office-lat") {
      if (!next(value) || !parse_double(value, config.office.latitude_deg)) return 2;
      has_office_lat = true;
    } else if (arg == "--office-lon") {
      if (!next(value) || !parse_double(value, config.office.longitude_deg)) return 2;
      has_office_lon = true;
    } else if (arg == "--office-alt") {
      if (!next(value) || !parse_double(value, config.office.altitude_m)) return 2;
    } else if (arg == "--office-name") {
      if (!next(value)) return 2;
      config.office_name = value;
    } else if (arg == "--radius-m") {
      if (!next(value) || !parse_double(value, config.radius_m)) return 2;
    } else if (arg == "--user-id") {
      if (!next(value)) return 2;
      punch.user_id = value;
      has_user_id = true;
    } else if (arg == "--lat") {
      if (!next(value) || !parse_double(value, punch.position.latitude_deg)) return 2;
      has_lat = true;
    } else if (arg == "--lon") {
      if (!next(value) || !parse_double(value, punch.position.longitude_deg)) return 2;
      has_lon = true;
    } else if (arg == "--alt") {
      if (!next(value) || !parse_double(value, punch.position.altitude_m)) return 2;
    } else if (arg == "--accuracy-m") {
      if (!next(value) || !parse_double(value, punch.horizontal_accuracy_m)) return 2;
    } else if (arg == "--source") {
      if (!next(value) || !parse_source(value, punch.source)) return 2;
    } else if (arg == "--trust") {
      if (!next(value) || !parse_double(value, punch.trust)) return 2;
    } else if (arg == "--time") {
      if (!next(value)) return 2;
      punch.timestamp_text = value;
      has_time_text = true;
    } else if (arg == "--timestamp-s") {
      if (!next(value) || !parse_double(value, punch.timestamp_s)) return 2;
      has_timestamp_s = true;
    } else if (arg == "--log") {
      if (!next(value)) return 2;
      log_path = value;
    } else {
      std::cerr << "Unknown argument: " << arg << "\n";
      print_usage();
      return 2;
    }
  }

  if (!has_office_lat || !has_office_lon || !has_user_id || !has_lat || !has_lon) {
    std::cerr << "Missing required arguments: --office-lat --office-lon --user-id --lat --lon\n";
    print_usage();
    return 2;
  }
  if (!has_timestamp_s && !has_time_text) {
    punch.timestamp_s = static_cast<double>(std::time(nullptr));
  } else if (!has_timestamp_s) {
    punch.timestamp_s = 0.0;
  }

  const AttendanceService service(config);
  const AttendanceResult result = service.check_in(punch);
  const std::string line = format_attendance_record(result);
  std::cout << line << "\n";
  if (!log_path.empty() && !append_attendance_record(log_path, result)) {
    std::cerr << "Failed to append attendance record to: " << log_path << "\n";
    return 3;
  }
  if (result.status == "INVALID_CONFIG" || result.status == "INVALID_REQUEST") {
    return 2;
  }
  return 0;
}