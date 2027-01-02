#pragma once

#include <string>
#include <vector>

#include "location_sdk/algorithm_base.hpp"
#include "location_sdk/types.hpp"

namespace location_sdk {

/// Registered Wi-Fi/BLE/magnetic fingerprint key mapped to an indoor location.
struct FingerprintZone {
  std::string key;       ///< BSSID/beacon UUID/geohash-like fingerprint key.
  std::string floor_id;  ///< Optional human-readable floor identifier.
  int floor = 0;
  bool indoor = true;
  double confidence = 0.9;
};

/// Environment observations for indoor/floor plugins. Pressure, fingerprint
/// key and indoor hint are all optional and combined by the selected plugin.
struct EnvironmentSample {
  double timestamp_s = 0.0;
  double pressure_hpa = 0.0;
  bool has_pressure = false;
  /// -1 unknown, 0 outdoor, 1 indoor (optional caller/fingerprint hint).
  int indoor_hint = -1;
  /// Optional Wi-Fi/BLE/magnetic fingerprint lookup key.
  std::string fingerprint_key;
};

/// Configuration for built-in indoor/floor plugins.
struct IndoorConfig {
  double reference_pressure_hpa = 1013.25;
  double floor_height_m = 3.0;
  /// Deadband around floor boundaries to avoid floor flapping near transitions.
  double pressure_hysteresis_hpa = 0.05;
  double reference_altitude_m = 0.0;
  /// Offline fingerprint zone table used by `fingerprint_indoor`.
  std::vector<FingerprintZone> fingerprint_zones;
};

/// Latest indoor/floor state produced by an indoor plugin.
struct IndoorState {
  bool valid = false;
  bool floor_known = false;
  int floor = 0;  ///< 0 ground, positive floors above, negative basements.
  std::string floor_id;
  bool indoor = false;
  double indoor_confidence = 0.0;
  double relative_altitude_m = 0.0;
  double pressure_hpa = 0.0;
  std::string source;  ///< "barometric", "fingerprint", ...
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
  /// Optional runtime calibration (e.g. ground-floor reference pressure).
  virtual bool calibrate(double /*reference_pressure_hpa*/) { return false; }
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
  bool calibrate(double reference_pressure_hpa) override;

 private:
  IndoorConfig config_;
  IndoorState state_;
};

/// Offline fingerprint plugin mapping `EnvironmentSample::fingerprint_key` to
/// a configured floor/zone. Unknown keys return false and keep previous state.
class FingerprintIndoor : public IndoorAlgorithm {
 public:
  explicit FingerprintIndoor(const IndoorConfig& config = IndoorConfig{});
  const char* name() const noexcept override { return algorithm_names::kIndoorFingerprint; }
  void reset() noexcept override;
  bool update(const EnvironmentSample& sample, IndoorState* out) override;
  const IndoorState& state() const noexcept override { return state_; }
  const IndoorConfig& config() const noexcept override { return config_; }

 private:
  IndoorConfig config_;
  IndoorState state_;
};

/// Minimal indoor map/POI protocol shared by apps and mapping providers.
struct IndoorPoi {
  std::string id;
  std::string name;
  std::string floor_id;
  std::string category;
  int floor = 0;
  Vec2 position_m{};
};

/// In-memory indoor map index: floor metadata and POI nearest lookup.
class IndoorMap {
 public:
  bool add_floor(const std::string& floor_id, int floor, const std::string& name = "");
  bool add_poi(const IndoorPoi& poi);
  bool remove_poi(const std::string& id);
  const IndoorPoi* find_poi(const std::string& id) const noexcept;
  const IndoorPoi* nearest_poi(Vec2 position_m, int floor, double max_radius_m) const noexcept;
  std::vector<IndoorPoi> pois_on_floor(int floor) const;
  std::size_t floor_count() const noexcept { return floors_.size(); }
  std::size_t poi_count() const noexcept { return pois_.size(); }
  void clear() noexcept;

 private:
  struct FloorInfo {
    std::string floor_id;
    std::string name;
    int floor = 0;
  };
  std::vector<FloorInfo> floors_;
  std::vector<IndoorPoi> pois_;
};

}  // namespace location_sdk
