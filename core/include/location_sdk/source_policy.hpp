#pragma once

#include "location_sdk/algorithm_base.hpp"
#include "location_sdk/types.hpp"

namespace location_sdk {

/// Configuration for source policy / network fallback plugins.
struct SourcePolicyConfig {
  /// GNSS age (seconds) after which Wi-Fi/cell/BLE measurements are treated as
  /// a network fallback and have their trust/accuracy scaled.
  double fallback_after_s = 3.0;
  double network_trust_scale = 0.85;
  double network_accuracy_scale = 1.5;
  /// When false, non-GNSS network sources are rejected outright.
  bool allow_network_sources = true;
};

/// Context passed to a source policy plugin before outlier detection.
struct SourcePolicyInput {
  double timestamp_s = 0.0;
  PositionSource source = PositionSource::kUnknown;
  double accuracy_m = 10.0;
  double trust = 1.0;
  bool has_gnss_fix = false;
  double gnss_age_s = 0.0;
};

/// Decision returned by a source policy plugin.
struct SourcePolicyDecision {
  bool accept = true;
  double trust_scale = 1.0;
  double accuracy_scale = 1.0;
  std::string reason = "ok";
};

/// Pluggable policy deciding whether/how a source participates in fusion.
/// This is the extension point for system, third-party, or customer-owned
/// Wi-Fi/cell positioning data: the provider still supplies measurements,
/// while this plugin controls fallback and trust policy.
class SourcePolicyAlgorithm : public Algorithm {
 public:
  AlgorithmCategory category() const noexcept override { return AlgorithmCategory::kSourcePolicy; }
  virtual SourcePolicyDecision evaluate(const SourcePolicyInput& input) const = 0;
  virtual const SourcePolicyConfig& config() const noexcept = 0;
  virtual bool update_config(const SourcePolicyConfig& /*config*/) { return false; }
};

/// Default plugin preserving legacy behavior: every source is accepted with
/// its original trust and accuracy.
class StrictSourcePolicy : public SourcePolicyAlgorithm {
 public:
  explicit StrictSourcePolicy(const SourcePolicyConfig& config = SourcePolicyConfig{});
  const char* name() const noexcept override { return algorithm_names::kSourcePolicyDefault; }
  void reset() noexcept override {}
  SourcePolicyDecision evaluate(const SourcePolicyInput& input) const override;
  const SourcePolicyConfig& config() const noexcept override { return config_; }
  bool update_config(const SourcePolicyConfig& config) override;

 private:
  SourcePolicyConfig config_;
};

/// Network fallback plugin: when GNSS is missing or stale, Wi-Fi/cell/BLE
/// measurements are accepted with configurable trust and accuracy scaling.
class NetworkFallbackPolicy : public SourcePolicyAlgorithm {
 public:
  explicit NetworkFallbackPolicy(const SourcePolicyConfig& config = SourcePolicyConfig{});
  const char* name() const noexcept override { return algorithm_names::kSourcePolicyNetworkFallback; }
  void reset() noexcept override {}
  SourcePolicyDecision evaluate(const SourcePolicyInput& input) const override;
  const SourcePolicyConfig& config() const noexcept override { return config_; }
  bool update_config(const SourcePolicyConfig& config) override;

 private:
  SourcePolicyConfig config_;
};

/// Returns true for Wi-Fi, cell and Bluetooth sources.
bool is_network_source(PositionSource source) noexcept;

}  // namespace location_sdk
