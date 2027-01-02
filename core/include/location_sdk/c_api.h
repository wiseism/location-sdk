#ifndef LOCATION_SDK_C_API_H
#define LOCATION_SDK_C_API_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/// Opaque engine handle.
typedef struct ls_engine ls_engine;

typedef struct ls_geo_point {
  double latitude_deg;
  double longitude_deg;
  double altitude_m;
} ls_geo_point;

typedef struct ls_vec2 {
  double x;  ///< East, meters
  double y;  ///< North, meters
} ls_vec2;

/// Source enum values (mirrors location_sdk::PositionSource).
enum ls_position_source {
  LS_SOURCE_UNKNOWN = 0,
  LS_SOURCE_GNSS = 1,
  LS_SOURCE_WIFI = 2,
  LS_SOURCE_CELL = 3,
  LS_SOURCE_BLUETOOTH = 4,
  LS_SOURCE_PDR = 5,
  LS_SOURCE_FUSED = 6
};

/// Outlier reason enum values (mirrors location_sdk::OutlierReason).
enum ls_outlier_reason {
  LS_OUTLIER_NONE = 0,
  LS_OUTLIER_NON_FINITE = 1,
  LS_OUTLIER_INVALID_ACCURACY = 2,
  LS_OUTLIER_IMPLIED_SPEED = 3,
  LS_OUTLIER_JUMP = 4,
  LS_OUTLIER_HAMPEL = 5
};

typedef struct ls_engine_config {
  int enable_pdr;              ///< 0/1
  double fusion_window_s;      ///< <= 0 uses default 0.75
  double gnss_gap_pdr_after_s; ///< <= 0 uses default 3.0
} ls_engine_config;

typedef struct ls_estimate {
  int valid;
  double timestamp_s;
  ls_geo_point geo;
  double east_m;
  double north_m;
  double velocity_east_mps;
  double velocity_north_mps;
  double accuracy_m;
  double nis;
  int measurement_accepted;
  int outlier_rejected;
  int outlier_reason;
  int kalman_gated;
  int pdr_only;
  int source;
} ls_estimate;

typedef struct ls_geofence_event {
  char geofence_id[64];
  int type;  ///< 0 none, 1 entered, 2 exited (ls_geofence_event_type)
  int64_t timestamp_ms;
  double east_m;
  double north_m;
  double signed_distance_m;
  double inside_probability;
  int64_t inside_duration_ms;
} ls_geofence_event;

enum ls_geofence_event_type {
  LS_GEOFENCE_EVENT_NONE = 0,
  LS_GEOFENCE_EVENT_ENTERED = 1,
  LS_GEOFENCE_EVENT_EXITED = 2
};

enum ls_geofence_state {
  LS_GEOFENCE_STATE_UNKNOWN = 0,
  LS_GEOFENCE_STATE_OUTSIDE = 1,
  LS_GEOFENCE_STATE_INSIDE = 2,
  LS_GEOFENCE_STATE_NOT_FOUND = -1
};

/// Returns library version string, e.g. "0.4.0".
const char* ls_version(void);

/// Returns a thread-local diagnostic for the last failed call. Empty on success.
const char* ls_last_error(void);

/// Algorithm plugin categories (mirrors location_sdk::AlgorithmCategory).
enum ls_algorithm_category {
  LS_ALGORITHM_OUTLIER = 0,
  LS_ALGORITHM_FUSION = 1,
  LS_ALGORITHM_FILTER = 2,
  LS_ALGORITHM_PDR = 3,
  LS_ALGORITHM_GEOFENCE = 4,
  LS_ALGORITHM_CORRECTION = 5,
  LS_ALGORITHM_SOURCE_POLICY = 6,
  LS_ALGORITHM_INDOOR = 7,
  LS_ALGORITHM_INTEGRITY = 8
};

/// Metadata for one registered algorithm implementation.
typedef struct ls_algorithm_info {
  int category;
  char name[48];
  char description[160];
  int is_default;
} ls_algorithm_info;

/// Total number of registered algorithms across all categories.
int ls_algorithm_count(void);

