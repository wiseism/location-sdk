#include "location_sdk/correction.hpp"

#include <cmath>

namespace location_sdk {
namespace {

bool valid_scale(double scale) noexcept { return std::isfinite(scale) && scale > 0.0; }

}  // namespace

double rtk_accuracy_scale(RtkFixQuality quality) noexcept {
  switch (quality) {
    case RtkFixQuality::kFixed:
      return 0.5;
    case RtkFixQuality::kFloat:
    case RtkFixQuality::kDifferential:
      return 0.8;
    case RtkFixQuality::kSingle:
    case RtkFixQuality::kNone:
    default:
      return 1.0;
  }
}

PassThroughCorrection::PassThroughCorrection(const CorrectionConfig& config) : config_(config) {}

bool PassThroughCorrection::correct(const PositionMeasurement& input, const GeoPoint& /*origin*/,
                                    PositionMeasurement* output, CorrectionOutcome* outcome) const {
  if (output == nullptr) return false;
  *output = input;
  if (outcome != nullptr) *outcome = CorrectionOutcome{};
  return true;
}

EnuBiasCorrection::EnuBiasCorrection(const CorrectionConfig& config) : config_(config) {}

bool EnuBiasCorrection::correct(const PositionMeasurement& input, const GeoPoint& origin,
                                PositionMeasurement* output, CorrectionOutcome* outcome) const {
  if (output == nullptr) return false;
  if (!std::isfinite(config_.east_offset_m) || !std::isfinite(config_.north_offset_m) ||
      !std::isfinite(config_.up_offset_m) || !valid_scale(config_.accuracy_scale)) {
    *output = input;
    if (outcome != nullptr) *outcome = CorrectionOutcome{};
    return false;
  }
  LocalPoint local = geodetic_to_local(input.geo, origin);
  local.east_m += config_.east_offset_m;
  local.north_m += config_.north_offset_m;
  local.up_m += config_.up_offset_m;
  *output = input;
  output->geo = local_to_geodetic(local, origin);
  output->horizontal_accuracy_m = input.horizontal_accuracy_m * config_.accuracy_scale;
  if (outcome != nullptr) {
    outcome->applied = true;
    outcome->east_offset_m = config_.east_offset_m;
    outcome->north_offset_m = config_.north_offset_m;
    outcome->up_offset_m = config_.up_offset_m;
  }
  return true;
}

bool EnuBiasCorrection::update_config(const CorrectionConfig& config) {
  if (!std::isfinite(config.east_offset_m) || !std::isfinite(config.north_offset_m) ||
      !std::isfinite(config.up_offset_m) || !valid_scale(config.accuracy_scale)) {
    return false;
  }
  config_ = config;
  return true;
}

}  // namespace location_sdk
