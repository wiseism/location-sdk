#include <jni.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <sstream>
#include <string>
#include <vector>

#include "location_sdk/c_api.h"

namespace {

constexpr jsize kEstimateFieldCount = 17;

std::string to_string(JNIEnv* env, jstring value) {
  if (value == nullptr) return {};
  const char* chars = env->GetStringUTFChars(value, nullptr);
  if (chars == nullptr) return {};
  std::string out(chars);
  env->ReleaseStringUTFChars(value, chars);
  return out;
}

std::string format_double(double value) {
  char buffer[64];
  std::snprintf(buffer, sizeof(buffer), "%.15g", value);
  return std::string(buffer);
}

ls_engine* as_engine(jlong handle) { return reinterpret_cast<ls_engine*>(static_cast<intptr_t>(handle)); }

jdoubleArray empty_estimate_array(JNIEnv* env) { return env->NewDoubleArray(0); }

jdoubleArray make_estimate_array(JNIEnv* env, const ls_estimate* est) {
  if (env == nullptr) return nullptr;
  jdoubleArray out = env->NewDoubleArray(kEstimateFieldCount);
  if (out == nullptr) return nullptr;
  jdouble values[kEstimateFieldCount] = {0};
  if (est != nullptr) {
    values[0] = static_cast<jdouble>(est->valid);
    values[1] = est->east_m;
    values[2] = est->north_m;
    values[3] = est->accuracy_m;
    values[4] = est->geo.latitude_deg;
    values[5] = est->geo.longitude_deg;
    values[6] = static_cast<jdouble>(est->measurement_accepted);
    values[7] = static_cast<jdouble>(est->outlier_reason);
    values[8] = static_cast<jdouble>(est->source);
    values[9] = est->timestamp_s;
    values[10] = est->geo.altitude_m;
    values[11] = est->velocity_east_mps;
    values[12] = est->velocity_north_mps;
    values[13] = est->nis;
    values[14] = static_cast<jdouble>(est->outlier_rejected);
    values[15] = static_cast<jdouble>(est->kalman_gated);
    values[16] = static_cast<jdouble>(est->pdr_only);
  }
  env->SetDoubleArrayRegion(out, 0, kEstimateFieldCount, values);
  return out;
}

std::string indoor_state_line(const ls_indoor_state& state) {
  std::ostringstream os;
  os << (state.valid ? 1 : 0) << '\t' << (state.floor_known ? 1 : 0) << '\t' << state.floor
     << '\t' << state.floor_id << '\t' << (state.indoor ? 1 : 0) << '\t'
     << format_double(state.indoor_confidence) << '\t' << format_double(state.relative_altitude_m)
     << '\t' << format_double(state.pressure_hpa) << '\t' << state.source;
  return os.str();
}

}  // namespace

