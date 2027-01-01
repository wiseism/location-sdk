#include <jni.h>

#include <string>

#include "location_sdk/attendance.hpp"

namespace {

std::string jstring_to_string(JNIEnv* env, jstring value) {
  if (value == nullptr) return {};
  const char* chars = env->GetStringUTFChars(value, nullptr);
  if (chars == nullptr) return {};
  std::string out(chars);
  env->ReleaseStringUTFChars(value, chars);
  return out;
}

location_sdk::PositionSource to_source(jint source) {
  if (source < 0 || source > 6) return location_sdk::PositionSource::kUnknown;
  return static_cast<location_sdk::PositionSource>(source);
}

}  // namespace

extern "C" {

// Returns the one-line plain-text record produced by AttendanceService.
JNIEXPORT jstring JNICALL Java_com_locationsdk_demo_AttendanceNative_nativeCheckIn(
    JNIEnv* env, jclass, jdouble office_lat, jdouble office_lon, jdouble office_alt,
    jdouble radius_m, jstring office_name, jstring user_id, jdouble lat, jdouble lon, jdouble alt,
    jdouble timestamp_s, jstring timestamp_text, jdouble accuracy_m, jint source, jdouble trust,
    jint integrity_flags, jstring address_text) {
  location_sdk::AttendanceConfig config;
  config.office.latitude_deg = office_lat;
  config.office.longitude_deg = office_lon;
  config.office.altitude_m = office_alt;
  config.radius_m = radius_m;
  config.office_name = jstring_to_string(env, office_name);

  location_sdk::AttendancePunch punch;
  punch.user_id = jstring_to_string(env, user_id);
  punch.position.latitude_deg = lat;
  punch.position.longitude_deg = lon;
  punch.position.altitude_m = alt;
  punch.timestamp_s = timestamp_s;
  punch.timestamp_text = jstring_to_string(env, timestamp_text);
  punch.horizontal_accuracy_m = accuracy_m;
  punch.source = to_source(source);
  punch.trust = trust;
  punch.integrity_flags = static_cast<std::uint32_t>(integrity_flags);
  punch.address_text = jstring_to_string(env, address_text);

  const location_sdk::AttendanceService service(config);
  const location_sdk::AttendanceResult result = service.check_in(punch);
  return env->NewStringUTF(result.plain_text.c_str());
}

}  // extern "C"