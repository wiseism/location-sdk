// Performance benchmark for the C++ core. Emits JSON with p50/p95/p99 latency
// (microseconds) and throughput (ops/s) for each hot-path operation.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "location_sdk/coordinates.hpp"
#include "location_sdk/fusion.hpp"
#include "location_sdk/geofence.hpp"
#include "location_sdk/kalman_filter.hpp"
#include "location_sdk/location_engine.hpp"
#include "location_sdk/outlier_detector.hpp"
#include "location_sdk/pdr.hpp"
#include "location_sdk/version.hpp"

namespace {

using Clock = std::chrono::steady_clock;

struct Stats {
  double p50_us = 0.0;
  double p95_us = 0.0;
  double p99_us = 0.0;
  double mean_us = 0.0;
  double throughput_ops_s = 0.0;
  std::size_t iterations = 0;
};

double percentile_sorted(const std::vector<double>& sorted, double p) {
  if (sorted.empty()) return 0.0;
  const double rank = static_cast<double>(sorted.size() - 1) * p / 100.0;
  const std::size_t lo = static_cast<std::size_t>(std::floor(rank));
  const std::size_t hi = static_cast<std::size_t>(std::ceil(rank));
  if (lo == hi) return sorted[lo];
  const double frac = rank - static_cast<double>(lo);
  return sorted[lo] * (1.0 - frac) + sorted[hi] * frac;
}

template <typename Fn>
Stats measure(const char* /*name*/, std::size_t iterations, Fn&& fn) {
  std::vector<double> samples_ns;
  samples_ns.reserve(iterations);
  volatile double sink = 0.0;
  const auto total_start = Clock::now();
  for (std::size_t i = 0; i < iterations; ++i) {
    const auto t0 = Clock::now();
    const double r = fn(i);
    const auto t1 = Clock::now();
    sink = sink + r;
    samples_ns.push_back(std::chrono::duration<double, std::nano>(t1 - t0).count());
  }
  const auto total_end = Clock::now();
  const double total_s = std::chrono::duration<double>(total_end - total_start).count();
  (void)sink;

  std::sort(samples_ns.begin(), samples_ns.end());
  Stats s;
  s.iterations = iterations;
  s.p50_us = percentile_sorted(samples_ns, 50.0) / 1000.0;
  s.p95_us = percentile_sorted(samples_ns, 95.0) / 1000.0;
  s.p99_us = percentile_sorted(samples_ns, 99.0) / 1000.0;
  double sum_ns = 0.0;
  for (double v : samples_ns) sum_ns += v;
  s.mean_us = (sum_ns / static_cast<double>(iterations)) / 1000.0;
  s.throughput_ops_s = total_s > 0.0 ? static_cast<double>(iterations) / total_s : 0.0;
  return s;
}

void print_metric(const char* name, const Stats& s, bool last) {
  std::printf(
      "    \"%s\": {\"iterations\": %zu, \"p50_us\": %.4f, \"p95_us\": %.4f, \"p99_us\": %.4f, "
      "\"mean_us\": %.4f, \"throughput_ops_per_s\": %.1f}%s\n",
      name, s.iterations, s.p50_us, s.p95_us, s.p99_us, s.mean_us, s.throughput_ops_s,
      last ? "" : ",");
}

}  // namespace

