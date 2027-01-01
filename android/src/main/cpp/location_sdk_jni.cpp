#include <jni.h>

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "location_sdk/c_api.h"

namespace {

std::string to_string(JNIEnv* env, jstring value) {
  if (value == nullptr) return {};
  const char* chars = env->GetStringUTFChars(value, nullptr);
  if (chars == nullptr) return {};
  std::string out(chars);
  env->ReleaseStringUTFChars(value, chars);
  return out;
}

ls_engine* as_engine(jlong handle) { return reinterpret_cast<ls_engine*>(static_cast<intptr_t>(handle)); }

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

JNIEXPORT jint JNICALL Java_com_locationsdk_NativeEngine_nativeGeofenceState(JNIEnv* env, jclass,
                                                                             jlong handle, jstring id) {
  if (handle == 0) return LS_GEOFENCE_STATE_NOT_FOUND;
  const std::string fence_id = to_string(env, id);
  return ls_engine_geofence_state(as_engine(handle), fence_id.c_str());
}

// Returns double[9]: valid, east_m, north_m, accuracy_m, lat, lon, accepted, outlier_reason, source
JNIEXPORT jdoubleArray JNICALL Java_com_locationsdk_NativeEngine_nativeIngest(
    JNIEnv* env, jclass, jlong handle, jdouble timestamp_s, jdouble lat, jdouble lon, jdouble alt,
    jdouble accuracy_m, jint source, jdouble trust) {
  constexpr jsize kSize = 9;
  jdoubleArray out = env->NewDoubleArray(kSize);
  if (out == nullptr) return nullptr;
  jdouble values[kSize] = {0};
  if (handle != 0) {
    ls_estimate est;
    std::memset(&est, 0, sizeof(est));
    if (ls_engine_ingest(as_engine(handle), timestamp_s, lat, lon, alt, accuracy_m, source, trust, &est)) {
      values[0] = static_cast<jdouble>(est.valid);
      values[1] = est.east_m;
      values[2] = est.north_m;
      values[3] = est.accuracy_m;
      values[4] = est.geo.latitude_deg;
      values[5] = est.geo.longitude_deg;
      values[6] = static_cast<jdouble>(est.measurement_accepted);
      values[7] = static_cast<jdouble>(est.outlier_reason);
      values[8] = static_cast<jdouble>(est.source);
    }
  }
  env->SetDoubleArrayRegion(out, 0, kSize, values);
  return out;
}

// Returns double[6]: type, timestamp_ms, east_m, north_m, signed_distance_m, inside_probability
// id_out receives a double[6 + id length?] No: caller passes a String[] of length 1 to receive id.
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

}  // extern "C"