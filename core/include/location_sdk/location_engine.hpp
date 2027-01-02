#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "location_sdk/algorithm_base.hpp"
#include "location_sdk/coordinates.hpp"
#include "location_sdk/correction.hpp"
#include "location_sdk/fusion.hpp"
#include "location_sdk/geofence.hpp"
#include "location_sdk/indoor.hpp"
#include "location_sdk/kalman_filter.hpp"
#include "location_sdk/nmea.hpp"
#include "location_sdk/outlier_detector.hpp"
#include "location_sdk/pdr.hpp"
#include "location_sdk/source_policy.hpp"
#include "location_sdk/types.hpp"

namespace location_sdk {

struct EngineConfig {
  KalmanConfig kalman;
  OutlierConfig outlier;
  FusionConfig fusion;
  PdrConfig pdr;
  CorrectionConfig correction;
  SourcePolicyConfig source_policy;
  IndoorConfig indoor;
  /// Only measurements within this age (seconds) are fused together; older
  /// measurements still constrain the filter through the Kalman state.
  double fusion_window_s = 0.75;
  /// Enable IMU dead-reckoning fallback in ingest_imu().
  bool enable_pdr = false;
  /// Fall back to PDR only after GNSS has been missing for this long (seconds).
  double gnss_gap_pdr_after_s = 3.0;
  /// Assumed relative PDR displacement error when reporting PDR-only accuracy.
  double pdr_drift_ratio = 0.15;

  /// Pluggable algorithm selections. Empty strings select the category default,
  /// and unknown names cause construction to fail with std::invalid_argument.
  std::string outlier_algorithm = algorithm_names::kOutlierDefault;
  std::string fusion_algorithm = algorithm_names::kFusionDefault;
  std::string filter_algorithm = algorithm_names::kFilterDefault;
  std::string pdr_algorithm = algorithm_names::kPdrDefault;
  std::string geofence_algorithm = algorithm_names::kGeofenceDefault;
  std::string correction_algorithm = algorithm_names::kCorrectionDefault;
  std::string source_policy_algorithm = algorithm_names::kSourcePolicyDefault;
  std::string indoor_algorithm = algorithm_names::kIndoorDefault;
};

struct LocationEstimate {
  bool valid = false;
  double timestamp_s = 0.0;
  GeoPoint geo;
  Vec2 position_m{};   ///< local ENU meters (East, North)
  Vec2 velocity_mps{};
  double accuracy_m = 0.0;  ///< sqrt(trace(position covariance))
  math::Mat<2, 2> covariance{};
  double nis = 0.0;
  bool measurement_accepted = false;
  bool outlier_rejected = false;
  OutlierReason outlier_reason = OutlierReason::kNone;
  bool kalman_gated = false;
  bool pdr_only = false;
  PositionSource source = PositionSource::kUnknown;
};

struct GeofenceEvent {
  std::string geofence_id;
  GeofenceEventType type = GeofenceEventType::kNone;
  int64_t timestamp_ms = 0;
  Vec2 position_m{};
  double signed_distance_m = 0.0;
  double inside_probability = 0.0;
  int64_t inside_duration_ms = 0;
};

/// End-to-end positioning engine:
/// local projection -> outlier gate -> multi-source fusion -> Kalman filter ->
/// estimate output + geofence state machines (+ optional PDR fallback).
class LocationEngine {
 public:
  explicit LocationEngine(const GeoPoint& origin, const EngineConfig& config = EngineConfig{});

  void reset();
  void set_origin(const GeoPoint& origin);
  const GeoPoint& origin() const noexcept { return origin_; }

  /// Add or replace a geofence by id. Returns false for empty id or invalid fence.
  bool add_geofence(const std::string& id, const Geofence& fence, const GeofenceConfig& config = GeofenceConfig{});
  bool remove_geofence(const std::string& id);
  std::size_t geofence_count() const noexcept { return geofences_.size(); }
  bool has_geofence(const std::string& id) const noexcept;
  GeofenceState geofence_state(const std::string& id) const;

