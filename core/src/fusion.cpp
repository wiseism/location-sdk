#include "location_sdk/fusion.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace location_sdk {
namespace {

/// Global reference accuracy so weights from different sources are comparable
/// on a common inverse-variance scale.
constexpr double kReferenceAccuracyM = 10.0;

bool is_finite_cov(const math::Mat<2, 2>& c) noexcept {
  return std::isfinite(c(0, 0)) && std::isfinite(c(0, 1)) && std::isfinite(c(1, 0)) &&
         std::isfinite(c(1, 1)) && c(0, 0) > 0.0 && c(1, 1) > 0.0;
}

double ci_trace_for_omega(const math::Mat<2, 2>& p1_inv, const math::Mat<2, 2>& p2_inv, double omega,
                          math::Mat<2, 2>* out_inv = nullptr) {
  math::Mat<2, 2> info;
  for (int i = 0; i < 4; ++i) info.data[static_cast<std::size_t>(i)] =
      omega * p1_inv.data[static_cast<std::size_t>(i)] + (1.0 - omega) * p2_inv.data[static_cast<std::size_t>(i)];
  math::Mat<2, 2> cov;
  if (!math::invert(info, &cov)) return std::numeric_limits<double>::infinity();
  if (out_inv != nullptr) *out_inv = info;
  return math::trace(cov);
}

}  // namespace

double source_reliability(PositionSource source) noexcept {
  switch (source) {
    case PositionSource::kGnss:
      return 1.0;
    case PositionSource::kWifi:
      return 0.75;
    case PositionSource::kCell:
      return 0.45;
    case PositionSource::kBluetooth:
      return 0.85;
    case PositionSource::kPdr:
      return 0.65;
    case PositionSource::kFused:
      return 1.0;
    case PositionSource::kUnknown:
      return 0.2;
  }
  return 0.2;
}

double source_nominal_accuracy_m(PositionSource source) noexcept {
  switch (source) {
    case PositionSource::kGnss:
      return 8.0;
    case PositionSource::kWifi:
      return 25.0;
    case PositionSource::kCell:
      return 150.0;
    case PositionSource::kBluetooth:
      return 8.0;
    case PositionSource::kPdr:
      return 15.0;
    case PositionSource::kFused:
      return 10.0;
    case PositionSource::kUnknown:
      return 100.0;
  }
  return 100.0;
}

LocalMeasurement to_local_measurement(const PositionMeasurement& measurement, const GeoPoint& origin) noexcept {
  const LocalPoint local = geodetic_to_local(measurement.geo, origin);
  LocalMeasurement out;
  out.timestamp_s = measurement.timestamp_s;
  out.position_m = Vec2{local.east_m, local.north_m};
  out.accuracy_m = measurement.horizontal_accuracy_m;
  out.source = measurement.source;
  out.trust = measurement.trust;
  return out;
}

MultiSourceFusion::MultiSourceFusion(const FusionConfig& config) : config_(config) {}

double MultiSourceFusion::compute_weight(const LocalMeasurement& m, double now_s) const noexcept {
  if (!std::isfinite(m.position_m.x) || !std::isfinite(m.position_m.y) ||
      !std::isfinite(m.accuracy_m) || m.accuracy_m <= 0.0 || !std::isfinite(m.timestamp_s) ||
      !std::isfinite(now_s)) {
    return 0.0;
  }
  const double age = now_s - m.timestamp_s;
  if (age > config_.max_age_s || age < -1.0) return 0.0;
  const double clamped_age = age < 0.0 ? 0.0 : age;
  const double half_life = config_.half_life_s > 0.0 ? config_.half_life_s : 1e9;
  const double decay = std::pow(0.5, clamped_age / half_life);
  const double trust = std::clamp(m.trust, 0.0, 1.0);
  const double acc = std::max(m.accuracy_m, config_.min_accuracy_m);
  const double accuracy_ratio = kReferenceAccuracyM / acc;
  return trust * source_reliability(m.source) * decay * accuracy_ratio * accuracy_ratio;
}

