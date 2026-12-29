#include "location_sdk/geofence.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace location_sdk {
namespace {

double point_segment_distance(const Vec2& p, const Vec2& a, const Vec2& b) noexcept {
  const double vx = b.x - a.x;
  const double vy = b.y - a.y;
  const double len_sq = vx * vx + vy * vy;
  if (len_sq <= 1e-18) return std::hypot(p.x - a.x, p.y - a.y);
  double t = ((p.x - a.x) * vx + (p.y - a.y) * vy) / len_sq;
  t = std::clamp(t, 0.0, 1.0);
  const double proj_x = a.x + t * vx;
  const double proj_y = a.y + t * vy;
  return std::hypot(p.x - proj_x, p.y - proj_y);
}

double normal_cdf(double z) noexcept { return 0.5 * (1.0 + std::erf(z / std::sqrt(2.0))); }

}  // namespace

Geofence Geofence::circle(const Vec2& center_m, double radius_m) {
  Geofence fence;
  fence.shape_ = Shape::kCircle;
  fence.center_ = center_m;
  fence.radius_ = radius_m;
  return fence;
}

Geofence Geofence::polygon(std::vector<Vec2> vertices_m) {
  Geofence fence;
  fence.shape_ = Shape::kPolygon;
  fence.vertices_ = std::move(vertices_m);
  return fence;
}

bool Geofence::is_valid() const noexcept {
  if (shape_ == Shape::kCircle) {
    return std::isfinite(radius_) && radius_ > 0.0 && std::isfinite(center_.x) && std::isfinite(center_.y);
  }
  return vertices_.size() >= 3;
}

