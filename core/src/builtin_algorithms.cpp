#include "location_sdk/algorithm_registry.hpp"

#include <memory>

#include "location_sdk/fusion.hpp"
#include "location_sdk/geofence.hpp"
#include "location_sdk/kalman_filter.hpp"
#include "location_sdk/outlier_detector.hpp"
#include "location_sdk/pdr.hpp"

namespace location_sdk {
namespace {

class SpeedGateOutlierDetector : public OutlierDetector {
 public:
  explicit SpeedGateOutlierDetector(const OutlierConfig& config) : OutlierDetector(adjusted(config)) {}
  const char* name() const noexcept override { return algorithm_names::kOutlierSpeedGate; }

 private:
  static OutlierConfig adjusted(OutlierConfig config) {
    config.enable_hampel = false;
    return config;
  }
};

class WeightedMeanFusion : public MultiSourceFusion {
 public:
  explicit WeightedMeanFusion(const FusionConfig& config) : MultiSourceFusion(adjusted(config)) {}
  const char* name() const noexcept override { return algorithm_names::kFusionWeightedMean; }

 private:
  static FusionConfig adjusted(FusionConfig config) {
    config.use_huber = false;
    return config;
  }
};

class FixedQKalmanFilter : public KalmanFilter2D {
 public:
  explicit FixedQKalmanFilter(const KalmanConfig& config) : KalmanFilter2D(adjusted(config)) {}
  const char* name() const noexcept override { return algorithm_names::kFilterFixedQ; }

 private:
  static KalmanConfig adjusted(KalmanConfig config) {
    config.adaptive_process_noise = false;
    return config;
  }
};

class FixedStridePdrEstimator : public PdrEstimator {
 public:
  explicit FixedStridePdrEstimator(const PdrConfig& config) : PdrEstimator(adjusted(config)) {}
  const char* name() const noexcept override { return algorithm_names::kPdrFixedStride; }

 private:
  static PdrConfig adjusted(PdrConfig config) {
    if (!(config.fixed_step_length_m > 0.0)) config.fixed_step_length_m = 0.7;
    return config;
  }
};

class InstantGeofenceMonitor : public GeofenceMonitor {
 public:
  InstantGeofenceMonitor(const Geofence& fence, const GeofenceConfig& config)
      : GeofenceMonitor(fence, adjusted(config)) {}
  const char* name() const noexcept override { return algorithm_names::kGeofenceInstant; }

