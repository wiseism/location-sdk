#pragma once

#include <cstddef>
#include <vector>

#include "location_sdk/algorithm_base.hpp"
#include "location_sdk/detail/matrix.hpp"
#include "location_sdk/types.hpp"

namespace location_sdk {

/// Constant-velocity 2D Kalman filter configuration.
/// State vector: x = [px, py, vx, vy] in a local ENU frame (meters, meters/second).
struct KalmanConfig {
  /// Continuous white-noise acceleration spectral density (m^2/s^3).
  double accel_noise_psd = 1.5;
  /// Upper bound applied to prediction dt (seconds) to avoid runaway extrapolation.
  double max_predict_dt_s = 5.0;
  /// Chi-square gate on NIS with 2 degrees of freedom (99.9% = 13.8155).
  double gate_chi2 = 13.815510557964274;
  /// Adapt process noise from observed innovation statistics.
  bool adaptive_process_noise = true;
  double adaptive_alpha = 0.25;
  double min_adaptive_scale = 0.1;
  double max_adaptive_scale = 25.0;
  /// Default initial uncertainty when initialized from a measurement.
  double initial_position_sigma_m = 10.0;
  double initial_velocity_sigma_mps = 2.0;
  /// Maximum number of filter steps kept for RTS smoothing.
  std::size_t max_history = 2000;
};

enum class FilterUpdateResult {
  kAccepted,
  kRejectedGate,
  kNotInitialized,
};

struct FilterSmoothedEstimate {
  math::Vec<4> state{};
  math::Mat<4, 4> covariance{};
};

/// Pluggable motion-filter interface.
class FilterAlgorithm : public Algorithm {
 public:
  using State = math::Vec<4>;
  using Covariance = math::Mat<4, 4>;
  using Measurement = Vec2;
  using MeasurementCovariance = math::Mat<2, 2>;
  using UpdateResult = FilterUpdateResult;
  using SmoothedEstimate = FilterSmoothedEstimate;

  AlgorithmCategory category() const noexcept override { return AlgorithmCategory::kFilter; }
  virtual void initialize(const Vec2& position_m, const MeasurementCovariance& position_cov,
                          const Vec2& velocity_mps = Vec2{0.0, 0.0}) noexcept = 0;
  virtual void initialize_with_accuracy(const Vec2& position_m, double horizontal_accuracy_m) noexcept = 0;
  virtual bool initialized() const noexcept = 0;
  virtual void predict(double dt_s) noexcept = 0;
  virtual UpdateResult update(const Vec2& measurement_m, const MeasurementCovariance& measurement_cov) noexcept = 0;
  virtual const State& state() const noexcept = 0;
  virtual const Covariance& covariance() const noexcept = 0;
  virtual Vec2 position() const noexcept = 0;
  virtual Vec2 velocity() const noexcept = 0;
  virtual double position_sigma_m() const noexcept = 0;
  virtual double last_nis() const noexcept = 0;
  virtual std::vector<SmoothedEstimate> smooth() const = 0;
};

class KalmanFilter2D : public FilterAlgorithm {
 public:
  using State = FilterAlgorithm::State;
  using Covariance = FilterAlgorithm::Covariance;
  using Measurement = FilterAlgorithm::Measurement;
  using MeasurementCovariance = FilterAlgorithm::MeasurementCovariance;
  using UpdateResult = FilterUpdateResult;
  using SmoothedEstimate = FilterSmoothedEstimate;

  explicit KalmanFilter2D(const KalmanConfig& config = KalmanConfig{});

  const char* name() const noexcept override { return algorithm_names::kFilterDefault; }
  void reset() noexcept override;

  /// Initialize with explicit state uncertainty (velocity defaults to zero).
  void initialize(const Vec2& position_m, const MeasurementCovariance& position_cov,
                  const Vec2& velocity_mps = Vec2{0.0, 0.0}) noexcept override;

  /// Convenience: initialize using a source accuracy (1-sigma meters) and default velocity sigma.
  void initialize_with_accuracy(const Vec2& position_m, double horizontal_accuracy_m) noexcept override;

  bool initialized() const noexcept override { return initialized_; }

  /// Time update. Non-positive dt is ignored.
  void predict(double dt_s) noexcept override;

  /// Measurement update with Mahalanobis / NIS gating and Joseph-form covariance update.
  UpdateResult update(const Vec2& measurement_m, const MeasurementCovariance& measurement_cov) noexcept override;

  const State& state() const noexcept override { return x_; }
  const Covariance& covariance() const noexcept override { return P_; }

  Vec2 position() const noexcept override { return Vec2{x_[0], x_[1]}; }
  Vec2 velocity() const noexcept override { return Vec2{x_[2], x_[3]}; }

  /// 1-sigma horizontal position uncertainty derived from trace of position block.
  double position_sigma_m() const noexcept override;

  double last_nis() const noexcept override { return last_nis_; }
  double adaptive_q_scale() const noexcept { return q_scale_; }
  double last_dt_s() const noexcept { return last_dt_s_; }

  /// Rauch-Tung-Striebel fixed-interval smoother over recorded filter history.
  std::vector<SmoothedEstimate> smooth() const override;

  void clear_history() noexcept { history_.clear(); }
  std::size_t history_size() const noexcept { return history_.size(); }

 private:
  struct Step {
    math::Mat<4, 4> transition{};
    State x_pred{};
    Covariance p_pred{};
    State x_filt{};
    Covariance p_filt{};
  };

  void record_transition(const math::Mat<4, 4>& f, const State& x_pred, const Covariance& p_pred) noexcept;

  KalmanConfig config_;
  bool initialized_ = false;
  State x_{};
  Covariance P_{};
  double q_scale_ = 1.0;
  double last_nis_ = 0.0;
  double last_dt_s_ = 0.0;
  std::vector<Step> history_;
};

}  // namespace location_sdk