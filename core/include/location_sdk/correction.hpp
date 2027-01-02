#pragma once

#include "location_sdk/algorithm_base.hpp"
#include "location_sdk/coordinates.hpp"
#include "location_sdk/fusion.hpp"
#include "location_sdk/types.hpp"

namespace location_sdk {

/// RTK/NRTK/PPP-RTK fix quality reported by correction service adapters.
enum class RtkFixQuality : int {
  kNone = 0,
  kSingle = 1,
  kFloat = 2,
  kFixed = 4,
  kDifferential = 5
};

/// Maps RTK fix quality to a horizontal accuracy multiplier fed into
/// CorrectionConfig::accuracy_scale: fixed=0.5, float/differential=0.8,
/// single/none=1.0 (fail-open, never claim better than raw GNSS without a fix).
double rtk_accuracy_scale(RtkFixQuality quality) noexcept;

/// Configuration for high-precision correction plugins.
///
/// `east/north/up_offset_m` are the correction offsets in the local ENU frame
/// produced by an RTK/NRTK/PPP-RTK service (e.g. Qianxun, Liufen, Point One).
/// They are applied to raw measurements before outlier gating and fusion.
struct CorrectionConfig {
  double east_offset_m = 0.0;
  double north_offset_m = 0.0;
  double up_offset_m = 0.0;
  /// Multiplier applied to reported horizontal accuracy (e.g. 0.2 for RTK fixed).
  double accuracy_scale = 1.0;
};

/// Diagnostic information returned by a correction plugin.
struct CorrectionOutcome {
  bool applied = false;
  double east_offset_m = 0.0;
  double north_offset_m = 0.0;
  double up_offset_m = 0.0;
};

/// Pluggable high-precision correction interface.
///
/// Implementations can wrap a real RTK/NRTK/PPP-RTK client, a pre-computed
/// correction stream, or a local test bias. Returning false leaves the input
/// measurement unchanged (fail-open to standard GNSS).
class CorrectionAlgorithm : public Algorithm {
 public:
  AlgorithmCategory category() const noexcept override { return AlgorithmCategory::kCorrection; }
  virtual bool correct(const PositionMeasurement& input, const GeoPoint& origin,
                       PositionMeasurement* output, CorrectionOutcome* outcome) const = 0;
  virtual const CorrectionConfig& config() const noexcept = 0;
  /// Optional runtime reconfiguration used by RTK/NRTK streams. Returns false
  /// when the plugin does not support live updates.
  virtual bool update_config(const CorrectionConfig& /*config*/) { return false; }
};

/// Default pass-through plugin: keeps raw GNSS measurements unchanged.
class PassThroughCorrection : public CorrectionAlgorithm {
 public:
  explicit PassThroughCorrection(const CorrectionConfig& config = CorrectionConfig{});
  const char* name() const noexcept override { return algorithm_names::kCorrectionDefault; }
  void reset() noexcept override {}
  bool correct(const PositionMeasurement& input, const GeoPoint& origin,
               PositionMeasurement* output, CorrectionOutcome* outcome) const override;
  const CorrectionConfig& config() const noexcept override { return config_; }

 private:
  CorrectionConfig config_;
};

/// Deterministic ENU offset plugin used to validate correction plumbing and as
/// a local fallback when a correction service only provides per-fix offsets.
class EnuBiasCorrection : public CorrectionAlgorithm {
 public:
  explicit EnuBiasCorrection(const CorrectionConfig& config = CorrectionConfig{});
  const char* name() const noexcept override { return algorithm_names::kCorrectionEnuBias; }
  void reset() noexcept override {}
  bool correct(const PositionMeasurement& input, const GeoPoint& origin,
               PositionMeasurement* output, CorrectionOutcome* outcome) const override;
  const CorrectionConfig& config() const noexcept override { return config_; }
  bool update_config(const CorrectionConfig& config) override;

 private:
  CorrectionConfig config_;
};

}  // namespace location_sdk
