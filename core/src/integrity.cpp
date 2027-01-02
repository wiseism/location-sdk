#include "location_sdk/integrity.hpp"

#include <algorithm>
#include <cmath>

namespace location_sdk {
namespace {

int distinct_flag_count(std::uint32_t flags) noexcept {
  int count = 0;
  while (flags != 0u) {
    flags &= flags - 1u;
    ++count;
  }
  return count;
}

std::uint32_t all_known_flags() noexcept {
  return kIntegrityMockLocation | kIntegrityDeveloperOptions | kIntegrityUsbDebugging |
         kIntegrityEmulator | kIntegrityRootedOrJailbroken | kIntegrityVirtualLocationApp |
         kIntegrityVpnOrProxy | kIntegrityMockTime;
}

}  // namespace

const char* integrity_flag_name(std::uint32_t flags) {
  if (flags & kIntegrityMockLocation) return "mock_location";
  if (flags & kIntegrityVirtualLocationApp) return "virtual_location_app";
  if (flags & kIntegrityRootedOrJailbroken) return "rooted_or_jailbroken";
  if (flags & kIntegrityEmulator) return "emulator";
  if (flags & kIntegrityDeveloperOptions) return "developer_options";
  if (flags & kIntegrityUsbDebugging) return "usb_debugging";
  if (flags & kIntegrityVpnOrProxy) return "vpn_or_proxy";
  if (flags & kIntegrityMockTime) return "mock_time";
  if (flags != kIntegrityOk) return "unknown_integrity_flag";
  return "ok";
}

RuleBasedIntegrity::RuleBasedIntegrity(const IntegrityConfig& config) : config_(config) {}

IntegrityDecision RuleBasedIntegrity::evaluate(const IntegritySignals& signals) const {
  IntegrityDecision decision;
  decision.observed_flags = signals.flags;
  decision.blocking_flags = signals.flags & config_.blocking_flags;
  decision.integrity = integrity_flag_name(signals.flags);

  double risk = 0.2 * static_cast<double>(distinct_flag_count(signals.flags));
  if (!signals.gnss_wifi_imu_consistent) risk += 0.4;
  const double min_trust = std::isfinite(config_.min_trust) ? std::max(0.0, config_.min_trust) : 0.5;
  if (!std::isfinite(signals.trust) || signals.trust < min_trust) risk += 0.3;
  decision.risk_score = std::max(0.0, std::min(1.0, risk));

  if (decision.blocking_flags != 0u) {
    decision.allowed = false;
    decision.reason = integrity_flag_name(decision.blocking_flags);
    return decision;
  }
  if (config_.block_inconsistent_sources && !signals.gnss_wifi_imu_consistent) {
    decision.allowed = false;
    decision.integrity = "inconsistent_sources";
    decision.reason = "inconsistent_sources";
    return decision;
  }
  if (!std::isfinite(signals.trust) || signals.trust < min_trust) {
    decision.allowed = false;
    decision.integrity = "untrusted_source";
    decision.reason = "untrusted_source";
    return decision;
  }
  decision.allowed = true;
  decision.reason = "ok";
  return decision;
}

StrictIntegrity::StrictIntegrity(const IntegrityConfig& config) : RuleBasedIntegrity(config) {
  config_.blocking_flags |= all_known_flags();
}

IntegrityDecision StrictIntegrity::evaluate(const IntegritySignals& signals) const {
  IntegrityDecision decision = RuleBasedIntegrity::evaluate(signals);
  if (!signals.server_time_verified && decision.allowed) {
    decision.allowed = false;
    decision.integrity = "unverified_server_time";
    decision.reason = "unverified_server_time";
    decision.risk_score = std::max(decision.risk_score, 0.6);
  }
  return decision;
}

ConsistencyResult evaluate_source_consistency(const ConsistencyInput& input,
                                               const ConsistencyConfig& config) {
  ConsistencyResult result;
  if (!input.has_gnss || !input.has_network) {
    result.consistent = true;
    result.reason = "insufficient_sources";
    return result;
  }
  const double dx = input.gnss_position_m.x - input.network_position_m.x;
  const double dy = input.gnss_position_m.y - input.network_position_m.y;
  result.position_gap_m = std::hypot(dx, dy);
  result.time_gap_s = std::fabs(input.gnss_timestamp_s - input.network_timestamp_s);
  const double max_gap =
      std::isfinite(config.max_position_gap_m) && config.max_position_gap_m > 0.0
          ? config.max_position_gap_m
          : 150.0;
  const double max_time =
      std::isfinite(config.max_time_gap_s) && config.max_time_gap_s > 0.0
          ? config.max_time_gap_s
          : 30.0;
  if (result.time_gap_s > max_time) {
    result.consistent = false;
    result.reason = "stale_sources";
    return result;
  }
  if (result.position_gap_m > max_gap) {
    result.consistent = false;
    result.reason = "position_gap";
    return result;
  }
  result.consistent = true;
  result.reason = "ok";
  return result;
}

}  // namespace location_sdk
