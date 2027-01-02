#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace location_sdk {

/// Algorithm extension points. Every positioning algorithm in the SDK is
/// selected through one of these categories at engine construction time.
enum class AlgorithmCategory : std::uint8_t {
  kOutlier = 0,
  kFusion = 1,
  kFilter = 2,
  kPdr = 3,
  kGeofence = 4,
  kCorrection = 5,
  kSourcePolicy = 6,
  kIndoor = 7,
  kIntegrity = 8,
};

inline const char* to_string(AlgorithmCategory category) noexcept {
  switch (category) {
    case AlgorithmCategory::kOutlier:
      return "outlier";
    case AlgorithmCategory::kFusion:
      return "fusion";
    case AlgorithmCategory::kFilter:
      return "filter";
    case AlgorithmCategory::kPdr:
      return "pdr";
    case AlgorithmCategory::kGeofence:
      return "geofence";
    case AlgorithmCategory::kCorrection:
      return "correction";
    case AlgorithmCategory::kSourcePolicy:
      return "source_policy";
    case AlgorithmCategory::kIndoor:
      return "indoor";
    case AlgorithmCategory::kIntegrity:
      return "integrity";
  }
  return "unknown";
}

inline bool algorithm_category_from_string(std::string_view name, AlgorithmCategory* out) noexcept {
  if (out == nullptr) return false;
  if (name == "outlier") {
    *out = AlgorithmCategory::kOutlier;
    return true;
  }
  if (name == "fusion") {
    *out = AlgorithmCategory::kFusion;
    return true;
  }
  if (name == "filter") {
    *out = AlgorithmCategory::kFilter;
    return true;
  }
  if (name == "pdr") {
    *out = AlgorithmCategory::kPdr;
    return true;
  }
  if (name == "geofence") {
    *out = AlgorithmCategory::kGeofence;
    return true;
  }
  if (name == "correction") {
    *out = AlgorithmCategory::kCorrection;
    return true;
  }
  if (name == "source_policy") {
    *out = AlgorithmCategory::kSourcePolicy;
    return true;
  }
  if (name == "indoor") {
    *out = AlgorithmCategory::kIndoor;
    return true;
  }
  if (name == "integrity") {
    *out = AlgorithmCategory::kIntegrity;
    return true;
  }
  return false;
}

/// Metadata exposed to every platform binding for runtime discovery.
struct AlgorithmDescriptor {
  AlgorithmCategory category = AlgorithmCategory::kOutlier;
  std::string name;
  std::string description;
  bool is_default = false;
};

/// Common base for all pluggable algorithms.
class Algorithm {
 public:
  virtual ~Algorithm() = default;
  virtual const char* name() const noexcept = 0;
  virtual AlgorithmCategory category() const noexcept = 0;
  virtual void reset() = 0;
};

/// Canonical built-in algorithm names. Empty strings in configuration mean
/// "use the category default".
namespace algorithm_names {

inline constexpr const char* kOutlierDefault = "hampel_speed_gate";
inline constexpr const char* kOutlierSpeedGate = "speed_gate";
inline constexpr const char* kFusionDefault = "weighted_irls";
inline constexpr const char* kFusionWeightedMean = "weighted_mean";
inline constexpr const char* kFilterDefault = "kalman_cv";
inline constexpr const char* kFilterFixedQ = "kalman_cv_fixed_q";
inline constexpr const char* kPdrDefault = "weinberg_pdr";
inline constexpr const char* kPdrFixedStride = "fixed_stride_pdr";
inline constexpr const char* kGeofenceDefault = "hysteresis_sdf";
inline constexpr const char* kGeofenceInstant = "instant_geofence";
inline constexpr const char* kCorrectionDefault = "pass_through_correction";
inline constexpr const char* kCorrectionEnuBias = "enu_bias_correction";
inline constexpr const char* kSourcePolicyDefault = "strict_source_policy";
inline constexpr const char* kSourcePolicyNetworkFallback = "network_fallback_policy";
inline constexpr const char* kIndoorDefault = "pass_through_indoor";
inline constexpr const char* kIndoorBarometricFloor = "barometric_floor_indoor";
inline constexpr const char* kIndoorFingerprint = "fingerprint_indoor";
inline constexpr const char* kIntegrityDefault = "rule_based_integrity";
inline constexpr const char* kIntegrityStrict = "strict_integrity";

}  // namespace algorithm_names

}  // namespace location_sdk
