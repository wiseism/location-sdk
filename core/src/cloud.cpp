#include "location_sdk/cloud.hpp"

namespace location_sdk {

CloudGeofenceResponse DisabledCloudFenceVerifier::verify(
    const CloudGeofenceRequest& /*request*/) const {
  CloudGeofenceResponse response;
  response.status = CloudVerificationStatus::kDisabled;
  response.inside = false;
  response.confidence = 0.0;
  response.reason = "cloud_verifier_disabled";
  return response;
}

}  // namespace location_sdk
