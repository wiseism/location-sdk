/* Minimal pure-C consumer to verify the public C ABI header compiles as C11. */
#include <stdio.h>
#include <string.h>

#include "location_sdk/c_api.h"

int main(void) {
  const ls_geo_point origin = {31.8206, 117.2272, 30.0};
  ls_algorithm_info algorithms[32];
  const int algorithm_count = ls_algorithm_list(algorithms, 32);
  if (algorithm_count <= 0 || !ls_algorithm_exists(LS_ALGORITHM_FILTER, "kalman_cv")) {
    fprintf(stderr, "algorithm registry unavailable\n");
    return 1;
  }
  ls_engine* engine = ls_engine_create_with_plugin_names(
      &origin, NULL, "speed_gate", "weighted_mean", "kalman_cv_fixed_q", "fixed_stride_pdr",
      "instant_geofence");
  if (engine == NULL) {
    fprintf(stderr, "failed to create engine: %s\n", ls_last_error());
    return 1;
  }
  char filter_name[48];
  if (!ls_engine_plugin_name(engine, LS_ALGORITHM_FILTER, filter_name, sizeof(filter_name)) ||
      strcmp(filter_name, "kalman_cv_fixed_q") != 0) {
    fprintf(stderr, "unexpected active filter plugin\n");
    ls_engine_destroy(engine);
    return 1;
  }
  ls_engine_add_circle_geofence(engine, "office", (ls_vec2){0.0, 0.0}, 50.0, 0, 0, 2.0, 2.0);
  ls_estimate estimate;
  memset(&estimate, 0, sizeof(estimate));
  if (!ls_engine_ingest(engine, 1.0, 31.8206, 117.2272, 30.0, 5.0, LS_SOURCE_GNSS, 1.0, &estimate)) {
    ls_engine_destroy(engine);
    return 2;
  }
  printf("sdk=%s algorithms=%d filter=%s valid=%d east=%.2f north=%.2f accuracy=%.2f source=%d "
         "state=%d\n",
         ls_version(), algorithm_count, filter_name, estimate.valid, estimate.east_m,
         estimate.north_m, estimate.accuracy_m, estimate.source,
         ls_engine_geofence_state(engine, "office"));
  ls_engine_destroy(engine);
  return estimate.valid ? 0 : 3;
}