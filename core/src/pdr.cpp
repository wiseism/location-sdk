#include "location_sdk/pdr.hpp"

#include <algorithm>
#include <cmath>

#include "location_sdk/coordinates.hpp"

namespace location_sdk {
namespace {

double wrap_angle_rad(double a) noexcept {
  constexpr double two_pi = 2.0 * kPi;
  a = std::fmod(a + kPi, two_pi);
  if (a < 0.0) a += two_pi;
  return a - kPi;
}

}  // namespace

PdrEstimator::PdrEstimator(const PdrConfig& config) : config_(config) {}

void PdrEstimator::reset() noexcept {
  initialized_ = false;
  last_timestamp_s_ = 0.0;
  gravity_mps2_ = 9.80665;
  position_ = Vec2{};
  heading_ = 0.0;
  step_count_ = 0.0;
  gyro_bias_z_ = 0.0;
  armed_ = true;
  cycle_max_ = 0.0;
  cycle_min_ = 0.0;
  last_step_timestamp_s_ = -1e9;
}

void PdrEstimator::set_heading(double heading_rad) noexcept { heading_ = wrap_angle_rad(heading_rad); }

void PdrEstimator::set_position(const Vec2& position_m) noexcept { position_ = position_m; }

void PdrEstimator::on_magnetometer(double /*timestamp_s*/, double heading_rad) noexcept {
  const double gain = std::clamp(config_.magnetometer_gain, 0.0, 1.0);
  const double diff = wrap_angle_rad(heading_rad - heading_);
  heading_ = wrap_angle_rad(heading_ + gain * diff);
}

PdrUpdate PdrEstimator::update(const ImuSample& sample) {
  PdrUpdate out;
  if (!std::isfinite(sample.timestamp_s) || !std::isfinite(sample.accel_mps2.x) ||
      !std::isfinite(sample.accel_mps2.y) || !std::isfinite(sample.accel_mps2.z) ||
      !std::isfinite(sample.gyro_radps.z)) {
    out.heading_rad = heading_;
    out.position_m = position_;
    return out;
  }

  const double amag = std::sqrt(sample.accel_mps2.x * sample.accel_mps2.x +
                                sample.accel_mps2.y * sample.accel_mps2.y +
                                sample.accel_mps2.z * sample.accel_mps2.z);

  if (!initialized_) {
    initialized_ = true;
    last_timestamp_s_ = sample.timestamp_s;
    gravity_mps2_ = amag;
    cycle_max_ = 0.0;
    cycle_min_ = 0.0;
    armed_ = true;
    out.heading_rad = heading_;
    out.position_m = position_;
    return out;
  }

  double dt = sample.timestamp_s - last_timestamp_s_;
  if (dt < 0.0) dt = 0.0;
  if (dt > 1.0) dt = 1.0;
  last_timestamp_s_ = sample.timestamp_s;

  // Stationary detection and gyro bias tracking before integration.
  const double abs_deviation = std::fabs(amag - gravity_mps2_);
  const bool stationary = abs_deviation < config_.stationary_accel_tolerance_mps2;
  const double omega_z = sample.gyro_radps.z - gyro_bias_z_;
  if (stationary) {
    gyro_bias_z_ += config_.gyro_bias_alpha * (sample.gyro_radps.z - gyro_bias_z_);
  }
  // Integrate heading: positive gyro z (CCW) decreases clockwise azimuth.
  heading_ = wrap_angle_rad(heading_ - omega_z * dt);

  // Low-pass gravity magnitude.
  const double tau = config_.gravity_tau_s > 1e-6 ? config_.gravity_tau_s : 1e-6;
  const double alpha = dt > 0.0 ? 1.0 - std::exp(-dt / tau) : 0.0;
  gravity_mps2_ += alpha * (amag - gravity_mps2_);
  const double dynamic = amag - gravity_mps2_;
  out.dynamic_accel_mps2 = dynamic;

  cycle_max_ = std::max(cycle_max_, dynamic);
  cycle_min_ = std::min(cycle_min_, dynamic);

  const double since_last_step = sample.timestamp_s - last_step_timestamp_s_;
  const bool peak = dynamic > config_.step_peak_threshold_mps2;
  if (peak && armed_ && since_last_step >= config_.min_step_interval_s) {
    armed_ = false;
    const double amplitude = std::max(cycle_max_ - cycle_min_, 0.01);
    double step_length = config_.fixed_step_length_m;
    if (!(step_length > 0.0)) {
      step_length = config_.weinberg_k * std::pow(amplitude, 0.25);
    }
    step_length = std::clamp(step_length, config_.min_step_length_m, config_.max_step_length_m);

    const Vec2 delta{step_length * std::sin(heading_), step_length * std::cos(heading_)};
    position_.x += delta.x;
    position_.y += delta.y;

    out.step_detected = true;
    out.step_length_m = step_length;
    out.delta_m = delta;
    if (since_last_step < 1e8 && since_last_step > 0.0) {
      out.step_frequency_hz = 1.0 / since_last_step;
    }
    ++step_count_;
    last_step_timestamp_s_ = sample.timestamp_s;
    cycle_max_ = 0.0;
    cycle_min_ = 0.0;
  }

  if (dynamic < config_.step_valley_threshold_mps2) {
    armed_ = true;
  }

  out.heading_rad = heading_;
  out.position_m = position_;
  return out;
}

}  // namespace location_sdk