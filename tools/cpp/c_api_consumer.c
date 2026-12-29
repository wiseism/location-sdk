/* Minimal pure-C consumer to verify the public C ABI header compiles as C11. */
#include <stdio.h>
#include <string.h>

#include "location_sdk/c_api.h"

int main(void) {
  const ls_geo_point origin = {31.8206, 117.2272, 30.0};
  ls_engine* engine = ls_engine_create(&origin);
  if (engine == NULL) {
    fprintf(stderr, "failed to create engine\n");
    return 1;
  }
  ls_engine_add_circle_geofence(engine, "office", (ls_vec2){0.0, 0.0}, 50.0, 0, 0, 2.0, 2.0);
  ls_estimate estimate;
  memset(&estimate, 0, sizeof(estimate));
  if (!ls_engine_ingest(engine, 1.0, 31.8206, 117.2272, 30.0, 5.0, LS_SOURCE_GNSS, 1.0, &estimate)) {
    ls_engine_destroy(engine);
    return 2;
  }
  printf("sdk=%s valid=%d east=%.2f north=%.2f accuracy=%.2f source=%d state=%d\n", ls_version(),
         estimate.valid, estimate.east_m, estimate.north_m, estimate.accuracy_m, estimate.source,
         ls_engine_geofence_state(engine, "office"));
  ls_engine_destroy(engine);
  return estimate.valid ? 0 : 3;
}