  /// Ingest one position measurement. Optionally collects geofence events.
  LocationEstimate ingest(const PositionMeasurement& measurement, std::vector<GeofenceEvent>* events = nullptr);

  /// Ingest a raw NMEA line. A valid GGA/RMC sentence produces a GNSS measurement
  /// using `timestamp_s`; other sentences only update parser state.
  LocationEstimate ingest_nmea(std::string_view line, double timestamp_s,
                               std::vector<GeofenceEvent>* events = nullptr);

  /// Feed an IMU sample. When PDR is enabled and GNSS is stale, a PDR-only
  /// estimate is returned on step detection (valid=false otherwise).
  LocationEstimate ingest_imu(const ImuSample& sample);

  /// Feed an environment sample (currently barometric pressure) to the
  /// configured indoor plugin. Returns the latest indoor/floor state.
  IndoorState ingest_environment(const EnvironmentSample& sample);
  const IndoorState& indoor_state() const noexcept { return indoor_state_; }
  /// Runtime configuration updates used by NRTK/correction streams and network
  /// policy tuning. Return false when the active plugin does not support it.
  bool update_correction_config(const CorrectionConfig& config);
  bool update_source_policy_config(const SourcePolicyConfig& config);
  /// Calibrate the active indoor plugin with a known reference pressure (hPa).
  bool calibrate_barometer(double reference_pressure_hpa);

  /// Offline smoothing over the recorded filter history (RTS smoother).
  std::vector<FilterAlgorithm::SmoothedEstimate> smooth() const { return filter_->smooth(); }

  const FilterAlgorithm& filter() const noexcept { return *filter_; }
  const PdrAlgorithm& pdr() const noexcept { return *pdr_; }
  PdrAlgorithm& pdr() noexcept { return *pdr_; }
  const NmeaParser& nmea_parser() const noexcept { return nmea_; }
  const OutlierAlgorithm& outlier_detector() const noexcept { return *outlier_; }
  const FusionAlgorithm& fusion_algorithm() const noexcept { return *fusion_; }
  const CorrectionAlgorithm& correction_algorithm() const noexcept { return *correction_; }
  const SourcePolicyAlgorithm& source_policy_algorithm() const noexcept { return *source_policy_; }
  const IndoorAlgorithm& indoor_algorithm() const noexcept { return *indoor_; }
  const FusionConfig& fusion_config() const noexcept { return config_.fusion; }
  const EngineConfig& config() const noexcept { return config_; }

  /// Heuristic GNSS accuracy from NMEA quality indicators (meters, 1-sigma).
  static double nmea_accuracy_m(const NmeaFix& fix) noexcept;

 private:
  struct GeofenceEntry {
    std::string id;
    std::unique_ptr<GeofenceAlgorithm> monitor;
  };

  LocationEstimate make_estimate(double timestamp_s) const;
  void update_geofences(double timestamp_s, const Vec2& position_m, double accuracy_1sigma_m,
                        std::vector<GeofenceEvent>* events);

  GeoPoint origin_;
  EngineConfig config_;
  std::unique_ptr<OutlierAlgorithm> outlier_;
  std::unique_ptr<FusionAlgorithm> fusion_;
  std::unique_ptr<FilterAlgorithm> filter_;
  std::unique_ptr<PdrAlgorithm> pdr_;
  std::unique_ptr<CorrectionAlgorithm> correction_;
  std::unique_ptr<SourcePolicyAlgorithm> source_policy_;
  std::unique_ptr<IndoorAlgorithm> indoor_;
  IndoorState indoor_state_;
  NmeaParser nmea_;
  std::vector<LocalMeasurement> recent_;
  std::vector<GeofenceEntry> geofences_;
  bool has_last_fix_ = false;
  double last_fix_timestamp_s_ = 0.0;
  double last_fix_accuracy_m_ = 20.0;
  bool has_last_gnss_fix_ = false;
  double last_gnss_timestamp_s_ = 0.0;
};

}  // namespace location_sdk