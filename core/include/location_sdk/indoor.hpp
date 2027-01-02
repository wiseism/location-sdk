#pragma once

#include "location_sdk/algorithm_base.hpp"
#include "location_sdk/types.hpp"

namespace location_sdk {

/// Environment observations for indoor/floor plugins. Pressure is optional;
/// future plugins can add Wi-Fi/BLE fingerprint payloads via their own config.
struct EnvironmentSample {
  double timestamp_s = 0.0;
  double pressure_hpa = 0.0;
  bool has_pressure = false;
  /// -1 unknown, 0 outdoor, 1 indoor (optional caller/fingerprint hint).
  int indoor_hint = -1;
};

/// Configuration for barometric floor estimation.
struct IndoorConfig {
  double reference_pressure_hpa = 1013.25;
  double floor_height_m = 3.0;
  /// Deadband around floor boundaries to avoid floor flapping near transitions.
  double pressure_hysteresis_hpa = 0.05;
  double reference_altitude_m = 0.0;
};

/// Latest indoor/floor state produced by an indoor plugin.
struct IndoorState {
  bool valid = false;
  bool floor_known = false;
  int floor = 0;  ///< 0 ground, positive floors above, negative basements.
  bool indoor = false;
  double indoor_confidence = 0.0;
  double relative_altitude_m = 0.0;
  double pressure_hpa = 0.0;
};

/// Pluggable indoor/floor estimation interface.
class IndoorAlgorithm : public Algorithm {
 public:
  AlgorithmCategory category() const noexcept override { return AlgorithmCategory::kIndoor; }
  /// Update state from an environment sample. Returns true when the plugin
  /// produced a valid state; false keeps the previous engine state.
  virtual bool update(const EnvironmentSample& sample, IndoorState* out) = 0;
  virtual const IndoorState& state() const noexcept = 0;
  virtual const IndoorConfig& config() const noexcept = 0;
};

/// Default plugin: indoor/floor estimation disabled, state stays invalid.
class PassThroughIndoor : public IndoorAlgorithm {
 public:
  explicit PassThroughIndoor(const IndoorConfig& config = IndoorConfig{});
  const char* name() const noexcept override { return algorithm_names::kIndoorDefault; }
  void reset() noexcept override;
  bool update(const EnvironmentSample& sample, IndoorState* out) override;
  const IndoorState& state() const noexcept override { return state_; }
  const IndoorConfig& config() const noexcept override { return config_; }

 private:
  IndoorConfig config_;
  IndoorState state_;
};

/// Barometric floor plugin using the international barometric altitude formula.
/// Indoor/outdoor classification uses only `indoor_hint`; a fingerprint plugin
/// can be registered separately to produce richer hints.
class BarometricFloorIndoor : public IndoorAlgorithm {
 public:
  explicit BarometricFloorIndoor(const IndoorConfig& config = IndoorConfig{});
  const char* name() const noexcept override { return algorithm_names::kIndoorBarometricFloor; }
  void reset() noexcept override;
  bool update(const EnvironmentSample& sample, IndoorState* out) override;
  const IndoorState& state() const noexcept override { return state_; }
  const IndoorConfig& config() const noexcept override { return config_; }

 private:
  IndoorConfig config_;
  IndoorState state_;
};

}  // namespace location_sdk