/// Copy up to max_count descriptors. Returns the number written, or 0 on invalid args.
int ls_algorithm_list(ls_algorithm_info* out, int max_count);

/// Returns 1 when `name` is registered in `category`, 0 otherwise.
int ls_algorithm_exists(int category, const char* name);

/// Default algorithm name for a category (thread-local buffer valid until the
/// next call on the same thread), or NULL for an invalid category.
const char* ls_algorithm_default_name(int category);

ls_engine* ls_engine_create(const ls_geo_point* origin);
ls_engine* ls_engine_create_with_config(const ls_geo_point* origin, const ls_engine_config* config);
/// Create an engine with named algorithm plugins. Any NULL/empty name selects
/// that category's default. Returns NULL and sets ls_last_error() for unknown names.
ls_engine* ls_engine_create_with_plugin_names(const ls_geo_point* origin, const ls_engine_config* config,
                                              const char* outlier, const char* fusion, const char* filter,
                                              const char* pdr, const char* geofence);
/// Extended engine factory adding correction, source policy and indoor plugins.
/// NULL/empty names select each category's default.
ls_engine* ls_engine_create_with_plugin_names_v2(const ls_geo_point* origin, const ls_engine_config* config,
                                                 const char* outlier, const char* fusion,
                                                 const char* filter, const char* pdr,
                                                 const char* geofence, const char* correction,
                                                 const char* source_policy, const char* indoor);

/// Full engine configuration for C consumers (v0.5): plugin selection plus
/// correction/source-policy/indoor parameters. Non-positive numeric fields use
/// library defaults except `allow_network_sources` (< 0 means true) and
/// `indoor_pressure_hysteresis_hpa` (< 0 means default 0.05 hPa).
typedef struct ls_extended_engine_config {
  ls_engine_config base;
  const char* outlier;
  const char* fusion;
  const char* filter;
  const char* pdr;
  const char* geofence;
  const char* correction;
  const char* source_policy;
  const char* indoor;
  double correction_east_m;
  double correction_north_m;
  double correction_up_m;
  double correction_accuracy_scale;          ///< <= 0 uses 1.0
  double source_fallback_after_s;            ///< <= 0 uses 3.0
  double source_network_trust_scale;         ///< <= 0 uses 0.85
  double source_network_accuracy_scale;      ///< <= 0 uses 1.5
  int allow_network_sources;                 ///< < 0 uses true
  double indoor_reference_pressure_hpa;      ///< <= 0 uses 1013.25
  double indoor_floor_height_m;              ///< <= 0 uses 3.0
  double indoor_pressure_hysteresis_hpa;     ///< < 0 uses 0.05
} ls_extended_engine_config;

/// Create an engine from the full extension config. NULL config matches
/// ls_engine_create(origin). Returns NULL and sets ls_last_error() on failure.
ls_engine* ls_engine_create_ex(const ls_geo_point* origin, const ls_extended_engine_config* config);

/// Runtime update of the active correction plugin (e.g. RTK/NRTK bias changes).
/// Returns 1 on success; 0 if the plugin does not support live updates.
int ls_engine_set_correction(ls_engine* engine, double east_m, double north_m, double up_m,
                             double accuracy_scale);
/// Runtime update of the active source-policy plugin thresholds.
int ls_engine_set_source_policy(ls_engine* engine, double fallback_after_s,
                                double network_trust_scale, double network_accuracy_scale,
                                int allow_network_sources);
/// Calibrate the active indoor plugin with a ground reference pressure (hPa).
int ls_engine_calibrate_barometer(ls_engine* engine, double reference_pressure_hpa);
/// Copy the active plugin name for a category into out. Returns 1 on success.
int ls_engine_plugin_name(const ls_engine* engine, int category, char* out, int out_size);
void ls_engine_destroy(ls_engine* engine);
void ls_engine_reset(ls_engine* engine);

/// Returns 1 on success, 0 on invalid input.
int ls_engine_add_circle_geofence(ls_engine* engine, const char* id, ls_vec2 center_m, double radius_m,
                                  int64_t min_dwell_ms, int64_t exit_grace_ms, double enter_margin_m,
                                  double exit_margin_m);
