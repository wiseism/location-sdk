#pragma once

#include <cstdint>
#include <string>

#include "location_sdk/types.hpp"

namespace location_sdk {

enum class CloudVerificationStatus : std::uint8_t {
  kDisabled = 0,
  kVerified = 1,
  kRejected = 2,
  kUnavailable = 3,
};

/// Optional productized cloud capability: server-side polygon fence
/// evaluation, place-visit detection, trip/ETA and signed audit. The SDK keeps
/// a provider-agnostic contract so customers can plug their own backend.
struct CloudGeofenceRequest {
  std::string fence_id;
  GeoPoint position;
  double timestamp_s = 0.0;
  double accuracy_m = 0.0;
  std::string integrity = "ok";
};

struct CloudGeofenceResponse {
  CloudVerificationStatus status = CloudVerificationStatus::kDisabled;
  bool inside = false;
  double confidence = 0.0;
  std::string reason = "disabled";
  std::string signature;  ///< Optional server signature / audit receipt.
};

class CloudFenceVerifier {
 public:
  virtual ~CloudFenceVerifier() = default;
  virtual CloudGeofenceResponse verify(const CloudGeofenceRequest& request) const = 0;
};

/// Default no-op verifier: cloud evaluation is optional and off by default.
class DisabledCloudFenceVerifier final : public CloudFenceVerifier {
 public:
  CloudGeofenceResponse verify(const CloudGeofenceRequest& request) const override;
};

}  // namespace location_sdk
