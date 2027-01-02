#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "location_sdk/algorithm_base.hpp"
#include "location_sdk/attendance.hpp"
#include "location_sdk/cloud.hpp"
#include "location_sdk/location_engine.hpp"

namespace location_sdk {

/// Options shared by circle and polygon geofences in the unified client API.
struct FenceOptions {
  int64_t min_dwell_ms = 0;
  int64_t exit_grace_ms = 0;
  double enter_margin_m = 0.0;
  double exit_margin_m = 0.0;
};

/// Configuration for LocationClient. Keeping origin and engine options in one
/// object gives every platform binding the same construction contract.
struct LocationClientConfig {
  GeoPoint origin{};
  EngineConfig engine{};
  /// Optional cloud fence/audit verifier. Null keeps cloud evaluation disabled.
  std::shared_ptr<CloudFenceVerifier> cloud_verifier;
};

/// Module-level metadata and discovery helpers shared by all platform facades.
class LocationSdk {
 public:
  static const char* version() noexcept;
  static std::vector<AlgorithmDescriptor> available_algorithms();
  static std::string default_algorithm_name(AlgorithmCategory category);
  static EngineConfig default_config();
};

/// Canonical C++ facade mirroring the cross-platform LocationClient contract.
///
/// The lower-level LocationEngine remains available for callers that need
/// direct access to plugins, filter state, or RTS smoothing. LocationClient
/// owns the high-level lifecycle: configuration, ingest, fences, polled events
/// and reset. For an invalid plugin selection the constructor throws
/// std::invalid_argument (C++ exception model); language bindings convert that
/// into their documented nullable/invalid-client contract.
class LocationClient {
 public:
  explicit LocationClient(const LocationClientConfig& config);

  /// Flush filter/PDR/fence state and drop queued geofence events.
  void reset();

  bool add_circle_fence(const std::string& id, Vec2 center_m, double radius_m,
                        const FenceOptions& options = FenceOptions{});
  bool add_polygon_fence(const std::string& id, const std::vector<Vec2>& vertices_m,
                         const FenceOptions& options = FenceOptions{});
  bool remove_fence(const std::string& id);
  bool has_fence(const std::string& id) const noexcept;
  GeofenceState geofence_state(const std::string& id) const;

  LocationEstimate ingest(const PositionMeasurement& measurement);
  LocationEstimate ingest_nmea(std::string_view line, double timestamp_s);
  LocationEstimate ingest_imu(const ImuSample& sample);
  IndoorState ingest_environment(const EnvironmentSample& sample);

  /// Optional cloud-side fence evaluation/audit. Returns kDisabled when no
  /// verifier is configured; otherwise delegates to the configured provider.
  CloudGeofenceResponse verify_fence_cloud(const std::string& fence_id, const GeoPoint& position,
                                           double timestamp_s, double accuracy_m,
                                           const std::string& integrity = "ok") const;

  /// Drain up to max_events queued geofence transitions.
  std::vector<GeofenceEvent> poll_events(std::size_t max_events = 8);

  const EngineConfig& config() const noexcept { return engine_.config(); }
  const LocationEngine& engine() const noexcept { return engine_; }
  LocationEngine& engine() noexcept { return engine_; }

 private:
  LocationEngine engine_;
  std::shared_ptr<CloudFenceVerifier> cloud_verifier_;
  std::vector<GeofenceEvent> pending_events_;
};

}  // namespace location_sdk
