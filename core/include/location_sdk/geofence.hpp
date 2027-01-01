#pragma once

#include <cstdint>
#include <vector>

#include "location_sdk/algorithm_base.hpp"
#include "location_sdk/types.hpp"

namespace location_sdk {

/// Geofence shape defined in a local horizontal (East/North) plane, meters.
class Geofence {
 public:
  enum class Shape { kCircle, kPolygon };

  static Geofence circle(const Vec2& center_m, double radius_m);
  /// Vertices in order; closing vertex is implicit.
  static Geofence polygon(std::vector<Vec2> vertices_m);

  Shape shape() const noexcept { return shape_; }
  bool is_valid() const noexcept;

  bool contains(const Vec2& p) const noexcept;
  /// Signed distance to the boundary in meters: positive inside, negative outside.
  double signed_distance_m(const Vec2& p) const noexcept;
  /// Approximate probability of being inside given isotropic Gaussian error (1-sigma).
  double inside_probability(const Vec2& p, double accuracy_m) const noexcept;
  double area_m2() const noexcept;

  const Vec2& center() const noexcept { return center_; }
  double radius() const noexcept { return radius_; }
  const std::vector<Vec2>& vertices() const noexcept { return vertices_; }

 private:
  Shape shape_ = Shape::kCircle;
  Vec2 center_{};
  double radius_ = 0.0;
  std::vector<Vec2> vertices_;
};

struct GeofenceConfig {
  /// Extra distance (m) inside the boundary required to qualify for entering.
  double enter_margin_m = 0.0;
  /// Extra distance (m) outside the boundary required to qualify for exiting
  /// (creates hysteresis with enter_margin_m).
  double exit_margin_m = 0.0;
  bool use_confidence = true;
  /// Minimum probability-inside to start entering (e.g. 0.85).
  double min_enter_confidence = 0.85;
  /// Maximum probability-inside to start exiting (e.g. 0.15).
  double max_exit_confidence = 0.15;
  /// Must satisfy enter condition continuously for this long before kEntered.
  int64_t min_dwell_ms = 0;
  /// Must satisfy exit condition continuously for this long before kExited.
  int64_t exit_grace_ms = 0;
};

enum class GeofenceState { kUnknown, kOutside, kInside };

enum class GeofenceEventType { kNone, kEntered, kExited };

const char* to_string(GeofenceState state) noexcept;
const char* to_string(GeofenceEventType type) noexcept;

/// Pluggable geofence monitor/state-machine interface.
class GeofenceAlgorithm : public Algorithm {
 public:
  AlgorithmCategory category() const noexcept override { return AlgorithmCategory::kGeofence; }
  virtual GeofenceEventType update(int64_t timestamp_ms, const Vec2& position_m, double accuracy_m) = 0;
  virtual GeofenceState state() const noexcept = 0;
  virtual double last_signed_distance_m() const noexcept = 0;
  virtual double last_inside_probability() const noexcept = 0;
  virtual int64_t inside_duration_ms(int64_t now_ms) const noexcept = 0;
  virtual int64_t entered_since_ms() const noexcept = 0;
  virtual bool enter_pending() const noexcept = 0;
  virtual bool exit_pending() const noexcept = 0;
  virtual const Geofence& fence() const noexcept = 0;
  virtual const GeofenceConfig& config() const noexcept = 0;
};

/// Debounced geofence state machine with accuracy-aware confidence, hysteresis
/// margins, dwell (enter) and grace (exit) timers.
class GeofenceMonitor : public GeofenceAlgorithm {
 public:
  GeofenceMonitor(const Geofence& fence, const GeofenceConfig& config = GeofenceConfig{});

  const char* name() const noexcept override { return algorithm_names::kGeofenceDefault; }

  /// Feed a position estimate. Returns kEntered / kExited on state transitions.
  GeofenceEventType update(int64_t timestamp_ms, const Vec2& position_m, double accuracy_m) override;

  void reset() noexcept override;

  GeofenceState state() const noexcept override { return state_; }
  double last_signed_distance_m() const noexcept override { return last_sdf_; }
  double last_inside_probability() const noexcept override { return last_probability_; }

  /// Time spent continuously inside; 0 when not inside.
  int64_t inside_duration_ms(int64_t now_ms) const noexcept override;
  int64_t entered_since_ms() const noexcept override { return entered_since_ms_; }
  bool enter_pending() const noexcept override { return enter_pending_; }
  bool exit_pending() const noexcept override { return exit_pending_; }

  const Geofence& fence() const noexcept override { return fence_; }
  const GeofenceConfig& config() const noexcept override { return config_; }

 private:
  Geofence fence_;
  GeofenceConfig config_;
  GeofenceState state_ = GeofenceState::kUnknown;
  bool enter_pending_ = false;
  bool exit_pending_ = false;
  int64_t enter_candidate_since_ms_ = 0;
  int64_t exit_candidate_since_ms_ = 0;
  int64_t entered_since_ms_ = 0;
  double last_sdf_ = 0.0;
  double last_probability_ = 0.0;
};

}  // namespace location_sdk