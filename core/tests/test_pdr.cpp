#include "location_sdk/pdr.hpp"

#include <cmath>

#include "location_sdk/coordinates.hpp"
#include "test_framework.hpp"

namespace {
using namespace location_sdk;

// Generate an oscillating vertical acceleration representing walking at `freq_hz`.
void feed_walk(PdrEstimator& pdr, double duration_s, double freq_hz, double amplitude_mps2,
               double heading_gain_radps = 0.0, double sample_hz = 100.0) {
  const double dt = 1.0 / sample_hz;
  const int steps = static_cast<int>(duration_s * sample_hz);
  for (int i = 0; i < steps; ++i) {
    const double t = i * dt;
    ImuSample sample;
    sample.timestamp_s = t;
    const double phase = 2.0 * kPi * freq_hz * t;
    sample.accel_mps2 = Vec3{0.0, 0.0, 9.80665 + amplitude_mps2 * std::sin(phase)};
    sample.gyro_radps = Vec3{0.0, 0.0, heading_gain_radps};
    pdr.update(sample);
  }
}
}  // namespace

TEST_CASE(pdr_counts_steps_and_estimates_distance) {
  PdrEstimator pdr;
  pdr.set_heading(0.0);  // North
  feed_walk(pdr, 10.0, 2.0, 2.5);
  // 10 s at 2 Hz => ~20 steps.
  CHECK_GE(pdr.step_count(), 19.0);
  CHECK_LE(pdr.step_count(), 21.0);
  // Weinberg length: 0.45 * (5.0)^0.25 ~= 0.673 m per step.
  const double expected_step = 0.45 * std::pow(5.0, 0.25);
  CHECK_NEAR(pdr.position().y, pdr.step_count() * expected_step, 0.35 * pdr.step_count());
  CHECK_NEAR(pdr.position().x, 0.0, 0.05);
  CHECK_GT(pdr.position().y, 10.0);
}

TEST_CASE(pdr_heading_rotates_displacement) {
  PdrEstimator pdr;
  pdr.set_heading(kPi / 2.0);  // East
  feed_walk(pdr, 5.0, 2.0, 2.5);
  CHECK_GT(pdr.step_count(), 8.0);
  CHECK_GT(pdr.position().x, 0.0);
  CHECK_NEAR(pdr.position().y, 0.0, 0.05);
}

TEST_CASE(pdr_gyro_integration_convention) {
  PdrConfig cfg;
  cfg.stationary_accel_tolerance_mps2 = 0.0;  // pure rotation: disable bias tracking
  PdrEstimator pdr(cfg);
  pdr.set_heading(0.0);
  // Constant CCW yaw rate of +pi/2 rad/s for 1 second -> azimuth decreases by pi/2 (West).
  for (int i = 0; i < 100; ++i) {
    ImuSample s;
    s.timestamp_s = i * 0.01;
    s.accel_mps2 = Vec3{0.0, 0.0, 9.80665};
    s.gyro_radps = Vec3{0.0, 0.0, kPi / 2.0};
    pdr.update(s);
  }
  // Heading wraps to -pi/2 (=-1.5708) or equivalently 3pi/2; compare circularly.
  const double diff = std::fabs(std::remainder(pdr.heading_rad() - (-kPi / 2.0), 2.0 * kPi));
  CHECK_LT(diff, 0.05);
}

TEST_CASE(pdr_stationary_suppresses_gyro_drift) {
  PdrConfig cfg;
  cfg.stationary_accel_tolerance_mps2 = 0.2;
  cfg.gyro_bias_alpha = 0.05;
  PdrEstimator pdr(cfg);
  pdr.set_heading(0.0);
  for (int i = 0; i < 1000; ++i) {  // 10 s stationary, gyro bias 0.05 rad/s
    ImuSample s;
    s.timestamp_s = i * 0.01;
    s.accel_mps2 = Vec3{0.0, 0.0, 9.80665};
    s.gyro_radps = Vec3{0.0, 0.0, 0.05};
    pdr.update(s);
  }
  CHECK_EQ(pdr.step_count(), 0.0);
  CHECK_NEAR(pdr.position().x, 0.0, 1e-12);
  CHECK_NEAR(pdr.position().y, 0.0, 1e-12);
  // Bias estimate should converge towards 0.05 and heading drift stays small.
  CHECK_GT(pdr.gyro_bias_z(), 0.04);
  CHECK_LT(pdr.gyro_bias_z(), 0.06);
  CHECK_LT(std::fabs(pdr.heading_rad()), 0.15);
}

TEST_CASE(pdr_min_step_interval_rejects_double_trigger) {
  PdrConfig cfg;
  cfg.min_step_interval_s = 0.5;
  cfg.gravity_tau_s = 10.0;  // keep gravity estimate stable for a quick spike
  cfg.step_peak_threshold_mps2 = 1.0;
  cfg.step_valley_threshold_mps2 = 0.5;
  PdrEstimator pdr(cfg);
  int detected = 0;
  for (int i = 0; i < 40; ++i) {  // 0.4 s at 100 Hz with two spikes 0.15 s apart
    ImuSample s;
    s.timestamp_s = i * 0.01;
    double dyn = 0.0;
    if (i == 5 || i == 20) dyn = 3.0;
    s.accel_mps2 = Vec3{0.0, 0.0, 9.80665 + dyn};
    const auto out = pdr.update(s);
    if (out.step_detected) ++detected;
  }
  CHECK_EQ(detected, 1);
}

TEST_CASE(pdr_fixed_step_length_and_magnetometer_correction) {
  PdrConfig cfg;
  cfg.fixed_step_length_m = 0.7;
  cfg.gravity_tau_s = 0.25;
  PdrEstimator pdr(cfg);
  pdr.set_heading(0.0);
  feed_walk(pdr, 5.0, 2.0, 2.5);
  CHECK_GT(pdr.step_count(), 8.0);
  CHECK_NEAR(pdr.position().y, pdr.step_count() * 0.7, 1e-6);

  // Magnetometer pulls heading toward measured value; shortest-arc handles wrap.
  pdr.set_heading(3.1);
  pdr.on_magnetometer(0.0, -3.1);  // equivalent to 3.183 rad across the +/-pi boundary
  const double diff = std::fabs(std::remainder(pdr.heading_rad() - 3.1, 2.0 * kPi));
  CHECK_LT(diff, 0.05);

  pdr.set_position(Vec2{5.0, -2.0});
  CHECK_NEAR(pdr.position().x, 5.0, 1e-12);
  CHECK_NEAR(pdr.position().y, -2.0, 1e-12);
  pdr.reset();
  CHECK_EQ(pdr.step_count(), 0.0);
  CHECK_NEAR(pdr.position().x, 0.0, 1e-12);
}