extern "C" {

JNIEXPORT jlong JNICALL Java_com_locationsdk_NativeEngine_nativeCreate(JNIEnv*, jclass, jdouble lat,
                                                                       jdouble lon, jdouble alt) {
  const ls_geo_point origin{lat, lon, alt};
  return reinterpret_cast<jlong>(ls_engine_create(&origin));
}

JNIEXPORT jlong JNICALL Java_com_locationsdk_NativeEngine_nativeCreateWithPlugins(
    JNIEnv* env, jclass, jdouble lat, jdouble lon, jdouble alt, jstring outlier, jstring fusion,
    jstring filter, jstring pdr, jstring geofence) {
  const ls_geo_point origin{lat, lon, alt};
  const std::string outlier_name = to_string(env, outlier);
  const std::string fusion_name = to_string(env, fusion);
  const std::string filter_name = to_string(env, filter);
  const std::string pdr_name = to_string(env, pdr);
  const std::string geofence_name = to_string(env, geofence);
  ls_engine* engine = ls_engine_create_with_plugin_names(
      &origin, nullptr, outlier_name.empty() ? nullptr : outlier_name.c_str(),
      fusion_name.empty() ? nullptr : fusion_name.c_str(),
      filter_name.empty() ? nullptr : filter_name.c_str(),
      pdr_name.empty() ? nullptr : pdr_name.c_str(),
      geofence_name.empty() ? nullptr : geofence_name.c_str());
  return reinterpret_cast<jlong>(engine);
}

JNIEXPORT jlong JNICALL Java_com_locationsdk_NativeEngine_nativeCreateWithConfig(
    JNIEnv* env, jclass, jdouble lat, jdouble lon, jdouble alt, jboolean enable_pdr,
    jdouble fusion_window_s, jdouble gnss_gap_pdr_after_s, jstring outlier, jstring fusion,
    jstring filter, jstring pdr, jstring geofence) {
  const ls_geo_point origin{lat, lon, alt};
  ls_engine_config config{};
  config.enable_pdr = enable_pdr ? 1 : 0;
  config.fusion_window_s = fusion_window_s;
  config.gnss_gap_pdr_after_s = gnss_gap_pdr_after_s;
  const std::string outlier_name = to_string(env, outlier);
  const std::string fusion_name = to_string(env, fusion);
  const std::string filter_name = to_string(env, filter);
  const std::string pdr_name = to_string(env, pdr);
  const std::string geofence_name = to_string(env, geofence);
  ls_engine* engine = ls_engine_create_with_plugin_names(
      &origin, &config, outlier_name.empty() ? nullptr : outlier_name.c_str(),
      fusion_name.empty() ? nullptr : fusion_name.c_str(),
      filter_name.empty() ? nullptr : filter_name.c_str(),
      pdr_name.empty() ? nullptr : pdr_name.c_str(),
      geofence_name.empty() ? nullptr : geofence_name.c_str());
  return reinterpret_cast<jlong>(engine);
}

JNIEXPORT jstring JNICALL Java_com_locationsdk_NativeEngine_nativeVersion(JNIEnv* env, jclass) {
  return env->NewStringUTF(ls_version());
}

JNIEXPORT jstring JNICALL Java_com_locationsdk_NativeEngine_nativeDefaultPlugins(JNIEnv* env, jclass) {
  std::string names;
  for (int category = LS_ALGORITHM_OUTLIER; category <= LS_ALGORITHM_GEOFENCE; ++category) {
    const char* name = ls_algorithm_default_name(category);
    if (name == nullptr) return env->NewStringUTF("");
    if (category != LS_ALGORITHM_OUTLIER) names += '\n';
    names += name;
  }
  return env->NewStringUTF(names.c_str());
}

JNIEXPORT jstring JNICALL Java_com_locationsdk_NativeEngine_nativeLastError(JNIEnv* env, jclass) {
  const char* message = ls_last_error();
  return env->NewStringUTF(message == nullptr ? "" : message);
}

JNIEXPORT jstring JNICALL Java_com_locationsdk_NativeEngine_nativeAlgorithmCatalog(JNIEnv* env, jclass) {
  std::string catalog;
  const int count = ls_algorithm_count();
  if (count > 0) {
    std::vector<ls_algorithm_info> infos(static_cast<std::size_t>(count));
    const int written = ls_algorithm_list(infos.data(), count);
    for (int i = 0; i < written; ++i) {
      const ls_algorithm_info& info = infos[static_cast<std::size_t>(i)];
      catalog += std::to_string(info.category);
      catalog += '\t';
      catalog += info.name;
      catalog += '\t';
      catalog += info.description;
      catalog += '\t';
      catalog += info.is_default != 0 ? "1" : "0";
      catalog += '\n';
    }
  }
  return env->NewStringUTF(catalog.c_str());
}

JNIEXPORT jstring JNICALL Java_com_locationsdk_NativeEngine_nativePluginNames(JNIEnv* env, jclass,
                                                                              jlong handle) {
  if (handle == 0) return env->NewStringUTF("");
  std::string names;
  for (int category = LS_ALGORITHM_OUTLIER; category <= LS_ALGORITHM_GEOFENCE; ++category) {
    char buffer[64] = {0};
    if (!ls_engine_plugin_name(as_engine(handle), category, buffer, sizeof(buffer))) {
      return env->NewStringUTF("");
    }
    if (category != LS_ALGORITHM_OUTLIER) names += '\n';
    names += buffer;
  }
  return env->NewStringUTF(names.c_str());
}

JNIEXPORT void JNICALL Java_com_locationsdk_NativeEngine_nativeDestroy(JNIEnv*, jclass, jlong handle) {
  ls_engine_destroy(as_engine(handle));
}

JNIEXPORT void JNICALL Java_com_locationsdk_NativeEngine_nativeReset(JNIEnv*, jclass, jlong handle) {
  if (handle != 0) ls_engine_reset(as_engine(handle));
}

JNIEXPORT jboolean JNICALL Java_com_locationsdk_NativeEngine_nativeAddCircleFence(
    JNIEnv* env, jclass, jlong handle, jstring id, jdouble cx, jdouble cy, jdouble radius,
    jlong min_dwell_ms, jlong exit_grace_ms, jdouble enter_margin_m, jdouble exit_margin_m) {
  if (handle == 0) return JNI_FALSE;
  const std::string fence_id = to_string(env, id);
  const int ok = ls_engine_add_circle_geofence(as_engine(handle), fence_id.c_str(), ls_vec2{cx, cy},
                                              radius, min_dwell_ms, exit_grace_ms, enter_margin_m,
                                              exit_margin_m);
  return ok ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_com_locationsdk_NativeEngine_nativeAddPolygonFence(
    JNIEnv* env, jclass, jlong handle, jstring id, jdoubleArray coordinates, jlong min_dwell_ms,
    jlong exit_grace_ms, jdouble enter_margin_m, jdouble exit_margin_m) {
  if (handle == 0 || coordinates == nullptr) return JNI_FALSE;
  const jsize len = env->GetArrayLength(coordinates);
  if (len < 6 || len % 2 != 0) return JNI_FALSE;
  jdouble* values = env->GetDoubleArrayElements(coordinates, nullptr);
  if (values == nullptr) return JNI_FALSE;
  std::vector<ls_vec2> vertices;
  vertices.reserve(static_cast<std::size_t>(len / 2));
  for (jsize i = 0; i < len; i += 2) vertices.push_back(ls_vec2{values[i], values[i + 1]});
  env->ReleaseDoubleArrayElements(coordinates, values, JNI_ABORT);
  const std::string fence_id = to_string(env, id);
  const int ok = ls_engine_add_polygon_geofence(as_engine(handle), fence_id.c_str(), vertices.data(),
                                               static_cast<int>(vertices.size()), min_dwell_ms,
                                               exit_grace_ms, enter_margin_m, exit_margin_m);
  return ok ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_com_locationsdk_NativeEngine_nativeRemoveFence(
    JNIEnv* env, jclass, jlong handle, jstring id) {
  if (handle == 0) return JNI_FALSE;
  const std::string fence_id = to_string(env, id);
  return ls_engine_remove_geofence(as_engine(handle), fence_id.c_str()) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jint JNICALL Java_com_locationsdk_NativeEngine_nativeGeofenceState(JNIEnv* env, jclass,
                                                                             jlong handle, jstring id) {
  if (handle == 0) return LS_GEOFENCE_STATE_NOT_FOUND;
  const std::string fence_id = to_string(env, id);
  return ls_engine_geofence_state(as_engine(handle), fence_id.c_str());
}

JNIEXPORT jdoubleArray JNICALL Java_com_locationsdk_NativeEngine_nativeIngest(
    JNIEnv* env, jclass, jlong handle, jdouble timestamp_s, jdouble lat, jdouble lon, jdouble alt,
    jdouble accuracy_m, jint source, jdouble trust) {
  if (handle == 0) return empty_estimate_array(env);
  ls_estimate est;
  std::memset(&est, 0, sizeof(est));
  if (!ls_engine_ingest(as_engine(handle), timestamp_s, lat, lon, alt, accuracy_m, source, trust, &est)) {
    return empty_estimate_array(env);
  }
  return make_estimate_array(env, &est);
}

JNIEXPORT jdoubleArray JNICALL Java_com_locationsdk_NativeEngine_nativeIngestNmea(
    JNIEnv* env, jclass, jlong handle, jstring line, jdouble timestamp_s) {
  if (handle == 0 || line == nullptr) return empty_estimate_array(env);
  const std::string nmea_line = to_string(env, line);
  ls_estimate est;
  std::memset(&est, 0, sizeof(est));
  if (!ls_engine_ingest_nmea(as_engine(handle), nmea_line.c_str(), timestamp_s, &est)) {
    return empty_estimate_array(env);
  }
  return make_estimate_array(env, &est);
}

JNIEXPORT jdoubleArray JNICALL Java_com_locationsdk_NativeEngine_nativeIngestImu(
    JNIEnv* env, jclass, jlong handle, jdouble timestamp_s, jdouble ax, jdouble ay, jdouble az,
    jdouble gx, jdouble gy, jdouble gz) {
  if (handle == 0) return empty_estimate_array(env);
  ls_estimate est;
  std::memset(&est, 0, sizeof(est));
  if (!ls_engine_ingest_imu(as_engine(handle), timestamp_s, ax, ay, az, gx, gy, gz, &est)) {
    return empty_estimate_array(env);
  }
  return make_estimate_array(env, &est);
}

// Legacy single-event API: double[6] plus id in id_holder[0].
JNIEXPORT jdoubleArray JNICALL Java_com_locationsdk_NativeEngine_nativePollEvent(
    JNIEnv* env, jclass, jlong handle, jobjectArray id_holder) {
  constexpr jsize kSize = 6;
  jdoubleArray out = env->NewDoubleArray(kSize);
  if (out == nullptr) return nullptr;
  jdouble values[kSize] = {0};
  if (handle != 0) {
    ls_geofence_event ev;
    if (ls_engine_poll_geofence_events(as_engine(handle), &ev, 1) == 1) {
      values[0] = static_cast<jdouble>(ev.type);
      values[1] = static_cast<jdouble>(ev.timestamp_ms);
      values[2] = ev.east_m;
      values[3] = ev.north_m;
      values[4] = ev.signed_distance_m;
      values[5] = ev.inside_probability;
      if (id_holder != nullptr && env->GetArrayLength(id_holder) >= 1) {
        jstring id = env->NewStringUTF(ev.geofence_id);
        env->SetObjectArrayElement(id_holder, 0, id);
        env->DeleteLocalRef(id);
      }
    }
  }
  env->SetDoubleArrayRegion(out, 0, kSize, values);
  return out;
}

// Unified event batch API: each element is
// type\ttimestamp_ms\teast_m\tnorth_m\tsigned_distance_m\tinside_probability\tinside_duration_ms\tid
JNIEXPORT jobjectArray JNICALL Java_com_locationsdk_NativeEngine_nativePollEvents(
    JNIEnv* env, jclass, jlong handle, jint max_events) {
  jclass string_class = env->FindClass("java/lang/String");
  if (handle == 0 || max_events <= 0) {
    return env->NewObjectArray(0, string_class, nullptr);
  }
  std::vector<ls_geofence_event> events(static_cast<std::size_t>(max_events));
  const int count = ls_engine_poll_geofence_events(as_engine(handle), events.data(), max_events);
  jobjectArray out = env->NewObjectArray(count, string_class, nullptr);
  for (int i = 0; i < count; ++i) {
    const ls_geofence_event& ev = events[static_cast<std::size_t>(i)];
    std::ostringstream os;
    os << ev.type << '\t' << ev.timestamp_ms << '\t' << ev.east_m << '\t' << ev.north_m << '\t'
       << ev.signed_distance_m << '\t' << ev.inside_probability << '\t' << ev.inside_duration_ms
       << '\t' << ev.geofence_id;
    const std::string line = os.str();
    jstring item = env->NewStringUTF(line.c_str());
    env->SetObjectArrayElement(out, i, item);
    env->DeleteLocalRef(item);
  }
  return out;
}

// Returns String[15]:
// success, status, reason, user_id, timestamp, address, office_name,
// distance_m, radius_m, accuracy_m, latitude_deg, longitude_deg, altitude_m,
// integrity, plain_text
JNIEXPORT jobjectArray JNICALL Java_com_locationsdk_NativeEngine_nativeAttendanceCheckIn(
    JNIEnv* env, jclass, jdouble office_lat, jdouble office_lon, jdouble office_alt,
    jdouble radius_m, jstring office_name, jstring user_id, jdouble lat, jdouble lon, jdouble alt,
    jdouble timestamp_s, jstring timestamp_text, jdouble accuracy_m, jint source, jdouble trust,
    jint integrity_flags, jstring address_text) {
  jclass string_class = env->FindClass("java/lang/String");
  const ls_geo_point office{office_lat, office_lon, office_alt};
  const ls_geo_point position{lat, lon, alt};
  const std::string office_name_str = to_string(env, office_name);
  const std::string user_id_str = to_string(env, user_id);
  const std::string timestamp_text_str = to_string(env, timestamp_text);
  const std::string address_text_str = to_string(env, address_text);
  ls_attendance_result raw;
  std::memset(&raw, 0, sizeof(raw));
  const int ok = ls_attendance_check_in_ex(
      &office, office_name_str.c_str(), radius_m, user_id_str.c_str(), &position, timestamp_s,
      timestamp_text_str.c_str(), accuracy_m, source, trust, integrity_flags,
      address_text_str.c_str(), &raw);
  if (!ok) return env->NewObjectArray(0, string_class, nullptr);

  std::string fields[15];
  fields[0] = raw.success != 0 ? "1" : "0";
  fields[1] = raw.status;
  fields[2] = raw.reason;
  fields[3] = raw.user_id;
  fields[4] = raw.timestamp;
  fields[5] = raw.address;
  fields[6] = raw.office_name;
  fields[7] = format_double(raw.distance_m);
  fields[8] = format_double(raw.radius_m);
  fields[9] = format_double(raw.accuracy_m);
  fields[10] = format_double(raw.latitude_deg);
  fields[11] = format_double(raw.longitude_deg);
  fields[12] = format_double(raw.altitude_m);
  fields[13] = raw.integrity;
  fields[14] = raw.plain_text;

  jobjectArray out = env->NewObjectArray(15, string_class, nullptr);
  for (int i = 0; i < 15; ++i) {
    jstring item = env->NewStringUTF(fields[i].c_str());
    env->SetObjectArrayElement(out, i, item);
    env->DeleteLocalRef(item);
  }
  return out;
}

JNIEXPORT jstring JNICALL Java_com_locationsdk_NativeEngine_nativeDefaultPluginsV2(JNIEnv* env,
                                                                                 jclass) {
  std::string names;
  for (int category = LS_ALGORITHM_OUTLIER; category <= LS_ALGORITHM_INDOOR; ++category) {
    const char* name = ls_algorithm_default_name(category);
    if (name == nullptr) return env->NewStringUTF("");
    if (category != LS_ALGORITHM_OUTLIER) names += '\n';
    names += name;
  }
  return env->NewStringUTF(names.c_str());
}

JNIEXPORT jstring JNICALL Java_com_locationsdk_NativeEngine_nativePluginNamesV2(
    JNIEnv* env, jclass, jlong handle) {
  if (handle == 0) return env->NewStringUTF("");
  std::string names;
  for (int category = LS_ALGORITHM_OUTLIER; category <= LS_ALGORITHM_INDOOR; ++category) {
    char buffer[64] = {0};
    if (!ls_engine_plugin_name(as_engine(handle), category, buffer, sizeof(buffer))) {
      return env->NewStringUTF("");
    }
    if (category != LS_ALGORITHM_OUTLIER) names += '\n';
    names += buffer;
  }
  return env->NewStringUTF(names.c_str());
}

JNIEXPORT jlong JNICALL Java_com_locationsdk_NativeEngine_nativeCreateWithExtendedConfig(
    JNIEnv* env, jclass, jdouble lat, jdouble lon, jdouble alt, jboolean enable_pdr,
    jdouble fusion_window_s, jdouble gnss_gap_pdr_after_s, jstring outlier, jstring fusion,
    jstring filter, jstring pdr, jstring geofence, jstring correction, jstring source_policy,
    jstring indoor, jdouble correction_east_m, jdouble correction_north_m,
    jdouble correction_up_m, jdouble correction_accuracy_scale, jdouble source_fallback_after_s,
    jdouble source_network_trust_scale, jdouble source_network_accuracy_scale,
    jboolean allow_network_sources, jdouble indoor_reference_pressure_hpa,
    jdouble indoor_floor_height_m, jdouble indoor_pressure_hysteresis_hpa) {
  const ls_geo_point origin{lat, lon, alt};
  const std::string outlier_s = to_string(env, outlier);
  const std::string fusion_s = to_string(env, fusion);
  const std::string filter_s = to_string(env, filter);
  const std::string pdr_s = to_string(env, pdr);
  const std::string geofence_s = to_string(env, geofence);
  const std::string correction_s = to_string(env, correction);
  const std::string source_policy_s = to_string(env, source_policy);
  const std::string indoor_s = to_string(env, indoor);
  ls_extended_engine_config config{};
  config.base.enable_pdr = enable_pdr ? 1 : 0;
  config.base.fusion_window_s = fusion_window_s;
  config.base.gnss_gap_pdr_after_s = gnss_gap_pdr_after_s;
  config.outlier = outlier_s.empty() ? nullptr : outlier_s.c_str();
  config.fusion = fusion_s.empty() ? nullptr : fusion_s.c_str();
  config.filter = filter_s.empty() ? nullptr : filter_s.c_str();
  config.pdr = pdr_s.empty() ? nullptr : pdr_s.c_str();
  config.geofence = geofence_s.empty() ? nullptr : geofence_s.c_str();
  config.correction = correction_s.empty() ? nullptr : correction_s.c_str();
  config.source_policy = source_policy_s.empty() ? nullptr : source_policy_s.c_str();
  config.indoor = indoor_s.empty() ? nullptr : indoor_s.c_str();
  config.correction_east_m = correction_east_m;
  config.correction_north_m = correction_north_m;
  config.correction_up_m = correction_up_m;
  config.correction_accuracy_scale = correction_accuracy_scale;
  config.source_fallback_after_s = source_fallback_after_s;
  config.source_network_trust_scale = source_network_trust_scale;
  config.source_network_accuracy_scale = source_network_accuracy_scale;
  config.allow_network_sources = allow_network_sources ? 1 : 0;
  config.indoor_reference_pressure_hpa = indoor_reference_pressure_hpa;
  config.indoor_floor_height_m = indoor_floor_height_m;
  config.indoor_pressure_hysteresis_hpa = indoor_pressure_hysteresis_hpa;
  return reinterpret_cast<jlong>(ls_engine_create_ex(&origin, &config));
}

JNIEXPORT jboolean JNICALL Java_com_locationsdk_NativeEngine_nativeSetCorrection(
    JNIEnv*, jclass, jlong handle, jdouble east_m, jdouble north_m, jdouble up_m,
    jdouble accuracy_scale) {
  if (handle == 0) return JNI_FALSE;
  return ls_engine_set_correction(as_engine(handle), east_m, north_m, up_m, accuracy_scale)
             ? JNI_TRUE
             : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_com_locationsdk_NativeEngine_nativeSetSourcePolicy(
    JNIEnv*, jclass, jlong handle, jdouble fallback_after_s, jdouble network_trust_scale,
    jdouble network_accuracy_scale, jboolean allow_network_sources) {
  if (handle == 0) return JNI_FALSE;
  return ls_engine_set_source_policy(as_engine(handle), fallback_after_s, network_trust_scale,
                                     network_accuracy_scale, allow_network_sources ? 1 : 0)
             ? JNI_TRUE
             : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_com_locationsdk_NativeEngine_nativeCalibrateBarometer(
    JNIEnv*, jclass, jlong handle, jdouble reference_pressure_hpa) {
  if (handle == 0) return JNI_FALSE;
  return ls_engine_calibrate_barometer(as_engine(handle), reference_pressure_hpa) ? JNI_TRUE
                                                                                 : JNI_FALSE;
}

JNIEXPORT jstring JNICALL Java_com_locationsdk_NativeEngine_nativeIngestBarometer(
    JNIEnv* env, jclass, jlong handle, jdouble timestamp_s, jdouble pressure_hpa, jint indoor_hint) {
  ls_indoor_state state{};
  if (handle == 0 ||
      !ls_engine_ingest_barometer(as_engine(handle), timestamp_s, pressure_hpa, indoor_hint, &state)) {
    return nullptr;
  }
  const std::string line = indoor_state_line(state);
  return env->NewStringUTF(line.c_str());
}

JNIEXPORT jstring JNICALL Java_com_locationsdk_NativeEngine_nativeIndoorState(
    JNIEnv* env, jclass, jlong handle) {
  if (handle == 0) return nullptr;
  ls_indoor_state state{};
  if (!ls_engine_indoor_state(as_engine(handle), &state)) return nullptr;
  const std::string line = indoor_state_line(state);
  return env->NewStringUTF(line.c_str());
}

JNIEXPORT jstring JNICALL Java_com_locationsdk_NativeEngine_nativeIngestFingerprint(
    JNIEnv* env, jclass, jlong handle, jdouble timestamp_s, jstring fingerprint_key) {
  if (handle == 0) return nullptr;
  const std::string key = to_string(env, fingerprint_key);
  ls_indoor_state state{};
  if (!ls_engine_ingest_fingerprint(as_engine(handle), timestamp_s,
                                    key.empty() ? nullptr : key.c_str(), &state)) {
    return nullptr;
  }
  const std::string line = indoor_state_line(state);
  return env->NewStringUTF(line.c_str());
}

// Returns "allowed\triskScore\tobservedFlags\tblockingFlags\tintegrity\treason".
JNIEXPORT jstring JNICALL Java_com_locationsdk_NativeEngine_nativeIntegrityEvaluate(
    JNIEnv* env, jclass, jint integrity_flags, jdouble trust, jboolean gnss_wifi_imu_consistent,
    jboolean server_time_verified, jdouble min_trust, jint blocking_flags, jstring algorithm_name) {
  ls_integrity_decision decision{};
  const std::string name = to_string(env, algorithm_name);
  if (!ls_integrity_evaluate_ex(integrity_flags, trust,
                                gnss_wifi_imu_consistent ? 1 : 0,
                                server_time_verified ? 1 : 0, min_trust, blocking_flags,
                                name.empty() ? nullptr : name.c_str(), &decision)) {
    return nullptr;
  }
  std::ostringstream os;
  os << (decision.allowed ? 1 : 0) << '\t' << format_double(decision.risk_score) << '\t'
     << decision.observed_flags << '\t' << decision.blocking_flags << '\t' << decision.integrity
     << '\t' << decision.reason;
  const std::string line = os.str();
  return env->NewStringUTF(line.c_str());
}

// Returns String[16]: same layout as nativeAttendanceCheckIn plus integrity_risk_score at [15].
JNIEXPORT jobjectArray JNICALL Java_com_locationsdk_NativeEngine_nativeAttendanceCheckInEx2(
    JNIEnv* env, jclass, jdouble office_lat, jdouble office_lon, jdouble office_alt,
    jdouble radius_m, jstring office_name, jstring user_id, jdouble lat, jdouble lon, jdouble alt,
    jdouble timestamp_s, jstring timestamp_text, jdouble accuracy_m, jint source, jdouble trust,
    jint integrity_flags, jboolean gnss_wifi_imu_consistent, jboolean server_time_verified,
    jstring address_text, jstring integrity_algorithm) {
  jclass string_class = env->FindClass("java/lang/String");
  const ls_geo_point office{office_lat, office_lon, office_alt};
  const ls_geo_point position{lat, lon, alt};
  const std::string office_name_str = to_string(env, office_name);
  const std::string user_id_str = to_string(env, user_id);
  const std::string timestamp_text_str = to_string(env, timestamp_text);
  const std::string address_text_str = to_string(env, address_text);
  const std::string algorithm_str = to_string(env, integrity_algorithm);
  ls_attendance_result raw;
  std::memset(&raw, 0, sizeof(raw));
  const int ok = ls_attendance_check_in_ex2(
      &office, office_name_str.c_str(), radius_m, user_id_str.c_str(), &position, timestamp_s,
      timestamp_text_str.c_str(), accuracy_m, source, trust, integrity_flags,
      gnss_wifi_imu_consistent ? 1 : 0, server_time_verified ? 1 : 0,
      address_text_str.empty() ? nullptr : address_text_str.c_str(),
      algorithm_str.empty() ? nullptr : algorithm_str.c_str(), &raw);
  if (!ok) return env->NewObjectArray(0, string_class, nullptr);

  std::string fields[16];
  fields[0] = raw.success != 0 ? "1" : "0";
  fields[1] = raw.status;
  fields[2] = raw.reason;
  fields[3] = raw.user_id;
  fields[4] = raw.timestamp;
  fields[5] = raw.address;
  fields[6] = raw.office_name;
  fields[7] = format_double(raw.distance_m);
  fields[8] = format_double(raw.radius_m);
  fields[9] = format_double(raw.accuracy_m);
  fields[10] = format_double(raw.latitude_deg);
  fields[11] = format_double(raw.longitude_deg);
  fields[12] = format_double(raw.altitude_m);
  fields[13] = raw.integrity;
  fields[14] = raw.plain_text;
  fields[15] = format_double(raw.integrity_risk_score);

  jobjectArray out = env->NewObjectArray(16, string_class, nullptr);
  for (int i = 0; i < 16; ++i) {
    jstring item = env->NewStringUTF(fields[i].c_str());
    env->SetObjectArrayElement(out, i, item);
    env->DeleteLocalRef(item);
  }
  return out;
}

}  // extern "C"
