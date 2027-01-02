#include "location_sdk/location_client.hpp"

#include <algorithm>
#include <utility>

#include "location_sdk/algorithm_registry.hpp"
#include "location_sdk/version.hpp"

namespace location_sdk {
namespace {

GeofenceConfig to_geofence_config(const FenceOptions& options) {
  GeofenceConfig config;
  config.min_dwell_ms = options.min_dwell_ms < 0 ? 0 : options.min_dwell_ms;
  config.exit_grace_ms = options.exit_grace_ms < 0 ? 0 : options.exit_grace_ms;
  config.enter_margin_m = options.enter_margin_m;
  config.exit_margin_m = options.exit_margin_m;
  return config;
}

}  // namespace

const char* LocationSdk::version() noexcept { return version_string(); }

std::vector<AlgorithmDescriptor> LocationSdk::available_algorithms() {
  return AlgorithmRegistry::instance().list_all();
}

std::string LocationSdk::default_algorithm_name(AlgorithmCategory category) {
  return AlgorithmRegistry::instance().default_name(category);
}

EngineConfig LocationSdk::default_config() { return EngineConfig{}; }

LocationClient::LocationClient(const LocationClientConfig& config)
    : engine_(config.origin, config.engine), cloud_verifier_(config.cloud_verifier) {}

void LocationClient::reset() {
  engine_.reset();
  pending_events_.clear();
}

bool LocationClient::add_circle_fence(const std::string& id, Vec2 center_m, double radius_m,
                                      const FenceOptions& options) {
  const Geofence fence = Geofence::circle(center_m, radius_m);
  return engine_.add_geofence(id, fence, to_geofence_config(options));
}

bool LocationClient::add_polygon_fence(const std::string& id, const std::vector<Vec2>& vertices_m,
                                       const FenceOptions& options) {
  return engine_.add_geofence(id, Geofence::polygon(vertices_m), to_geofence_config(options));
}

bool LocationClient::remove_fence(const std::string& id) { return engine_.remove_geofence(id); }

bool LocationClient::has_fence(const std::string& id) const noexcept { return engine_.has_geofence(id); }

GeofenceState LocationClient::geofence_state(const std::string& id) const {
  return engine_.geofence_state(id);
}

LocationEstimate LocationClient::ingest(const PositionMeasurement& measurement) {
  return engine_.ingest(measurement, &pending_events_);
}

LocationEstimate LocationClient::ingest_nmea(std::string_view line, double timestamp_s) {
  return engine_.ingest_nmea(line, timestamp_s, &pending_events_);
}

LocationEstimate LocationClient::ingest_imu(const ImuSample& sample) { return engine_.ingest_imu(sample); }

IndoorState LocationClient::ingest_environment(const EnvironmentSample& sample) {
  return engine_.ingest_environment(sample);
}

CloudGeofenceResponse LocationClient::verify_fence_cloud(const std::string& fence_id,
                                                         const GeoPoint& position, double timestamp_s,
                                                         double accuracy_m,
                                                         const std::string& integrity) const {
  if (!cloud_verifier_) {
    CloudGeofenceResponse response;
    response.status = CloudVerificationStatus::kDisabled;
    response.reason = "no_cloud_verifier";
    return response;
  }
  CloudGeofenceRequest request;
  request.fence_id = fence_id;
  request.position = position;
  request.timestamp_s = timestamp_s;
  request.accuracy_m = accuracy_m;
  request.integrity = integrity;
  return cloud_verifier_->verify(request);
}

std::vector<GeofenceEvent> LocationClient::poll_events(std::size_t max_events) {
  if (max_events == 0 || pending_events_.empty()) return {};
  const std::size_t count = std::min(max_events, pending_events_.size());
  std::vector<GeofenceEvent> out(pending_events_.begin(), pending_events_.begin() + static_cast<std::ptrdiff_t>(count));
  pending_events_.erase(pending_events_.begin(), pending_events_.begin() + static_cast<std::ptrdiff_t>(count));
  return out;
}

}  // namespace location_sdk
