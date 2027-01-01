#pragma once

#include <cstddef>
#include <deque>
#include <vector>

#include "location_sdk/algorithm_base.hpp"
#include "location_sdk/types.hpp"

namespace location_sdk {

struct OutlierConfig {
  /// Maximum plausible ground speed (m/s). 40 m/s = 144 km/h.
  double max_speed_mps = 40.0;
  /// Constant slack added to the speed gate (covers accuracy / timestamp jitter).
  double speed_slack_m = 8.0;
  /// Measurements with worse reported horizontal accuracy are rejected.
  double max_horizontal_accuracy_m = 100.0;
  /// Absolute single-jump guard (meters) regardless of elapsed time.
  double max_jump_m = 300.0;
  /// Minimum dt used for implied speed (avoids division by zero).
  double min_dt_s = 1e-3;
  /// Sliding window for Hampel check on step speeds.
  std::size_t hampel_window = 5;
  /// Hampel threshold in robust standard deviations (1.4826 * MAD).
  double hampel_threshold = 4.0;
  /// Floor for MAD (m/s) so ordinary walking/running never triggers Hampel.
  double hampel_min_mad_mps = 2.0;
  /// Minimum timestamp gap for the Hampel step-speed gate. Asynchronous
  /// multi-source samples (e.g. WiFi arriving 0.1 s after GNSS) have noisy
  /// implied speeds dominated by measurement error, so they bypass Hampel.
  double hampel_min_dt_s = 0.5;
  /// Batch density clustering radius and minimum neighbors (including self).
  double density_radius_m = 30.0;
  int density_min_neighbors = 3;
  /// When false, the Hampel step-speed gate is skipped (used by `speed_gate`).
  bool enable_hampel = true;
};

enum class OutlierReason {
  kNone,
  kNonFinite,
  kInvalidAccuracy,
  kImpliedSpeed,
  kJump,
  kHampel,
};

const char* to_string(OutlierReason reason) noexcept;

struct TimedLocalPoint {
  double timestamp_s = 0.0;
  Vec2 position_m{};
  double accuracy_m = 10.0;
};

struct OutlierDecision {
  bool accept = true;
  OutlierReason reason = OutlierReason::kNone;
  double implied_speed_mps = 0.0;
  double distance_from_last_m = 0.0;
};

/// Pluggable outlier gate interface.
class OutlierAlgorithm : public Algorithm {
 public:
  AlgorithmCategory category() const noexcept override { return AlgorithmCategory::kOutlier; }
  virtual OutlierDecision check(const TimedLocalPoint& sample, double predicted_sigma_m = 0.0) = 0;
  virtual bool has_reference() const noexcept = 0;
  virtual const TimedLocalPoint& last_accepted() const noexcept = 0;
};

/// Sliding-window Hampel filter for scalar streams (speed, residual, ...).
class HampelFilter {
 public:
  explicit HampelFilter(std::size_t window = 5, double threshold = 3.0, double min_mad = 0.0);

  /// Returns true if `value` is an outlier relative to the current window.
  /// The value is added to the window only when it is not an outlier.
  bool is_outlier(double value);
  void reset() noexcept;
  std::size_t size() const noexcept { return window_.size(); }
  double last_median() const noexcept { return last_median_; }
  double last_mad() const noexcept { return last_mad_; }

 private:
  std::size_t window_size_;
  double threshold_;
  double min_mad_;
  std::deque<double> window_;
  double last_median_ = 0.0;
  double last_mad_ = 0.0;
};

/// Sequential multi-stage outlier detector: accuracy gate -> jump guard ->
/// implied-speed gate -> Hampel check on step speed.
class OutlierDetector : public OutlierAlgorithm {
 public:
  explicit OutlierDetector(const OutlierConfig& config = OutlierConfig{});

  const char* name() const noexcept override { return algorithm_names::kOutlierDefault; }
  void reset() noexcept override;

  /// Evaluate a new sample. `predicted_sigma_m` is the 1-sigma position
  /// uncertainty from the motion filter, used to widen the motion gate during
  /// GNSS gaps. Accepted samples update the internal reference state.
  OutlierDecision check(const TimedLocalPoint& sample, double predicted_sigma_m = 0.0) override;

  bool has_reference() const noexcept override { return has_last_; }
  const TimedLocalPoint& last_accepted() const noexcept override { return last_; }
  const OutlierConfig& config() const noexcept { return config_; }

 private:
  OutlierConfig config_;
  bool has_last_ = false;
  TimedLocalPoint last_;
  HampelFilter speed_hampel_;
};

/// Batch density-based filter: keeps samples that have at least
/// `density_min_neighbors` neighbors (including themselves) within
/// `density_radius_m`. Useful for cleaning recorded traces offline.
std::vector<bool> density_filter(const std::vector<TimedLocalPoint>& samples,
                                 const OutlierConfig& config = OutlierConfig{});

}  // namespace location_sdk