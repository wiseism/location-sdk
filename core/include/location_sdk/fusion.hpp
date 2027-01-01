#pragma once

#include <vector>

#include "location_sdk/algorithm_base.hpp"
#include "location_sdk/coordinates.hpp"
#include "location_sdk/detail/matrix.hpp"
#include "location_sdk/types.hpp"

namespace location_sdk {

/// A raw position measurement tagged with source, accuracy and time.
struct PositionMeasurement {
  double timestamp_s = 0.0;
  GeoPoint geo;
  double horizontal_accuracy_m = 10.0;  ///< 1-sigma radius in meters
  PositionSource source = PositionSource::kUnknown;
  double trust = 1.0;  ///< caller-provided reliability in [0, 1]
};

/// Measurement projected into the local ENU tangent plane.
struct LocalMeasurement {
  double timestamp_s = 0.0;
  Vec2 position_m{};
  double accuracy_m = 10.0;
  PositionSource source = PositionSource::kUnknown;
  double trust = 1.0;
};

struct FusionConfig {
  /// Exponential time-decay half-life (seconds).
  double half_life_s = 30.0;
  /// Measurements older than this (relative to fusion time) are ignored.
  double max_age_s = 120.0;
  /// Lower bound on measurement accuracy to prevent over-confident weights.
  double min_accuracy_m = 1.0;
  /// Huber threshold for iteratively reweighted least squares (normalized residual).
  double huber_k = 1.345;
  int irls_iterations = 15;
  bool use_huber = true;
};

struct FusedFix {
  bool valid = false;
  Vec2 position_m{};
  math::Mat<2, 2> covariance{};
  double accuracy_m = 0.0;  ///< sqrt(trace(covariance))
  double total_weight = 0.0;
  double effective_measurements = 0.0;  ///< Kish effective sample size
  int contributing_sources = 0;
  PositionSource dominant_source = PositionSource::kUnknown;
};

/// Arbitrary-covariance input for covariance intersection.
struct CovarianceMeasurement {
  Vec2 position_m{};
  math::Mat<2, 2> covariance{};
  double weight = 1.0;
};

/// Pluggable multi-source fusion interface.
class FusionAlgorithm : public Algorithm {
 public:
  AlgorithmCategory category() const noexcept override { return AlgorithmCategory::kFusion; }
  virtual double compute_weight(const LocalMeasurement& measurement, double now_s) const noexcept = 0;
  virtual FusedFix fuse(const std::vector<LocalMeasurement>& measurements, double now_s) const = 0;
  virtual FusedFix fuse_covariance_intersection(
      const std::vector<CovarianceMeasurement>& measurements) const = 0;
  virtual const FusionConfig& config() const noexcept = 0;
};

/// Prior reliability assigned to each source (used multiplicatively in weights).
double source_reliability(PositionSource source) noexcept;
/// Typical accuracy (meters) documented for each source (metadata helper;
/// fusion weights use a common 10 m reference so sources are comparable).
double source_nominal_accuracy_m(PositionSource source) noexcept;

/// Convert a geographic measurement to local ENU around `origin`.
LocalMeasurement to_local_measurement(const PositionMeasurement& measurement, const GeoPoint& origin) noexcept;

/// Inverse-variance + recency + reliability weighted multi-source fusion with
/// optional Huber IRLS robustness.
class MultiSourceFusion : public FusionAlgorithm {
 public:
  explicit MultiSourceFusion(const FusionConfig& config = FusionConfig{});

  const char* name() const noexcept override { return algorithm_names::kFusionDefault; }
  void reset() noexcept override {}

  /// Scalar weight for one local measurement at fusion time `now_s`.
  double compute_weight(const LocalMeasurement& measurement, double now_s) const noexcept override;

  /// Fuse a set of local measurements. Invalid/expired inputs are skipped.
  FusedFix fuse(const std::vector<LocalMeasurement>& measurements, double now_s) const override;

  /// Covariance intersection for correlated / arbitrary-covariance sources.
  /// For two sources the mixing coefficient is chosen to minimize trace(P).
  FusedFix fuse_covariance_intersection(
      const std::vector<CovarianceMeasurement>& measurements) const override;

  const FusionConfig& config() const noexcept override { return config_; }

 private:
  FusionConfig config_;
};

}  // namespace location_sdk