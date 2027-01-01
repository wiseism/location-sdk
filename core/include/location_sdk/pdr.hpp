#pragma once

#include <cstdint>

#include "location_sdk/algorithm_base.hpp"
#include "location_sdk/types.hpp"

namespace location_sdk {

struct PdrConfig {
  /// Weinberg step-length coefficient: L = K * (a_max - a_min)^(1/4).
  double weinberg_k = 0.45;
  double min_step_length_m = 0.35;
  double max_step_length_m = 1.0;
  /// If > 0, use a fixed step length instead of Weinberg estimation.
  double fixed_step_length_m = 0.0;

  /// Gravity low-pass filter time constant (seconds).
  double gravity_tau_s = 0.25;
  /// Dynamic acceleration magnitude needed to trigger a step peak (m/s^2).
  double step_peak_threshold_mps2 = 1.2;
  /// Dynamic acceleration must fall below this to re-arm peak detection.
  double step_valley_threshold_mps2 = 0.3;
  /// Minimum interval between steps (seconds).
  double min_step_interval_s = 0.25;
  /// Acceleration difference from gravity below which we treat the device as stationary.
  double stationary_accel_tolerance_mps2 = 0.12;
  /// Gyro bias tracking rate while stationary (exponential smoothing factor).
  double gyro_bias_alpha = 0.02;
  /// Heading correction gain for magnetometer updates (0 disables).
  double magnetometer_gain = 0.1;
};

struct ImuSample {
  double timestamp_s = 0.0;
  Vec3 accel_mps2{};  ///< specific force including gravity, device frame (m/s^2)
  Vec3 gyro_radps{};  ///< angular rate (rad/s), z axis pointing up
};

struct PdrUpdate {
  bool step_detected = false;
  double step_length_m = 0.0;
  double heading_rad = 0.0;     ///< azimuth clockwise from North, radians
  Vec2 delta_m{};               ///< displacement produced by this update (East, North)
  Vec2 position_m{};            ///< accumulated relative position (East, North)
  double dynamic_accel_mps2 = 0.0;
  double step_frequency_hz = 0.0;  ///< instantaneous frequency from step interval, 0 if no step
};

/// Pluggable pedestrian dead-reckoning interface.
class PdrAlgorithm : public Algorithm {
 public:
  AlgorithmCategory category() const noexcept override { return AlgorithmCategory::kPdr; }
  virtual void set_heading(double heading_rad) noexcept = 0;
  virtual void set_position(const Vec2& position_m) noexcept = 0;
  virtual void on_magnetometer(double timestamp_s, double heading_rad) noexcept = 0;
  virtual PdrUpdate update(const ImuSample& sample) = 0;
  virtual Vec2 position() const noexcept = 0;
  virtual double heading_rad() const noexcept = 0;
  virtual double step_count() const noexcept = 0;
  virtual double gyro_bias_z() const noexcept = 0;
  virtual const PdrConfig& config() const noexcept = 0;
};

/// Pedestrian dead reckoning: peak-detection step counter, Weinberg step length,
/// gyro-integrated heading with stationary bias tracking and optional magnetometer correction.
///
/// Heading convention: azimuth clockwise from North. A unit heading vector is
/// (East, North) = (sin(h), cos(h)). Since the gyro z axis points up, positive
/// yaw is counter-clockwise and decreases the azimuth.
class PdrEstimator : public PdrAlgorithm {
 public:
  explicit PdrEstimator(const PdrConfig& config = PdrConfig{});

  const char* name() const noexcept override { return algorithm_names::kPdrDefault; }
  void reset() noexcept override;

  /// Override heading, e.g. from GNSS course or magnetometer at start.
  void set_heading(double heading_rad) noexcept override;
  void set_position(const Vec2& position_m) noexcept override;

  /// Fuse an external magnetometer heading with shortest-arc blending.
  void on_magnetometer(double timestamp_s, double heading_rad) noexcept override;

  PdrUpdate update(const ImuSample& sample) override;

  Vec2 position() const noexcept override { return position_; }
  double heading_rad() const noexcept override { return heading_; }
  double step_count() const noexcept override { return step_count_; }
  double gyro_bias_z() const noexcept override { return gyro_bias_z_; }
  const PdrConfig& config() const noexcept override { return config_; }

 private:
  PdrConfig config_;
  bool initialized_ = false;
  double last_timestamp_s_ = 0.0;
  double gravity_mps2_ = 9.80665;
  Vec2 position_{};
  double heading_ = 0.0;
  double step_count_ = 0.0;
  double gyro_bias_z_ = 0.0;
  bool armed_ = true;
  double cycle_max_ = 0.0;
  double cycle_min_ = 0.0;
  double last_step_timestamp_s_ = -1e9;
};

}  // namespace location_sdk