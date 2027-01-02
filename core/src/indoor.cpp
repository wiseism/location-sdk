#include "location_sdk/indoor.hpp"

#include <algorithm>
#include <cmath>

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

}  // namespace location_sdk
