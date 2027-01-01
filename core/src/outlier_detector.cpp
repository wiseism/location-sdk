#include "location_sdk/outlier_detector.hpp"

#include <algorithm>
#include <cmath>

namespace location_sdk {
namespace {

double compute_median(std::vector<double> values) {
  if (values.empty()) return 0.0;
  const std::size_t mid = values.size() / 2;
  std::nth_element(values.begin(), values.begin() + static_cast<std::ptrdiff_t>(mid), values.end());
  const double upper = values[mid];
  if (values.size() % 2 == 1) return upper;
  const double lower =
      *std::max_element(values.begin(), values.begin() + static_cast<std::ptrdiff_t>(mid));
  return 0.5 * (lower + upper);
}

}  // namespace

const char* to_string(OutlierReason reason) noexcept {
  switch (reason) {
    case OutlierReason::kNone:
      return "none";
    case OutlierReason::kNonFinite:
      return "non_finite";
    case OutlierReason::kInvalidAccuracy:
      return "invalid_accuracy";
    case OutlierReason::kImpliedSpeed:
      return "implied_speed";
    case OutlierReason::kJump:
      return "jump";
    case OutlierReason::kHampel:
      return "hampel";
  }
  return "unknown";
}

HampelFilter::HampelFilter(std::size_t window, double threshold, double min_mad)
    : window_size_(window == 0 ? 1 : window), threshold_(threshold), min_mad_(min_mad) {}

void HampelFilter::reset() noexcept {
  window_.clear();
  last_median_ = 0.0;
  last_mad_ = 0.0;
}

bool HampelFilter::is_outlier(double value) {
  if (window_.size() >= 3) {
    std::vector<double> values(window_.begin(), window_.end());
    const double median = compute_median(values);
    for (double& v : values) v = std::fabs(v - median);
    const double mad = compute_median(values);
    last_median_ = median;
    last_mad_ = mad;
    const double robust_sigma = 1.4826 * std::max(mad, min_mad_);
    if (std::fabs(value - median) > threshold_ * robust_sigma) {
      return true;  // do not pollute the window with the outlier
    }
  }
  window_.push_back(value);
  if (window_.size() > window_size_) window_.pop_front();
  return false;
}

OutlierDetector::OutlierDetector(const OutlierConfig& config)
    : config_(config),
      speed_hampel_(config.hampel_window, config.hampel_threshold, config.hampel_min_mad_mps) {}

void OutlierDetector::reset() noexcept {
  has_last_ = false;
  last_ = TimedLocalPoint{};
  speed_hampel_.reset();
}

OutlierDecision OutlierDetector::check(const TimedLocalPoint& sample, double predicted_sigma_m) {
  OutlierDecision decision;
  if (!std::isfinite(sample.position_m.x) || !std::isfinite(sample.position_m.y) ||
      !std::isfinite(sample.timestamp_s) || !std::isfinite(sample.accuracy_m)) {
    decision.accept = false;
    decision.reason = OutlierReason::kNonFinite;
    return decision;
  }
  if (sample.accuracy_m <= 0.0 || sample.accuracy_m > config_.max_horizontal_accuracy_m) {
    decision.accept = false;
    decision.reason = OutlierReason::kInvalidAccuracy;
    return decision;
  }
  if (!has_last_) {
    has_last_ = true;
    last_ = sample;
    return decision;
  }

  const double dx = sample.position_m.x - last_.position_m.x;
  const double dy = sample.position_m.y - last_.position_m.y;
  const double distance = std::hypot(dx, dy);
  decision.distance_from_last_m = distance;

  const double raw_dt = sample.timestamp_s - last_.timestamp_s;
  const double dt = std::max(raw_dt, config_.min_dt_s);
  const double implied_speed = distance / dt;
  decision.implied_speed_mps = implied_speed;

  const double sigma = std::max(0.0, std::isfinite(predicted_sigma_m) ? predicted_sigma_m : 0.0);
  // Gate: max plausible movement plus accuracy/sigma allowance.
  const double allowed_distance = config_.max_speed_mps * dt + config_.speed_slack_m +
                                  0.5 * (sample.accuracy_m + last_.accuracy_m) + 3.0 * sigma;
  if (distance > config_.max_jump_m + sample.accuracy_m + last_.accuracy_m + 3.0 * sigma) {
    decision.accept = false;
    decision.reason = OutlierReason::kJump;
    return decision;
  }
  if (distance > allowed_distance) {
    decision.accept = false;
    decision.reason = OutlierReason::kImpliedSpeed;
    return decision;
  }

  // Hampel gate on step speeds; skip samples arriving faster than the Hampel
  // minimum dt (asynchronous multi-source bursts where implied speed is noise).
  if (config_.enable_hampel && raw_dt >= config_.hampel_min_dt_s && speed_hampel_.is_outlier(implied_speed)) {
    decision.accept = false;
    decision.reason = OutlierReason::kHampel;
    return decision;
  }

  last_ = sample;
  return decision;
}

std::vector<bool> density_filter(const std::vector<TimedLocalPoint>& samples, const OutlierConfig& config) {
  std::vector<bool> keep(samples.size(), false);
  const double radius_sq = config.density_radius_m * config.density_radius_m;
  for (std::size_t i = 0; i < samples.size(); ++i) {
    if (!std::isfinite(samples[i].position_m.x) || !std::isfinite(samples[i].position_m.y) ||
        samples[i].accuracy_m <= 0.0 || samples[i].accuracy_m > config.max_horizontal_accuracy_m) {
      continue;
    }
    int neighbors = 0;
    for (std::size_t j = 0; j < samples.size(); ++j) {
      const double dx = samples[i].position_m.x - samples[j].position_m.x;
      const double dy = samples[i].position_m.y - samples[j].position_m.y;
      if (dx * dx + dy * dy <= radius_sq) ++neighbors;
    }
    keep[i] = neighbors >= config.density_min_neighbors;
  }
  return keep;
}

}  // namespace location_sdk