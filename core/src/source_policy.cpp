#include "location_sdk/source_policy.hpp"

#include <algorithm>
#include <cmath>

namespace location_sdk {
namespace {

double positive_or(double value, double fallback) noexcept {
  return std::isfinite(value) && value > 0.0 ? value : fallback;
}

double clamp_unit(double value) noexcept { return std::max(0.0, std::min(1.0, value)); }

}  // namespace

bool is_network_source(PositionSource source) noexcept {
  return source == PositionSource::kWifi || source == PositionSource::kCell ||
         source == PositionSource::kBluetooth;
}

StrictSourcePolicy::StrictSourcePolicy(const SourcePolicyConfig& config) : config_(config) {}

bool StrictSourcePolicy::update_config(const SourcePolicyConfig& config) {
  config_ = config;
  return true;
}

SourcePolicyDecision StrictSourcePolicy::evaluate(const SourcePolicyInput& /*input*/) const {
  return SourcePolicyDecision{};
}

NetworkFallbackPolicy::NetworkFallbackPolicy(const SourcePolicyConfig& config) : config_(config) {}

bool NetworkFallbackPolicy::update_config(const SourcePolicyConfig& config) {
  config_ = config;
  return true;
}

SourcePolicyDecision NetworkFallbackPolicy::evaluate(const SourcePolicyInput& input) const {
  SourcePolicyDecision decision;
  if (!is_network_source(input.source)) return decision;
  if (!config_.allow_network_sources) {
    decision.accept = false;
    decision.reason = "network_source_disabled";
    return decision;
  }
  const double fallback_after = positive_or(config_.fallback_after_s, 3.0);
  const double trust_scale = positive_or(config_.network_trust_scale, 1.0);
  const double accuracy_scale = positive_or(config_.network_accuracy_scale, 1.0);
  const double gnss_age = std::isfinite(input.gnss_age_s) ? input.gnss_age_s : fallback_after;
  if (!input.has_gnss_fix || gnss_age >= fallback_after) {
    decision.accept = true;
    decision.trust_scale = trust_scale;
    decision.accuracy_scale = accuracy_scale;
    decision.reason = "gnss_gap_network_fallback";
    return decision;
  }
  decision.reason = "gnss_available";
  return decision;
}

}  // namespace location_sdk
