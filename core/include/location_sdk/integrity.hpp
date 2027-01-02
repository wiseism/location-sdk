#pragma once

#include <cstdint>
#include <string>

#include "location_sdk/algorithm_base.hpp"
#include "location_sdk/types.hpp"

namespace location_sdk {

/// Device integrity flags reported by the client. Blocking semantics are
/// decided by the selected integrity plugin; default rule-based behavior keeps
/// developer options / USB debugging / VPN / mock time as audit-only signals.
enum AttendanceIntegrityFlag : std::uint32_t {
  kIntegrityOk = 0u,
  kIntegrityMockLocation = 1u << 0,
  kIntegrityDeveloperOptions = 1u << 1,
  kIntegrityUsbDebugging = 1u << 2,
  kIntegrityEmulator = 1u << 3,
  kIntegrityRootedOrJailbroken = 1u << 4,
  kIntegrityVirtualLocationApp = 1u << 5,
  kIntegrityVpnOrProxy = 1u << 6,
  kIntegrityMockTime = 1u << 7
};

/// Returns the first set integrity flag name (e.g. "mock_location"), or "ok".
const char* integrity_flag_name(std::uint32_t flags);

/// Configuration for integrity evaluation plugins.
struct IntegrityConfig {
  double min_trust = 0.5;
  /// Flags that cause rejection in rule_based_integrity. The strict plugin ORs
  /// the remaining known flags into this mask.
  std::uint32_t blocking_flags = kIntegrityMockLocation | kIntegrityVirtualLocationApp |
                                 kIntegrityRootedOrJailbroken | kIntegrityEmulator;
  bool block_inconsistent_sources = true;
};

/// Anti-cheat signals collected by the client/evidence chain.
struct IntegritySignals {
  std::uint32_t flags = kIntegrityOk;
  double trust = 1.0;
  /// GNSS/Wi-Fi/IMU trajectory consistency check result.
  bool gnss_wifi_imu_consistent = true;
  /// Whether the timestamp was checked against a trusted server clock.
  bool server_time_verified = true;
};

/// Integrity decision with audit-friendly evidence fields.
struct IntegrityDecision {
  bool allowed = true;
  std::uint32_t observed_flags = 0;
  std::uint32_t blocking_flags = 0;
  std::string integrity = "ok";  ///< First observed issue or "ok".
  std::string reason = "ok";     ///< First blocking reason or "ok".
  double risk_score = 0.0;       ///< Heuristic risk in [0, 1].
};

/// Pluggable anti-cheat / evidence-chain evaluator.
class IntegrityAlgorithm : public Algorithm {
 public:
  AlgorithmCategory category() const noexcept override { return AlgorithmCategory::kIntegrity; }
  virtual IntegrityDecision evaluate(const IntegritySignals& signals) const = 0;
  virtual const IntegrityConfig& config() const noexcept = 0;
};

/// Default rule-based evaluator preserving existing attendance semantics.
class RuleBasedIntegrity : public IntegrityAlgorithm {
 public:
  explicit RuleBasedIntegrity(const IntegrityConfig& config = IntegrityConfig{});
  const char* name() const noexcept override { return algorithm_names::kIntegrityDefault; }
  void reset() noexcept override {}
  IntegrityDecision evaluate(const IntegritySignals& signals) const override;
  const IntegrityConfig& config() const noexcept override { return config_; }

 protected:
  IntegrityConfig config_;
};

/// Strict evaluator: rejects every known integrity flag plus unverified
/// server time, in addition to inconsistent sources and low trust.
class StrictIntegrity : public RuleBasedIntegrity {
 public:
  explicit StrictIntegrity(const IntegrityConfig& config = IntegrityConfig{});
  const char* name() const noexcept override { return algorithm_names::kIntegrityStrict; }
  IntegrityDecision evaluate(const IntegritySignals& signals) const override;
};

/// Cross-source consistency checker: compares a GNSS fix against an
/// independent network/IMU-derived candidate in the same local ENU frame.
struct ConsistencyConfig {
  double max_position_gap_m = 150.0;
  double max_time_gap_s = 30.0;
};

struct ConsistencyInput {
  bool has_gnss = false;
  Vec2 gnss_position_m{};
  double gnss_timestamp_s = 0.0;
  bool has_network = false;
  Vec2 network_position_m{};
  double network_timestamp_s = 0.0;
};

struct ConsistencyResult {
  bool consistent = true;
  double position_gap_m = 0.0;
  double time_gap_s = 0.0;
  std::string reason = "ok";
};

/// Returns consistent=true with reason "insufficient_sources" when fewer than
/// two independent sources are present; otherwise checks timestamp freshness
/// and positional disagreement against thresholds.
ConsistencyResult evaluate_source_consistency(const ConsistencyInput& input,
                                               const ConsistencyConfig& config = ConsistencyConfig{});

}  // namespace location_sdk