int ls_engine_add_polygon_geofence(ls_engine* engine, const char* id, const ls_vec2* vertices_m,
                                   int vertex_count, int64_t min_dwell_ms, int64_t exit_grace_ms,
                                   double enter_margin_m, double exit_margin_m);
int ls_engine_remove_geofence(ls_engine* engine, const char* id);
int ls_engine_geofence_state(const ls_engine* engine, const char* id);

/// Ingest a position measurement. Writes estimate when `out` is non-null.
/// Returns 1 when the call completed (even if the sample was rejected as an
/// outlier; inspect `out->outlier_rejected`), 0 on invalid arguments.
int ls_engine_ingest(ls_engine* engine, double timestamp_s, double latitude_deg, double longitude_deg,
                     double altitude_m, double horizontal_accuracy_m, int source, double trust,
                     ls_estimate* out);
int ls_engine_ingest_nmea(ls_engine* engine, const char* nmea_line, double timestamp_s, ls_estimate* out);
int ls_engine_ingest_imu(ls_engine* engine, double timestamp_s, double ax, double ay, double az, double gx,
                         double gy, double gz, ls_estimate* out);

/// Drain queued geofence events. Returns number of events written (0..max_events).
int ls_engine_poll_geofence_events(ls_engine* engine, ls_geofence_event* out_events, int max_events);

/// Indoor/floor state (mirrors location_sdk::IndoorState).
typedef struct ls_indoor_state {
  int valid;
  int floor_known;
  int floor;
  int indoor;
  double indoor_confidence;
  double relative_altitude_m;
  double pressure_hpa;
  char floor_id[32];
  char source[32];
} ls_indoor_state;

/// Feed a barometric pressure sample. `indoor_hint`: -1 unknown, 0 outdoor, 1 indoor.
/// Returns 1 when arguments were valid (inspect out->valid for plugin output).
int ls_engine_ingest_barometer(ls_engine* engine, double timestamp_s, double pressure_hpa,
                               int indoor_hint, ls_indoor_state* out);
/// Feed a Wi-Fi/BLE/magnetic fingerprint key to the indoor plugin.
int ls_engine_ingest_fingerprint(ls_engine* engine, double timestamp_s, const char* fingerprint_key,
                                 ls_indoor_state* out);
/// Copy the latest indoor/floor state. Returns 1 on success.
int ls_engine_indoor_state(const ls_engine* engine, ls_indoor_state* out);

/// Attendance integrity flags (mirrors location_sdk::AttendanceIntegrityFlag).
enum ls_attendance_integrity_flag {
  LS_INTEGRITY_OK = 0,
  LS_INTEGRITY_MOCK_LOCATION = 1 << 0,
  LS_INTEGRITY_DEVELOPER_OPTIONS = 1 << 1,
  LS_INTEGRITY_USB_DEBUGGING = 1 << 2,
  LS_INTEGRITY_EMULATOR = 1 << 3,
  LS_INTEGRITY_ROOTED_OR_JAILBROKEN = 1 << 4,
  LS_INTEGRITY_VIRTUAL_LOCATION_APP = 1 << 5,
  LS_INTEGRITY_VPN_OR_PROXY = 1 << 6,
  LS_INTEGRITY_MOCK_TIME = 1 << 7
};

/// Integrity evaluation decision (mirrors location_sdk::IntegrityDecision).
typedef struct ls_integrity_decision {
  int allowed;
  double risk_score;
  char integrity[64];  ///< first observed issue or "ok"
  char reason[64];     ///< first blocking reason or "ok"
  int observed_flags;
  int blocking_flags;
} ls_integrity_decision;

/// Evaluate anti-cheat signals using the named integrity plugin (NULL/empty
/// selects the default). Returns 1 on success, 0 on invalid args/unknown plugin.
int ls_integrity_evaluate(int integrity_flags, double trust, int gnss_wifi_imu_consistent,
                          int server_time_verified, const char* algorithm_name,
                          ls_integrity_decision* out);