FusedFix MultiSourceFusion::fuse(const std::vector<LocalMeasurement>& measurements, double now_s) const {
  FusedFix result;
  struct Entry {
    const LocalMeasurement* m;
    double base_weight;   // trust * reliability * decay
    double total_weight;  // base_weight * (reference / accuracy)^2
    double sigma;
  };
  std::vector<Entry> entries;
  entries.reserve(measurements.size());
  double sum_base = 0.0;
  double sum_base_sq = 0.0;
  double sum_weight = 0.0;

  for (const auto& m : measurements) {
    if (!std::isfinite(m.position_m.x) || !std::isfinite(m.position_m.y) || !std::isfinite(m.accuracy_m) ||
        m.accuracy_m <= 0.0 || !std::isfinite(m.timestamp_s) || !std::isfinite(now_s)) {
      continue;
    }
    const double age = now_s - m.timestamp_s;
    if (age > config_.max_age_s || age < -1.0) continue;
    const double clamped_age = age < 0.0 ? 0.0 : age;
    const double half_life = config_.half_life_s > 0.0 ? config_.half_life_s : 1e9;
    const double decay = std::pow(0.5, clamped_age / half_life);
    const double trust = std::clamp(m.trust, 0.0, 1.0);
    const double accuracy = std::max(m.accuracy_m, config_.min_accuracy_m);
    const double base = trust * source_reliability(m.source) * decay;
    const double total = base * (kReferenceAccuracyM / accuracy) * (kReferenceAccuracyM / accuracy);
    if (total <= 0.0) continue;
    entries.push_back(Entry{&m, base, total, accuracy});
    sum_base += base;
    sum_base_sq += base * base;
    sum_weight += total;
  }
  if (entries.empty() || sum_weight <= 0.0) return result;

  // Initial weighted mean.
  Vec2 estimate{0.0, 0.0};
  for (const auto& e : entries) {
    estimate.x += e.total_weight * e.m->position_m.x;
    estimate.y += e.total_weight * e.m->position_m.y;
  }
  estimate.x /= sum_weight;
  estimate.y /= sum_weight;

  // IRLS with Huber weights on normalized residuals.
  std::vector<double> eff_weights(entries.size());
  for (std::size_t i = 0; i < entries.size(); ++i) eff_weights[i] = entries[i].total_weight;
  if (config_.use_huber && entries.size() > 1) {
    const double k = config_.huber_k > 0.0 ? config_.huber_k : 1.345;
    for (int iter = 0; iter < config_.irls_iterations; ++iter) {
      double wsum = 0.0;
      double xsum = 0.0;
      double ysum = 0.0;
      for (std::size_t i = 0; i < entries.size(); ++i) {
        const auto& e = entries[i];
        const double dx = estimate.x - e.m->position_m.x;
        const double dy = estimate.y - e.m->position_m.y;
        const double normalized = std::hypot(dx, dy) / e.sigma;
        const double factor = normalized <= k ? 1.0 : k / normalized;
        eff_weights[i] = e.total_weight * factor;
        wsum += eff_weights[i];
        xsum += eff_weights[i] * e.m->position_m.x;
        ysum += eff_weights[i] * e.m->position_m.y;
      }
      if (wsum <= 0.0) break;
      const Vec2 next{xsum / wsum, ysum / wsum};
      const double change = std::hypot(next.x - estimate.x, next.y - estimate.y);
      estimate = next;
      if (change < 1e-9) break;
    }
  }

  // Information accumulation: total_weight / reference^2 == base_weight / sigma^2.
  double info = 0.0;
  double effective_weight_sum = 0.0;
  PositionSource dominant = PositionSource::kUnknown;
  double dominant_weight = -1.0;
  std::vector<double> per_source_weight(8, 0.0);
  for (std::size_t i = 0; i < entries.size(); ++i) {
    const auto& e = entries[i];
    info += eff_weights[i] / (kReferenceAccuracyM * kReferenceAccuracyM);
    effective_weight_sum += eff_weights[i];
    const auto idx = static_cast<std::size_t>(e.m->source);
    if (idx < per_source_weight.size()) per_source_weight[idx] += e.base_weight;
  }
  for (std::size_t i = 0; i < per_source_weight.size(); ++i) {
    if (per_source_weight[i] > 0.0) ++result.contributing_sources;
    if (per_source_weight[i] > dominant_weight) {
      dominant_weight = per_source_weight[i];
      dominant = static_cast<PositionSource>(i);
    }
  }
  if (info <= 0.0 || !std::isfinite(info)) return result;

  const double variance = 1.0 / info;
  result.valid = true;
  result.position_m = estimate;
  result.covariance(0, 0) = variance;
  result.covariance(1, 1) = variance;
  result.accuracy_m = std::sqrt(2.0 * variance);
  result.total_weight = effective_weight_sum;
  result.effective_measurements = sum_base_sq > 0.0 ? (sum_base * sum_base) / sum_base_sq : 0.0;
  result.dominant_source = dominant;
  return result;
}