int main() {
  using namespace location_sdk;

  // 1. Coordinate transforms.
  const GeoPoint origin{31.8206, 117.2272, 30.0};
  const GeoPoint target{31.8216, 117.2282, 45.0};
  const Stats coord =
      measure("coordinates", 200000, [&](std::size_t i) {
        const LocalPoint lp = geodetic_to_local(target, origin);
        const GeoPoint back = local_to_geodetic(lp, origin);
        return back.latitude_deg + lp.east_m + static_cast<double>(i & 1u) * 0.0;
      });

  // 2. Kalman predict + update.
  KalmanFilter2D kf;
  kf.initialize_with_accuracy(Vec2{0.0, 0.0}, 5.0);
  math::Mat<2, 2> r_cov;
  r_cov(0, 0) = 25.0;
  r_cov(1, 1) = 25.0;
  const Stats kalman = measure("kalman_predict_update", 200000, [&](std::size_t i) {
    const double t = static_cast<double>(i) * 0.01;
    kf.predict(0.01);
    const auto res = kf.update(Vec2{0.5 * t, 0.2 * t}, r_cov);
    (void)res;
    return kf.position().x + kf.position().y;
  });

  // 3. Outlier detector check.
  OutlierDetector outlier_det;
  const Stats outlier = measure("outlier_check", 200000, [&](std::size_t i) {
    const double t = static_cast<double>(i) * 0.01;
    const TimedLocalPoint p{t, Vec2{1.2 * t, 0.4 * t}, 5.0};
    const auto d = outlier_det.check(p, 0.0);
    return d.accept ? 1.0 : 0.0;
  });

  // 4. Multi-source fusion (4 sources, Huber IRLS).
  MultiSourceFusion fusion;
  std::vector<LocalMeasurement> fusions;
  for (int s = 0; s < 4; ++s) {
    LocalMeasurement m;
    m.timestamp_s = 10.0;
    m.position_m = Vec2{static_cast<double>(s) * 2.0, static_cast<double>(s)};
    m.accuracy_m = 5.0 + static_cast<double>(s) * 3.0;
    m.source = static_cast<PositionSource>((s % 4) + 1);
    fusions.push_back(m);
  }
  const Stats fusion_stats = measure("fusion_4_sources_huber", 100000, [&](std::size_t i) {
    const FusedFix fix = fusion.fuse(fusions, 10.0);
    return fix.position_m.x + static_cast<double>(i & 1u) * 0.0;
  });

  // 5. Circle geofence monitor update.
  GeofenceMonitor circle_monitor(Geofence::circle(Vec2{0.0, 0.0}, 50.0));
  const Stats geofence_circle = measure("geofence_circle_update", 200000, [&](std::size_t i) {
    const double angle = static_cast<double>(i) * 0.01;
    const GeofenceEventType ev =
        circle_monitor.update(static_cast<int64_t>(i), Vec2{10.0 * std::cos(angle), 10.0 * std::sin(angle)}, 4.0);
    return static_cast<double>(ev);
  });

  // 6. Polygon (8 vertices) geofence monitor update.
  std::vector<Vec2> poly_vertices;
  for (int i = 0; i < 8; ++i) {
    const double a = static_cast<double>(i) * 2.0 * 3.14159265358979323846 / 8.0;
    poly_vertices.push_back(Vec2{60.0 * std::cos(a), 60.0 * std::sin(a)});
  }
  GeofenceMonitor poly_monitor(Geofence::polygon(poly_vertices));
  const Stats geofence_polygon = measure("geofence_polygon8_update", 100000, [&](std::size_t i) {
    const double angle = static_cast<double>(i) * 0.01;
    const GeofenceEventType ev =
        poly_monitor.update(static_cast<int64_t>(i), Vec2{20.0 * std::cos(angle), 20.0 * std::sin(angle)}, 4.0);
    return static_cast<double>(ev);
  });

  // 7. End-to-end engine ingest with GNSS measurements and one geofence.
  EngineConfig engine_cfg;
  engine_cfg.kalman.adaptive_process_noise = true;
  LocationEngine engine(origin, engine_cfg);
  engine.add_geofence("office", Geofence::circle(Vec2{0.0, 0.0}, 50.0), GeofenceConfig{});
  const Stats engine_ingest = measure("engine_ingest_gnss_geofence", 50000, [&](std::size_t i) {
    const double t = static_cast<double>(i) * 0.05;
    const double east = 2.0 * std::sin(0.05 * t);
    const double north = 2.0 * std::cos(0.05 * t);
    PositionMeasurement m;
    m.timestamp_s = t;
    m.geo = local_to_geodetic(LocalPoint{east, north, 0.0}, origin);
    m.horizontal_accuracy_m = 5.0;
    m.source = PositionSource::kGnss;
    m.trust = 1.0;
    std::vector<GeofenceEvent> events;
    const LocationEstimate est = engine.ingest(m, &events);
    return est.position_m.x + est.position_m.y;
  });

  // 8. PDR IMU update.
  PdrEstimator pdr;
  const Stats pdr_stats = measure("pdr_imu_update", 200000, [&](std::size_t i) {
    ImuSample s;
    s.timestamp_s = static_cast<double>(i) * 0.01;
    const double phase = 2.0 * 3.14159265358979323846 * 2.0 * s.timestamp_s;
    s.accel_mps2 = Vec3{0.0, 0.0, 9.80665 + 2.0 * std::sin(phase)};
    const PdrUpdate u = pdr.update(s);
    return u.step_detected ? 1.0 : 0.0;
  });

  std::printf("{\n");
  std::printf("  \"sdk_version\": \"%s\",\n", version_string());
  print_metric("coordinates_geodetic_local_roundtrip", coord, false);
  print_metric("kalman_predict_update", kalman, false);
  print_metric("outlier_check", outlier, false);
  print_metric("fusion_4_sources_huber", fusion_stats, false);
  print_metric("geofence_circle_update", geofence_circle, false);
  print_metric("geofence_polygon8_update", geofence_polygon, false);
  print_metric("engine_ingest_gnss_geofence", engine_ingest, false);
  print_metric("pdr_imu_update", pdr_stats, true);
  std::printf("}\n");
  return 0;
}