bool Geofence::contains(const Vec2& p) const noexcept {
  if (!is_valid()) return false;
  if (shape_ == Shape::kCircle) {
    const double dx = p.x - center_.x;
    const double dy = p.y - center_.y;
    return dx * dx + dy * dy <= radius_ * radius_;
  }
  // Polygon: boundary counts as inside; otherwise even-odd ray casting.
  const std::size_t n = vertices_.size();
  bool inside = false;
  for (std::size_t i = 0, j = n - 1; i < n; j = i++) {
    const Vec2& a = vertices_[j];
    const Vec2& b = vertices_[i];
    if (point_segment_distance(p, a, b) <= 1e-9) return true;
    const bool crosses = (a.y > p.y) != (b.y > p.y);
    if (crosses) {
      const double x_intersect = (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x;
      if (p.x < x_intersect) inside = !inside;
    }
  }
  return inside;
}

double Geofence::signed_distance_m(const Vec2& p) const noexcept {
  if (!is_valid()) return -std::numeric_limits<double>::infinity();
  if (shape_ == Shape::kCircle) {
    return radius_ - std::hypot(p.x - center_.x, p.y - center_.y);
  }
  const std::size_t n = vertices_.size();
  double min_dist = std::numeric_limits<double>::infinity();
  for (std::size_t i = 0; i < n; ++i) {
    const Vec2& a = vertices_[i];
    const Vec2& b = vertices_[(i + 1) % n];
    min_dist = std::min(min_dist, point_segment_distance(p, a, b));
  }
  return contains(p) ? min_dist : -min_dist;
}

double Geofence::inside_probability(const Vec2& p, double accuracy_m) const noexcept {
  if (!is_valid()) return 0.0;
  const double sigma = std::max(accuracy_m, 1e-3);
  const double sdf = signed_distance_m(p);
  if (shape_ == Shape::kCircle) {
    // Exact for radial Gaussian error: inside if projected error < signed distance.
    return std::clamp(normal_cdf(sdf / sigma), 0.0, 1.0);
  }
  // Polygon: signed-distance approximation (accurate near the nearest edge, and
  // monotonic in the interior; adequate for enter/exit confidence decisions).
  return std::clamp(normal_cdf(sdf / sigma), 0.0, 1.0);
}

double Geofence::area_m2() const noexcept {
  if (!is_valid()) return 0.0;
  if (shape_ == Shape::kCircle) return 3.14159265358979323846 * radius_ * radius_;
  double twice_area = 0.0;
  const std::size_t n = vertices_.size();
  for (std::size_t i = 0; i < n; ++i) {
    const Vec2& a = vertices_[i];
    const Vec2& b = vertices_[(i + 1) % n];
    twice_area += a.x * b.y - b.x * a.y;
  }
  return 0.5 * std::fabs(twice_area);
}

const char* to_string(GeofenceState state) noexcept {
  switch (state) {
    case GeofenceState::kUnknown:
      return "unknown";
    case GeofenceState::kOutside:
      return "outside";
    case GeofenceState::kInside:
      return "inside";
  }
  return "unknown";
}

const char* to_string(GeofenceEventType type) noexcept {
  switch (type) {
    case GeofenceEventType::kNone:
      return "none";
    case GeofenceEventType::kEntered:
      return "entered";
    case GeofenceEventType::kExited:
      return "exited";
  }
  return "none";
}

GeofenceMonitor::GeofenceMonitor(const Geofence& fence, const GeofenceConfig& config)
    : fence_(fence), config_(config) {}

void GeofenceMonitor::reset() noexcept {
  state_ = GeofenceState::kUnknown;
  enter_pending_ = false;
  exit_pending_ = false;
  enter_candidate_since_ms_ = 0;
  exit_candidate_since_ms_ = 0;
  entered_since_ms_ = 0;
  last_sdf_ = 0.0;
  last_probability_ = 0.0;
}

GeofenceEventType GeofenceMonitor::update(int64_t timestamp_ms, const Vec2& position_m, double accuracy_m) {
  const double sdf = fence_.signed_distance_m(position_m);
  const double sigma = std::max(accuracy_m, 0.1);
  const double probability = fence_.inside_probability(position_m, sigma);
  last_sdf_ = sdf;
  last_probability_ = probability;

  const bool inside_candidate =
      sdf >= config_.enter_margin_m &&
      (!config_.use_confidence || probability >= config_.min_enter_confidence);
  const bool outside_candidate =
      (sdf < -config_.exit_margin_m) ||
      (config_.use_confidence && probability <= config_.max_exit_confidence);

  if (state_ != GeofenceState::kInside) {
    exit_pending_ = false;
    if (inside_candidate) {
      if (!enter_pending_ || timestamp_ms < enter_candidate_since_ms_) {
        enter_pending_ = true;
        enter_candidate_since_ms_ = timestamp_ms;
      }
      if (timestamp_ms - enter_candidate_since_ms_ >= config_.min_dwell_ms) {
        state_ = GeofenceState::kInside;
        entered_since_ms_ = enter_candidate_since_ms_;
        enter_pending_ = false;
        return GeofenceEventType::kEntered;
      }
    } else {
      enter_pending_ = false;
      if (state_ == GeofenceState::kUnknown && outside_candidate) {
        state_ = GeofenceState::kOutside;
      }
    }
    return GeofenceEventType::kNone;
  }

  // Currently inside: evaluate exit with hysteresis and grace period.
  enter_pending_ = false;
  if (outside_candidate) {
    if (!exit_pending_ || timestamp_ms < exit_candidate_since_ms_) {
      exit_pending_ = true;
      exit_candidate_since_ms_ = timestamp_ms;
    }
    if (timestamp_ms - exit_candidate_since_ms_ >= config_.exit_grace_ms) {
      state_ = GeofenceState::kOutside;
      exit_pending_ = false;
      entered_since_ms_ = 0;
      return GeofenceEventType::kExited;
    }
  } else {
    exit_pending_ = false;
  }
  return GeofenceEventType::kNone;
}

int64_t GeofenceMonitor::inside_duration_ms(int64_t now_ms) const noexcept {
  if (state_ != GeofenceState::kInside) return 0;
  return now_ms >= entered_since_ms_ ? now_ms - entered_since_ms_ : 0;
}

}  // namespace location_sdk