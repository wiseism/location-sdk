#include "location_sdk/indoor.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace location_sdk {
namespace {

double barometric_relative_altitude_m(double pressure_hpa, double reference_pressure_hpa) noexcept {
  if (!(pressure_hpa > 0.0) || !(reference_pressure_hpa > 0.0)) return 0.0;
  return 44330.0 * (1.0 - std::pow(pressure_hpa / reference_pressure_hpa, 1.0 / 5.255));
}

}  // namespace

PassThroughIndoor::PassThroughIndoor(const IndoorConfig& config) : config_(config) {}

void PassThroughIndoor::reset() noexcept { state_ = IndoorState{}; }

bool PassThroughIndoor::update(const EnvironmentSample& /*sample*/, IndoorState* out) {
  state_ = IndoorState{};
  if (out != nullptr) *out = state_;
  return false;
}

BarometricFloorIndoor::BarometricFloorIndoor(const IndoorConfig& config) : config_(config) {}

void BarometricFloorIndoor::reset() noexcept { state_ = IndoorState{}; }

bool BarometricFloorIndoor::calibrate(double reference_pressure_hpa) {
  if (!std::isfinite(reference_pressure_hpa) || !(reference_pressure_hpa > 0.0)) {
    return false;
  }
  config_.reference_pressure_hpa = reference_pressure_hpa;
  state_.floor_known = false;
  state_.floor = 0;
  return true;
}

bool BarometricFloorIndoor::update(const EnvironmentSample& sample, IndoorState* out) {
  if (!sample.has_pressure || !std::isfinite(sample.pressure_hpa) || !(sample.pressure_hpa > 0.0) ||
      !std::isfinite(config_.reference_pressure_hpa) || !(config_.reference_pressure_hpa > 0.0) ||
      !std::isfinite(config_.floor_height_m) || !(config_.floor_height_m > 0.0)) {
    if (out != nullptr) *out = state_;
    return false;
  }
  const double relative_altitude =
      config_.reference_altitude_m +
      barometric_relative_altitude_m(sample.pressure_hpa, config_.reference_pressure_hpa);
  const int candidate = static_cast<int>(std::lround(relative_altitude / config_.floor_height_m));
  const double hysteresis_m = std::max(0.0, config_.pressure_hysteresis_hpa) * 8.0;
  if (!state_.floor_known) {
    state_.floor = candidate;
    state_.floor_known = true;
  } else if (candidate != state_.floor) {
    const double current_floor_altitude = static_cast<double>(state_.floor) * config_.floor_height_m;
    if (std::fabs(relative_altitude - current_floor_altitude) >
        config_.floor_height_m * 0.5 + hysteresis_m) {
      state_.floor = candidate;
    }
  }
  state_.valid = true;
  state_.relative_altitude_m = relative_altitude;
  state_.pressure_hpa = sample.pressure_hpa;
  state_.floor_id = "F" + std::to_string(state_.floor);
  state_.source = "barometric";
  if (sample.indoor_hint == 1) {
    state_.indoor = true;
    state_.indoor_confidence = 0.9;
  } else if (sample.indoor_hint == 0) {
    state_.indoor = false;
    state_.indoor_confidence = 0.8;
  } else {
    state_.indoor = false;
    state_.indoor_confidence = 0.0;
  }
  if (out != nullptr) *out = state_;
  return true;
}

FingerprintIndoor::FingerprintIndoor(const IndoorConfig& config) : config_(config) {}

void FingerprintIndoor::reset() noexcept { state_ = IndoorState{}; }

bool FingerprintIndoor::update(const EnvironmentSample& sample, IndoorState* out) {
  if (sample.fingerprint_key.empty()) {
    if (out != nullptr) *out = state_;
    return false;
  }
  const auto it = std::find_if(config_.fingerprint_zones.begin(), config_.fingerprint_zones.end(),
                               [&](const FingerprintZone& zone) {
                                 return zone.key == sample.fingerprint_key;
                               });
  if (it == config_.fingerprint_zones.end()) {
    if (out != nullptr) *out = state_;
    return false;
  }
  state_.valid = true;
  state_.floor_known = true;
  state_.floor = it->floor;
  state_.floor_id = it->floor_id.empty() ? "F" + std::to_string(it->floor) : it->floor_id;
  state_.indoor = it->indoor;
  state_.indoor_confidence = std::clamp(it->confidence, 0.0, 1.0);
  state_.source = "fingerprint";
  state_.pressure_hpa = sample.has_pressure ? sample.pressure_hpa : 0.0;
  state_.relative_altitude_m = sample.has_pressure
                                   ? config_.reference_altitude_m +
                                         barometric_relative_altitude_m(sample.pressure_hpa,
                                                                        config_.reference_pressure_hpa)
                                   : 0.0;
  if (out != nullptr) *out = state_;
  return true;
}

bool IndoorMap::add_floor(const std::string& floor_id, int floor, const std::string& name) {
  if (floor_id.empty()) return false;
  for (const auto& existing : floors_) {
    if (existing.floor_id == floor_id || existing.floor == floor) return false;
  }
  floors_.push_back(FloorInfo{floor_id, name, floor});
  return true;
}

bool IndoorMap::add_poi(const IndoorPoi& poi) {
  if (poi.id.empty() || !std::isfinite(poi.position_m.x) || !std::isfinite(poi.position_m.y)) {
    return false;
  }
  for (const auto& existing : pois_) {
    if (existing.id == poi.id) return false;
  }
  pois_.push_back(poi);
  return true;
}

bool IndoorMap::remove_poi(const std::string& id) {
  const auto it = std::find_if(pois_.begin(), pois_.end(),
                               [&](const IndoorPoi& poi) { return poi.id == id; });
  if (it == pois_.end()) return false;
  pois_.erase(it);
  return true;
}

const IndoorPoi* IndoorMap::find_poi(const std::string& id) const noexcept {
  const auto it = std::find_if(pois_.begin(), pois_.end(),
                               [&](const IndoorPoi& poi) { return poi.id == id; });
  return it == pois_.end() ? nullptr : &*it;
}

const IndoorPoi* IndoorMap::nearest_poi(Vec2 position_m, int floor, double max_radius_m) const noexcept {
  if (!std::isfinite(max_radius_m) || max_radius_m < 0.0 || !std::isfinite(position_m.x) ||
      !std::isfinite(position_m.y)) {
    return nullptr;
  }
  const IndoorPoi* best = nullptr;
  double best_distance = max_radius_m;
  for (const auto& poi : pois_) {
    if (poi.floor != floor) continue;
    const double dx = poi.position_m.x - position_m.x;
    const double dy = poi.position_m.y - position_m.y;
    const double distance = std::sqrt(dx * dx + dy * dy);
    if (distance <= best_distance) {
      best_distance = distance;
      best = &poi;
    }
  }
  return best;
}

std::vector<IndoorPoi> IndoorMap::pois_on_floor(int floor) const {
  std::vector<IndoorPoi> result;
  for (const auto& poi : pois_) {
    if (poi.floor == floor) result.push_back(poi);
  }
  return result;
}

void IndoorMap::clear() noexcept {
  floors_.clear();
  pois_.clear();
}

}  // namespace location_sdk