FusedFix MultiSourceFusion::fuse_covariance_intersection(
    const std::vector<CovarianceMeasurement>& measurements) const {
  FusedFix result;
  struct Valid {
    CovarianceMeasurement m;
    math::Mat<2, 2> inv;
  };
  std::vector<Valid> valid;
  for (const auto& m : measurements) {
    if (!std::isfinite(m.position_m.x) || !std::isfinite(m.position_m.y) || m.weight <= 0.0 ||
        !is_finite_cov(m.covariance)) {
      continue;
    }
    math::Mat<2, 2> inv;
    if (!math::invert(m.covariance, &inv)) continue;
    valid.push_back(Valid{m, inv});
  }
  if (valid.empty()) return result;
  if (valid.size() == 1) {
    result.valid = true;
    result.position_m = valid[0].m.position_m;
    result.covariance = valid[0].m.covariance;
    result.accuracy_m = std::sqrt(std::max(0.0, math::trace(result.covariance)));
    result.total_weight = valid[0].m.weight;
    result.effective_measurements = 1.0;
    result.contributing_sources = 1;
    result.dominant_source = PositionSource::kFused;
    return result;
  }

  // Choose convex mixing coefficients.
  std::vector<double> omega(valid.size(), 0.0);
  if (valid.size() == 2) {
    constexpr int kGrid = 200;
    double best_trace = std::numeric_limits<double>::infinity();
    double best_omega = 0.5;
    for (int i = 0; i <= kGrid; ++i) {
      const double w = static_cast<double>(i) / static_cast<double>(kGrid);
      const double tr = ci_trace_for_omega(valid[0].inv, valid[1].inv, w);
      if (tr < best_trace) {
        best_trace = tr;
        best_omega = w;
      }
    }
    omega[0] = best_omega;
    omega[1] = 1.0 - best_omega;
  } else {
    double sum_inv_weight = 0.0;
    for (const auto& v : valid) sum_inv_weight += 1.0 / std::max(1e-9, math::trace(v.m.covariance));
    for (std::size_t i = 0; i < valid.size(); ++i) {
      omega[i] = (1.0 / std::max(1e-9, math::trace(valid[i].m.covariance))) / sum_inv_weight;
    }
  }

  math::Mat<2, 2> info;
  Vec2 info_x{0.0, 0.0};
  for (std::size_t i = 0; i < valid.size(); ++i) {
    for (int k = 0; k < 4; ++k) {
      info.data[static_cast<std::size_t>(k)] += omega[i] * valid[i].inv.data[static_cast<std::size_t>(k)];
    }
    const math::Vec<2> pv = math::multiply(valid[i].inv, math::Vec<2>{valid[i].m.position_m.x, valid[i].m.position_m.y});
    info_x.x += omega[i] * pv[0];
    info_x.y += omega[i] * pv[1];
  }
  math::Mat<2, 2> cov;
  if (!math::invert(info, &cov)) return result;
  cov = math::symmetrize(cov);
  const math::Vec<2> pos = math::multiply(cov, math::Vec<2>{info_x.x, info_x.y});

  result.valid = true;
  result.position_m = Vec2{pos[0], pos[1]};
  result.covariance = cov;
  result.accuracy_m = std::sqrt(std::max(0.0, math::trace(cov)));
  result.total_weight = static_cast<double>(valid.size());
  result.effective_measurements = static_cast<double>(valid.size());
  result.contributing_sources = static_cast<int>(valid.size());
  result.dominant_source = PositionSource::kFused;
  return result;
}

}  // namespace location_sdk