/// Integrity evaluation with explicit min_trust and blocking_flags override
/// (pass blocking_flags = 0 to keep the plugin's default blocking mask).
int ls_integrity_evaluate_ex(int integrity_flags, double trust, int gnss_wifi_imu_consistent,
                             int server_time_verified, double min_trust, int blocking_flags,
                             const char* algorithm_name, ls_integrity_decision* out);

/// Maps RTK fix quality (0 none, 1 single, 2 float, 4 fixed, 5 differential)
/// to a horizontal accuracy multiplier (1.0/0.8/0.5), unknown values -> 1.0.
double ls_rtk_accuracy_scale(int fix_quality);

/// Compare GNSS and network candidates in local ENU meters. `max_position_gap_m`
/// and `max_time_gap_s` <= 0 use defaults (150 m / 30 s). Writes 1/0 to
/// out_consistent and the measured gap in meters to out_position_gap_m.
/// Returns 1 on success.
int ls_source_consistency_check(int has_gnss, double gnss_east_m, double gnss_north_m,
                                double gnss_timestamp_s, int has_network, double network_east_m,
                                double network_north_m, double network_timestamp_s,
                                double max_position_gap_m, double max_time_gap_s,
                                int* out_consistent, double* out_position_gap_m);

/// Attendance check-in result (mirrors location_sdk::AttendanceResult).
typedef struct ls_attendance_result {
  int success;
  char status[32];       ///< SUCCESS / OUTSIDE / REJECTED_INTEGRITY / INVALID_MEASUREMENT / INVALID_REQUEST / INVALID_CONFIG
  char reason[64];
  char user_id[64];
  char timestamp[64];
  char address[256];     ///< Reverse-geocoded address text, or "latitude,longitude"
  char office_name[128];
  double distance_m;
  double radius_m;
  double accuracy_m;
  double latitude_deg;
  double longitude_deg;
  double altitude_m;
  char integrity[64];    ///< "ok" or first flagged integrity issue
  char plain_text[1024]; ///< Tab-separated attendance record without trailing newline
  double integrity_risk_score;  ///< heuristic risk in [0, 1] (appended for ABI compatibility)
} ls_attendance_result;

/// Run one attendance check-in using LocationSDK's AttendanceService.
/// `office_name`, `timestamp_text` and `address_text` may be null or empty.
/// Returns 1 when `out` was filled (including OUTSIDE / INVALID_* results),
/// 0 on null arguments.
int ls_attendance_check_in(const ls_geo_point* office, const char* office_name, double radius_m,
                           const char* user_id, const ls_geo_point* position, double timestamp_s,
                           const char* timestamp_text, double horizontal_accuracy_m, int source,
                           double trust, const char* address_text, ls_attendance_result* out);

/// Extended check-in accepting `integrity_flags` bitmask (ls_attendance_integrity_flag).
/// Non-zero flags return status REJECTED_INTEGRITY and record integrity=<flag>.
int ls_attendance_check_in_ex(const ls_geo_point* office, const char* office_name, double radius_m,
                              const char* user_id, const ls_geo_point* position, double timestamp_s,
                              const char* timestamp_text, double horizontal_accuracy_m, int source,
                              double trust, int integrity_flags, const char* address_text,
                              ls_attendance_result* out);

/// Full check-in: adds multi-source consistency, server-time verification and
/// named integrity plugin (e.g. "strict_integrity"). NULL/empty plugin uses the
/// default rule_based_integrity.
int ls_attendance_check_in_ex2(const ls_geo_point* office, const char* office_name, double radius_m,
                               const char* user_id, const ls_geo_point* position, double timestamp_s,
                               const char* timestamp_text, double horizontal_accuracy_m, int source,
                               double trust, int integrity_flags, int gnss_wifi_imu_consistent,
                               int server_time_verified, const char* address_text,
                               const char* integrity_algorithm, ls_attendance_result* out);

#ifdef __cplusplus
}
#endif

#endif  // LOCATION_SDK_C_API_H