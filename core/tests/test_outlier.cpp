#include "location_sdk/outlier_detector.hpp"

#include <limits>

#include "test_framework.hpp"

namespace {
using namespace location_sdk;

TimedLocalPoint make_sample(double t, double x, double y, double acc = 5.0) {
  TimedLocalPoint p;
  p.timestamp_s = t;
  p.position_m = Vec2{x, y};
  p.accuracy_m = acc;
  return p;
}
}  // namespace

TEST_CASE(outlier_first_sample_accepted_then_accuracy_gate) {
  OutlierConfig cfg;
  cfg.max_horizontal_accuracy_m = 50.0;
  OutlierDetector detector(cfg);
  const auto first = detector.check(make_sample(0.0, 0.0, 0.0, 10.0));
  CHECK(first.accept);
  CHECK(detector.has_reference());

  const auto bad_acc = detector.check(make_sample(1.0, 1.0, 0.0, 500.0));
  CHECK(!bad_acc.accept);
  CHECK(bad_acc.reason == OutlierReason::kInvalidAccuracy);

  const auto nan_sample = detector.check(make_sample(2.0, std::numeric_limits<double>::quiet_NaN(), 0.0, 5.0));
  CHECK(!nan_sample.accept);
  CHECK(nan_sample.reason == OutlierReason::kNonFinite);
}

TEST_CASE(outlier_speed_gate_accepts_walk_rejects_teleport) {
  OutlierDetector detector;
  CHECK(detector.check(make_sample(0.0, 0.0, 0.0)).accept);
  // 1.4 m/s walking.
  const auto walk = detector.check(make_sample(1.0, 1.4, 0.0));
  CHECK(walk.accept);
  CHECK_NEAR(walk.implied_speed_mps, 1.4, 1e-9);
  // 100 m in one second is impossible.
  const auto jump = detector.check(make_sample(2.0, 101.4, 0.0));
  CHECK(!jump.accept);
  CHECK(jump.reason == OutlierReason::kImpliedSpeed);
  CHECK_NEAR(jump.distance_from_last_m, 100.0, 1e-9);
  // Reference stays at the last accepted sample.
  CHECK_NEAR(detector.last_accepted().position_m.x, 1.4, 1e-9);
}

TEST_CASE(outlier_absolute_jump_guard) {
  OutlierConfig cfg;
  cfg.max_jump_m = 100.0;
  OutlierDetector detector(cfg);
  CHECK(detector.check(make_sample(0.0, 0.0, 0.0, 5.0)).accept);
  const auto far = detector.check(make_sample(10.0, 500.0, 0.0, 5.0));  // 50 m/s over 10s
  CHECK(!far.accept);
  CHECK(far.reason == OutlierReason::kJump);
}

TEST_CASE(outlier_predicted_sigma_relaxes_motion_gate) {
  OutlierConfig cfg;
  cfg.max_speed_mps = 20.0;
  cfg.speed_slack_m = 0.0;
  cfg.max_jump_m = 1000.0;
  OutlierDetector strict(cfg);
  CHECK(strict.check(make_sample(0.0, 0.0, 0.0, 0.5)).accept);
  // 30 m in 1 s: allowed base = 20 + 0.5 = 20.5 -> rejected with zero sigma.
  const auto rejected = strict.check(make_sample(1.0, 30.0, 0.0, 0.5), 0.0);
  CHECK(!rejected.accept);
  CHECK(rejected.reason == OutlierReason::kImpliedSpeed);

  OutlierDetector relaxed(cfg);
  CHECK(relaxed.check(make_sample(0.0, 0.0, 0.0, 0.5)).accept);
  const auto accepted = relaxed.check(make_sample(1.0, 30.0, 0.0, 0.5), 5.0);  // +3*5 = 15 => 35.5
  CHECK(accepted.accept);
}