 private:
  static GeofenceConfig adjusted(GeofenceConfig config) {
    config.enter_margin_m = 0.0;
    config.exit_margin_m = 0.0;
    config.use_confidence = false;
    config.min_dwell_ms = 0;
    config.exit_grace_ms = 0;
    return config;
  }
};

}  // namespace

void register_builtin_algorithms(AlgorithmRegistry& registry) {
  registry.register_outlier(
      algorithm_names::kOutlierDefault,
      "Accuracy, jump and implied-speed gates plus Hampel step-speed filter",
      [](const OutlierConfig& config) { return std::make_unique<OutlierDetector>(config); }, true);
  registry.register_outlier(
      algorithm_names::kOutlierSpeedGate,
      "Accuracy, jump and implied-speed gates without Hampel filtering",
      [](const OutlierConfig& config) { return std::make_unique<SpeedGateOutlierDetector>(config); },
      false);

  registry.register_fusion(
      algorithm_names::kFusionDefault,
      "Inverse-variance recency-weighted fusion with Huber IRLS",
      [](const FusionConfig& config) { return std::make_unique<MultiSourceFusion>(config); }, true);
  registry.register_fusion(
      algorithm_names::kFusionWeightedMean,
      "Inverse-variance recency-weighted fusion without Huber reweighting",
      [](const FusionConfig& config) { return std::make_unique<WeightedMeanFusion>(config); },
      false);

  registry.register_filter(
      algorithm_names::kFilterDefault,
      "2D constant-velocity Kalman filter with adaptive process noise and NIS gate",
      [](const KalmanConfig& config) { return std::make_unique<KalmanFilter2D>(config); }, true);
  registry.register_filter(
      algorithm_names::kFilterFixedQ,
      "2D constant-velocity Kalman filter with fixed process noise",
      [](const KalmanConfig& config) { return std::make_unique<FixedQKalmanFilter>(config); },
      false);

  registry.register_pdr(
      algorithm_names::kPdrDefault,
      "Step peak detection with Weinberg step length and gyro heading",
      [](const PdrConfig& config) { return std::make_unique<PdrEstimator>(config); }, true);
  registry.register_pdr(
      algorithm_names::kPdrFixedStride,
      "Step peak detection with fixed 0.7 m stride when stride is unset",
      [](const PdrConfig& config) { return std::make_unique<FixedStridePdrEstimator>(config); },
      false);

  registry.register_geofence(
      algorithm_names::kGeofenceDefault,
      "Signed-distance geofence with confidence, hysteresis, dwell and grace periods",
      [](const Geofence& fence, const GeofenceConfig& config) {
        return std::make_unique<GeofenceMonitor>(fence, config);
      },
      true);
  registry.register_geofence(
      algorithm_names::kGeofenceInstant,
      "Exact boundary geofence with no confidence or hysteresis gating",
      [](const Geofence& fence, const GeofenceConfig& config) {
        return std::make_unique<InstantGeofenceMonitor>(fence, config);
      },
      false);

  registry.register_correction(
      algorithm_names::kCorrectionDefault,
      "Pass-through GNSS correction (no external service)",
      [](const CorrectionConfig& config) { return std::make_unique<PassThroughCorrection>(config); }, true);
  registry.register_correction(
      algorithm_names::kCorrectionEnuBias,
      "Apply configured ENU correction offsets and accuracy scale before fusion",
      [](const CorrectionConfig& config) { return std::make_unique<EnuBiasCorrection>(config); }, false);

  registry.register_source_policy(
      algorithm_names::kSourcePolicyDefault,
      "Accept every source with original trust and accuracy",
      [](const SourcePolicyConfig& config) { return std::make_unique<StrictSourcePolicy>(config); }, true);
  registry.register_source_policy(
      algorithm_names::kSourcePolicyNetworkFallback,
      "Use Wi-Fi/cell/BLE fallback with trust and accuracy scaling when GNSS is stale",
      [](const SourcePolicyConfig& config) { return std::make_unique<NetworkFallbackPolicy>(config); }, false);

  registry.register_indoor(
      algorithm_names::kIndoorDefault,
      "Indoor and floor estimation disabled",
      [](const IndoorConfig& config) { return std::make_unique<PassThroughIndoor>(config); }, true);
  registry.register_indoor(
      algorithm_names::kIndoorBarometricFloor,
      "Barometric relative altitude and hysteresis-based floor estimation",
      [](const IndoorConfig& config) { return std::make_unique<BarometricFloorIndoor>(config); }, false);
  registry.register_indoor(
      algorithm_names::kIndoorFingerprint,
      "Offline Wi-Fi/BLE/magnetic fingerprint key to floor/zone mapping",
      [](const IndoorConfig& config) { return std::make_unique<FingerprintIndoor>(config); }, false);

  registry.register_integrity(
      algorithm_names::kIntegrityDefault,
      "Rule-based anti-cheat flags, source consistency and trust threshold",
      [](const IntegrityConfig& config) { return std::make_unique<RuleBasedIntegrity>(config); }, true);
  registry.register_integrity(
      algorithm_names::kIntegrityStrict,
      "Strict anti-cheat: reject all known flags and unverified server time",
      [](const IntegrityConfig& config) { return std::make_unique<StrictIntegrity>(config); }, false);
}

}  // namespace location_sdk
