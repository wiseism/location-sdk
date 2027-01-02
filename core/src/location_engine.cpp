#include "location_sdk/location_engine.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

#include "location_sdk/algorithm_registry.hpp"

namespace location_sdk {
namespace {

math::Mat<2, 2> diagonal_covariance(double variance) noexcept {
  math::Mat<2, 2> m;
  m(0, 0) = variance;
  m(1, 1) = variance;
  return m;
}

std::string resolved_name(const std::string& requested, const std::string& fallback) {
  return requested.empty() ? fallback : requested;
}

}  // namespace

LocationEngine::LocationEngine(const GeoPoint& origin, const EngineConfig& config)
    : origin_(origin), config_(config) {
  AlgorithmRegistry& registry = AlgorithmRegistry::instance();

  config_.outlier_algorithm =
      resolved_name(config_.outlier_algorithm, registry.default_name(AlgorithmCategory::kOutlier));
  config_.fusion_algorithm =
      resolved_name(config_.fusion_algorithm, registry.default_name(AlgorithmCategory::kFusion));
  config_.filter_algorithm =
      resolved_name(config_.filter_algorithm, registry.default_name(AlgorithmCategory::kFilter));
  config_.pdr_algorithm =
      resolved_name(config_.pdr_algorithm, registry.default_name(AlgorithmCategory::kPdr));
  config_.geofence_algorithm =
      resolved_name(config_.geofence_algorithm, registry.default_name(AlgorithmCategory::kGeofence));
  config_.correction_algorithm =
      resolved_name(config_.correction_algorithm, registry.default_name(AlgorithmCategory::kCorrection));
  config_.source_policy_algorithm = resolved_name(config_.source_policy_algorithm,
                                                  registry.default_name(AlgorithmCategory::kSourcePolicy));
  config_.indoor_algorithm =
      resolved_name(config_.indoor_algorithm, registry.default_name(AlgorithmCategory::kIndoor));

  outlier_ = registry.create_outlier(config_.outlier_algorithm, config_.outlier);
  if (!outlier_) {
    throw std::invalid_argument("unknown outlier algorithm: " + config_.outlier_algorithm);
  }
  fusion_ = registry.create_fusion(config_.fusion_algorithm, config_.fusion);
  if (!fusion_) {
    throw std::invalid_argument("unknown fusion algorithm: " + config_.fusion_algorithm);
  }
  filter_ = registry.create_filter(config_.filter_algorithm, config_.kalman);
  if (!filter_) {
    throw std::invalid_argument("unknown filter algorithm: " + config_.filter_algorithm);
  }
  pdr_ = registry.create_pdr(config_.pdr_algorithm, config_.pdr);
  if (!pdr_) {
    throw std::invalid_argument("unknown pdr algorithm: " + config_.pdr_algorithm);
  }
  if (!registry.has(AlgorithmCategory::kGeofence, config_.geofence_algorithm)) {
    throw std::invalid_argument("unknown geofence algorithm: " + config_.geofence_algorithm);
  }
  correction_ = registry.create_correction(config_.correction_algorithm, config_.correction);
  if (!correction_) {
    throw std::invalid_argument("unknown correction algorithm: " + config_.correction_algorithm);
  }
  source_policy_ =
      registry.create_source_policy(config_.source_policy_algorithm, config_.source_policy);
  if (!source_policy_) {
    throw std::invalid_argument("unknown source_policy algorithm: " +
                                config_.source_policy_algorithm);
  }
  indoor_ = registry.create_indoor(config_.indoor_algorithm, config_.indoor);
  if (!indoor_) {
    throw std::invalid_argument("unknown indoor algorithm: " + config_.indoor_algorithm);
  }
}

void LocationEngine::reset() {
  outlier_->reset();
  filter_->reset();
  pdr_->reset();
  correction_->reset();
  source_policy_->reset();
  indoor_->reset();
  indoor_state_ = IndoorState{};
  nmea_.reset();
  recent_.clear();
  has_last_fix_ = false;
  last_fix_timestamp_s_ = 0.0;
  last_fix_accuracy_m_ = 20.0;
  has_last_gnss_fix_ = false;
  last_gnss_timestamp_s_ = 0.0;
  for (auto& entry : geofences_) entry.monitor->reset();
}

void LocationEngine::set_origin(const GeoPoint& origin) {
  origin_ = origin;
  reset();
  recent_.clear();
}

bool LocationEngine::add_geofence(const std::string& id, const Geofence& fence, const GeofenceConfig& config) {
  if (id.empty() || !fence.is_valid()) return false;
  std::unique_ptr<GeofenceAlgorithm> monitor =
      AlgorithmRegistry::instance().create_geofence(config_.geofence_algorithm, fence, config);
  if (!monitor) return false;
  for (auto& entry : geofences_) {
    if (entry.id == id) {
      entry.monitor = std::move(monitor);
      return true;
    }
  }
  GeofenceEntry entry;
  entry.id = id;
  entry.monitor = std::move(monitor);
  geofences_.push_back(std::move(entry));
  return true;
}

bool LocationEngine::remove_geofence(const std::string& id) {
  for (auto it = geofences_.begin(); it != geofences_.end(); ++it) {
    if (it->id == id) {
      geofences_.erase(it);
      return true;
    }
  }
  return false;
}

bool LocationEngine::has_geofence(const std::string& id) const noexcept {
  for (const auto& entry : geofences_) {
    if (entry.id == id) return true;
  }
  return false;
}

GeofenceState LocationEngine::geofence_state(const std::string& id) const {
  for (const auto& entry : geofences_) {
    if (entry.id == id) return entry.monitor->state();
  }
  return GeofenceState::kUnknown;
}

double LocationEngine::nmea_accuracy_m(const NmeaFix& fix) noexcept {
  const double hdop = std::isfinite(fix.hdop) && fix.hdop > 0.0 ? fix.hdop : 9.99;
  double accuracy = std::max(1.5, hdop * 4.0);
  switch (fix.fix_quality) {
    case 4:  // RTK fixed
      accuracy *= 0.25;
      break;
    case 5:  // RTK float
      accuracy *= 0.6;
      break;
    case 2:  // DGPS
      accuracy *= 0.8;
      break;
    default:
      break;
  }
  if (fix.satellites > 0 && fix.satellites < 4) accuracy *= 2.0;
  return std::max(accuracy, 0.5);
}

LocationEstimate LocationEngine::make_estimate(double timestamp_s) const {
  LocationEstimate est;
  est.timestamp_s = timestamp_s;
  if (!filter_->initialized()) return est;
  const auto& state = filter_->state();
  const auto& cov = filter_->covariance();
  est.valid = true;
  est.position_m = Vec2{state[0], state[1]};
  est.velocity_mps = Vec2{state[2], state[3]};
  est.covariance(0, 0) = cov(0, 0);
  est.covariance(0, 1) = cov(0, 1);
  est.covariance(1, 0) = cov(1, 0);
  est.covariance(1, 1) = cov(1, 1);
  est.accuracy_m = std::sqrt(std::max(0.0, cov(0, 0) + cov(1, 1)));
  est.geo = local_to_geodetic(LocalPoint{est.position_m.x, est.position_m.y, 0.0}, origin_);
  return est;
}

void LocationEngine::update_geofences(double timestamp_s, const Vec2& position_m, double accuracy_1sigma_m,
                                       std::vector<GeofenceEvent>* events) {
  if (geofences_.empty()) return;
  const int64_t timestamp_ms = static_cast<int64_t>(std::llround(timestamp_s * 1000.0));
  for (auto& entry : geofences_) {
    const GeofenceEventType type = entry.monitor->update(timestamp_ms, position_m, accuracy_1sigma_m);
    if (type != GeofenceEventType::kNone && events != nullptr) {
      GeofenceEvent event;
      event.geofence_id = entry.id;
      event.type = type;
      event.timestamp_ms = timestamp_ms;
      event.position_m = position_m;
      event.signed_distance_m = entry.monitor->last_signed_distance_m();
      event.inside_probability = entry.monitor->last_inside_probability();
      event.inside_duration_ms = entry.monitor->inside_duration_ms(timestamp_ms);
      events->push_back(event);
    }
  }
}

LocationEstimate LocationEngine::ingest(const PositionMeasurement& measurement,
                                        std::vector<GeofenceEvent>* events) {
  LocationEstimate rejected = make_estimate(measurement.timestamp_s);
  rejected.measurement_accepted = false;
  rejected.outlier_rejected = true;

  PositionMeasurement effective = measurement;
  if (correction_) {
    PositionMeasurement corrected;
    CorrectionOutcome outcome;
    if (correction_->correct(measurement, origin_, &corrected, &outcome)) {
      effective = corrected;
    }
  }

  if (source_policy_) {
    SourcePolicyInput policy_input;
    policy_input.timestamp_s = effective.timestamp_s;
    policy_input.source = effective.source;
    policy_input.accuracy_m = effective.horizontal_accuracy_m;
    policy_input.trust = effective.trust;
    policy_input.has_gnss_fix = has_last_gnss_fix_;
    policy_input.gnss_age_s = has_last_gnss_fix_ ? effective.timestamp_s - last_gnss_timestamp_s_ : 0.0;
    const SourcePolicyDecision policy = source_policy_->evaluate(policy_input);
    if (!policy.accept) {
      rejected.measurement_accepted = false;
      rejected.outlier_rejected = false;
      rejected.source = effective.source;
      return rejected;
    }
    if (std::isfinite(policy.trust_scale) && policy.trust_scale > 0.0) {
      effective.trust = std::max(0.0, std::min(1.0, effective.trust * policy.trust_scale));
    }
    if (std::isfinite(policy.accuracy_scale) && policy.accuracy_scale > 0.0) {
      effective.horizontal_accuracy_m *= policy.accuracy_scale;
    }
  }

  const LocalMeasurement local = to_local_measurement(effective, origin_);
  const double predicted_sigma = filter_->initialized() ? filter_->position_sigma_m() : 0.0;
  const TimedLocalPoint timed{local.timestamp_s, local.position_m, local.accuracy_m};
  const OutlierDecision decision = outlier_->check(timed, predicted_sigma);
  if (!decision.accept) {
    rejected.outlier_reason = decision.reason;
    rejected.source = effective.source;
    return rejected;
  }

  // Prune fusion buffer and add the accepted measurement.
  const double window = std::max(0.0, config_.fusion_window_s);
  recent_.erase(std::remove_if(recent_.begin(), recent_.end(),
                               [&](const LocalMeasurement& m) {
                                 return m.timestamp_s < local.timestamp_s - window ||
                                        m.timestamp_s > local.timestamp_s + 0.5;
                               }),
                recent_.end());
  recent_.push_back(local);

  const FusedFix fused = fusion_->fuse(recent_, local.timestamp_s);
  if (!fused.valid) {
    rejected.outlier_reason = OutlierReason::kNone;
    rejected.measurement_accepted = false;
    return rejected;
  }

  double timestamp_s = local.timestamp_s;
  if (!filter_->initialized()) {
    filter_->initialize(fused.position_m, fused.covariance);
  } else {
    const double dt = timestamp_s - last_fix_timestamp_s_;
    if (dt > 0.0) filter_->predict(dt);
    const auto update_result = filter_->update(fused.position_m, fused.covariance);
    if (update_result != FilterUpdateResult::kAccepted) {
      LocationEstimate gated = make_estimate(timestamp_s);
      gated.measurement_accepted = false;
      gated.kalman_gated = true;
      gated.nis = filter_->last_nis();
      gated.source = measurement.source;
      return gated;
    }
  }

  has_last_fix_ = true;
  last_fix_timestamp_s_ = timestamp_s;
  LocationEstimate est = make_estimate(timestamp_s);
  est.measurement_accepted = true;
  est.nis = filter_->last_nis();
  est.source = fused.contributing_sources > 1 ? PositionSource::kFused : effective.source;
  last_fix_accuracy_m_ = est.accuracy_m;
  if (effective.source == PositionSource::kGnss) {
    has_last_gnss_fix_ = true;
    last_gnss_timestamp_s_ = timestamp_s;
  }

  // Keep PDR anchored to the latest filtered position.
  pdr_->set_position(est.position_m);

  const double sigma_1d = std::sqrt(std::max(0.0, 0.5 * (est.covariance(0, 0) + est.covariance(1, 1))));
  update_geofences(timestamp_s, est.position_m, sigma_1d, events);
  return est;
}

LocationEstimate LocationEngine::ingest_nmea(std::string_view line, double timestamp_s,
                                             std::vector<GeofenceEvent>* events) {
  LocationEstimate invalid;
  invalid.timestamp_s = timestamp_s;
  const bool parsed = nmea_.parse_line(line);
  if (!parsed) return invalid;
  // Only feed the engine when a new position sentence was processed.
  const bool position_sentence = line.find("GGA") != std::string_view::npos ||
                                 line.find("RMC") != std::string_view::npos;
  if (!position_sentence) return invalid;
  const NmeaFix& fix = nmea_.current_fix();
  if (!fix.valid) return invalid;

  PositionMeasurement pm;
  pm.timestamp_s = timestamp_s;
  pm.geo = fix.position;
  pm.horizontal_accuracy_m = nmea_accuracy_m(fix);
  pm.source = PositionSource::kGnss;
  pm.trust = 1.0;
  return ingest(pm, events);
}

LocationEstimate LocationEngine::ingest_imu(const ImuSample& sample) {
  LocationEstimate out;
  out.timestamp_s = sample.timestamp_s;
  if (!config_.enable_pdr) return out;
  const PdrUpdate update = pdr_->update(sample);
  if (!update.step_detected || !filter_->initialized() || !has_last_fix_) return out;
  const double gap = sample.timestamp_s - last_fix_timestamp_s_;
  if (gap < config_.gnss_gap_pdr_after_s) return out;

  const auto& state = filter_->state();
  const Vec2 drift{update.position_m.x - state[0], update.position_m.y - state[1]};
  const double distance = std::hypot(drift.x, drift.y);
  const double sigma = last_fix_accuracy_m_ * (1.0 + config_.pdr_drift_ratio * distance);
  out.valid = true;
  out.pdr_only = true;
  out.measurement_accepted = false;
  out.position_m = update.position_m;
  out.velocity_mps = Vec2{0.0, 0.0};
  out.covariance = diagonal_covariance(sigma * sigma);
  out.accuracy_m = std::sqrt(2.0) * sigma;
  out.source = PositionSource::kPdr;
  out.geo = local_to_geodetic(LocalPoint{out.position_m.x, out.position_m.y, 0.0}, origin_);
  return out;
}

bool LocationEngine::update_correction_config(const CorrectionConfig& config) {
  if (!correction_ || !correction_->update_config(config)) return false;
  config_.correction = config;
  return true;
}

bool LocationEngine::update_source_policy_config(const SourcePolicyConfig& config) {
  if (!source_policy_ || !source_policy_->update_config(config)) return false;
  config_.source_policy = config;
  return true;
}

bool LocationEngine::calibrate_barometer(double reference_pressure_hpa) {
  if (!std::isfinite(reference_pressure_hpa) || !(reference_pressure_hpa > 0.0)) return false;
  if (!indoor_ || !indoor_->calibrate(reference_pressure_hpa)) return false;
  config_.indoor.reference_pressure_hpa = reference_pressure_hpa;
  indoor_state_ = indoor_->state();
  return true;
}

IndoorState LocationEngine::ingest_environment(const EnvironmentSample& sample) {
  if (indoor_) {
    IndoorState next;
    if (indoor_->update(sample, &next)) {
      indoor_state_ = next;
    } else {
      indoor_state_ = indoor_->state();
    }
  }
  return indoor_state_;
}

}  // namespace location_sdk