TEST_CASE(hampel_filter_detects_spike_and_keeps_window_clean) {
  HampelFilter filter(5, 3.0, 0.0);
  for (double v : {10.0, 10.2, 9.8, 10.1, 9.9}) CHECK(!filter.is_outlier(v));
  CHECK(filter.is_outlier(50.0));
  CHECK(!filter.is_outlier(10.0));
  CHECK_EQ(filter.size(), static_cast<std::size_t>(5));
  CHECK_GT(filter.last_median(), 9.5);
  CHECK_LT(filter.last_median(), 10.5);
  CHECK_GE(filter.last_mad(), 0.0);
  filter.reset();
  CHECK_EQ(filter.size(), static_cast<std::size_t>(0));
}

TEST_CASE(detector_hampel_stage_rejects_step_speed_spike) {
  OutlierConfig cfg;
  cfg.max_speed_mps = 100.0;  // disable speed gate to exercise Hampel
  cfg.speed_slack_m = 1000.0;
  cfg.max_jump_m = 10000.0;
  cfg.hampel_window = 5;
  cfg.hampel_threshold = 3.0;
  cfg.hampel_min_mad_mps = 0.1;
  OutlierDetector detector(cfg);
  double x = 0.0;
  CHECK(detector.check(make_sample(0.0, x, 0.0)).accept);
  for (int i = 1; i <= 6; ++i) {
    x += 1.0 + 0.05 * (i % 2 == 0 ? 1 : -1);
    const auto d = detector.check(make_sample(static_cast<double>(i), x, 0.0));
    CHECK(d.accept);
  }
  // Step speed jumps to 10 m/s while gates allow it; Hampel should catch it.
  const auto spike = detector.check(make_sample(7.0, x + 10.0, 0.0));
  CHECK(!spike.accept);
  CHECK(spike.reason == OutlierReason::kHampel);
}

TEST_CASE(detector_hampel_ignores_fast_async_multisource_samples) {
  OutlierDetector detector;
  CHECK(detector.check(make_sample(0.0, 0.0, 0.0, 10.0)).accept);
  CHECK(detector.check(make_sample(1.0, 3.0, 0.0, 10.0)).accept);
  CHECK(detector.check(make_sample(2.0, 6.0, 0.0, 10.0)).accept);
  CHECK(detector.check(make_sample(3.0, 9.0, 0.0, 10.0)).accept);

  // WiFi-like sample 0.1 s after GNSS with an 8 m offset (implied ~80 m/s)
  // passes the motion gate but must not be Hampel-rejected as a speed spike.
  const auto async_wifi = detector.check(make_sample(3.1, 10.0, 8.0, 12.0));
  CHECK(async_wifi.accept);
  CHECK(async_wifi.reason == OutlierReason::kNone);

  // A genuine one-second step-speed spike is still caught by Hampel.
  const auto spike = detector.check(make_sample(4.1, 40.0, 8.0, 10.0));
  CHECK(!spike.accept);
  CHECK(spike.reason == OutlierReason::kHampel);
}

TEST_CASE(density_filter_removes_isolated_drift_points) {
  std::vector<TimedLocalPoint> samples;
  for (int i = 0; i < 5; ++i) samples.push_back(make_sample(i, 1.0 * i, 0.5 * i, 5.0));
  samples.push_back(make_sample(5, 500.0, 500.0, 5.0));   // isolated drift
  samples.push_back(make_sample(6, 800.0, -400.0, 200.0)); // poor accuracy + isolated
  const auto keep = density_filter(samples);
  CHECK_EQ(keep.size(), samples.size());
  for (int i = 0; i < 5; ++i) CHECK(keep[static_cast<std::size_t>(i)]);
  CHECK(!keep[5]);
  CHECK(!keep[6]);
}

TEST_CASE(outlier_reset_clears_reference) {
  OutlierDetector detector;
  CHECK(detector.check(make_sample(0.0, 0.0, 0.0)).accept);
  detector.reset();
  CHECK(!detector.has_reference());
  const auto d = detector.check(make_sample(100.0, 9999.0, 9999.0, 5.0));
  CHECK(d.accept);  // treated as first sample
}