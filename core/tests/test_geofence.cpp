#include "location_sdk/geofence.hpp"

#include <cmath>

#include "test_framework.hpp"

namespace {
using namespace location_sdk;

Geofence square_fence() {
  return Geofence::polygon({Vec2{0.0, 0.0}, Vec2{10.0, 0.0}, Vec2{10.0, 10.0}, Vec2{0.0, 10.0}});
}
}  // namespace

TEST_CASE(geofence_circle_geometry) {
  const Geofence fence = Geofence::circle(Vec2{100.0, 200.0}, 50.0);
  CHECK(fence.is_valid());
  CHECK(fence.shape() == Geofence::Shape::kCircle);
  CHECK(fence.contains(Vec2{100.0, 200.0}));
  CHECK(fence.contains(Vec2{150.0, 200.0}));   // on boundary counts inside
  CHECK(!fence.contains(Vec2{150.1, 200.0}));
  CHECK_NEAR(fence.signed_distance_m(Vec2{100.0, 200.0}), 50.0, 1e-9);
  CHECK_NEAR(fence.signed_distance_m(Vec2{150.0, 200.0}), 0.0, 1e-9);
  CHECK_NEAR(fence.signed_distance_m(Vec2{165.0, 200.0}), -15.0, 1e-9);
  CHECK_NEAR(fence.area_m2(), 3.14159265358979323846 * 2500.0, 1e-9);
  CHECK(!Geofence::circle(Vec2{0.0, 0.0}, 0.0).is_valid());
  CHECK(!Geofence::circle(Vec2{0.0, 0.0}, -1.0).is_valid());
}

TEST_CASE(geofence_polygon_contains_and_signed_distance) {
  const Geofence fence = square_fence();
  CHECK(fence.is_valid());
  CHECK(fence.contains(Vec2{5.0, 5.0}));
  CHECK(fence.contains(Vec2{0.0, 0.0}));   // vertex on boundary
  CHECK(fence.contains(Vec2{10.0, 5.0}));  // edge on boundary
  CHECK(!fence.contains(Vec2{10.5, 5.0}));
  CHECK(!fence.contains(Vec2{-0.1, 5.0}));
  CHECK_NEAR(fence.signed_distance_m(Vec2{5.0, 5.0}), 5.0, 1e-9);
  CHECK_NEAR(fence.signed_distance_m(Vec2{5.0, 1.0}), 1.0, 1e-9);
  CHECK_NEAR(fence.signed_distance_m(Vec2{13.0, 5.0}), -3.0, 1e-9);
  CHECK_NEAR(fence.signed_distance_m(Vec2{12.0, 14.0}), -std::hypot(2.0, 4.0), 1e-9);
  CHECK_NEAR(fence.area_m2(), 100.0, 1e-9);
  CHECK(!Geofence::polygon({Vec2{0.0, 0.0}, Vec2{1.0, 1.0}}).is_valid());
}

TEST_CASE(geofence_concave_polygon_ray_casting) {
  // L-shape: notch at x>5 && y>5 is outside.
  const Geofence fence = Geofence::polygon(
      {Vec2{0.0, 0.0}, Vec2{10.0, 0.0}, Vec2{10.0, 5.0}, Vec2{5.0, 5.0}, Vec2{5.0, 10.0}, Vec2{0.0, 10.0}});
  CHECK(fence.contains(Vec2{2.0, 2.0}));
  CHECK(fence.contains(Vec2{2.0, 8.0}));
  CHECK(fence.contains(Vec2{8.0, 2.0}));
  CHECK(!fence.contains(Vec2{8.0, 8.0}));
  CHECK_NEAR(fence.area_m2(), 75.0, 1e-9);
}

TEST_CASE(geofence_inside_probability_accuracy_aware) {
  const Geofence fence = Geofence::circle(Vec2{0.0, 0.0}, 50.0);
  // On the boundary, 50% probability regardless of accuracy.
  CHECK_NEAR(fence.inside_probability(Vec2{50.0, 0.0}, 10.0), 0.5, 1e-9);
  // 2.5 sigma inside -> ~99.4%; 2.5 sigma outside -> ~0.6%.
  const double p_in = fence.inside_probability(Vec2{45.0, 0.0}, 2.0);
  CHECK_GT(p_in, 0.99);
  const double p_out = fence.inside_probability(Vec2{55.0, 0.0}, 2.0);
  CHECK_LT(p_out, 0.01);
  // Poor accuracy blurs certainty near the boundary.
  const double blurry = fence.inside_probability(Vec2{45.0, 0.0}, 30.0);
  CHECK_GT(blurry, 0.4);
  CHECK_LT(blurry, 0.7);
  CHECK_NEAR(p_in + (1.0 - p_out), 2.0, 0.02);  // symmetry of CDF
  // Polygon uses the same monotonic mapping.
  const Geofence poly = square_fence();
  CHECK_NEAR(poly.inside_probability(Vec2{5.0, 5.0}, 2.0), 1.0, 0.01);
  CHECK_LT(poly.inside_probability(Vec2{15.0, 5.0}, 2.0), 0.01);
}

TEST_CASE(geofence_monitor_enter_dwell_and_exit_grace) {
  const Geofence fence = Geofence::circle(Vec2{0.0, 0.0}, 50.0);
  GeofenceConfig cfg;
  cfg.enter_margin_m = 2.0;
  cfg.exit_margin_m = 2.0;
  cfg.min_enter_confidence = 0.85;
  cfg.max_exit_confidence = 0.15;
  cfg.min_dwell_ms = 5000;
  cfg.exit_grace_ms = 2000;
  GeofenceMonitor monitor(fence, cfg);
  CHECK(monitor.state() == GeofenceState::kUnknown);

  // Clear inside sample (sdf=50, accuracy 5): candidate timer starts.
  CHECK(monitor.update(0, Vec2{0.0, 0.0}, 5.0) == GeofenceEventType::kNone);
  CHECK(monitor.enter_pending());
  CHECK(monitor.state() == GeofenceState::kUnknown);
  CHECK(monitor.update(3000, Vec2{1.0, 0.0}, 5.0) == GeofenceEventType::kNone);
  CHECK(monitor.state() == GeofenceState::kUnknown);
  // Dwell satisfied at 5000 ms -> ENTER.
  CHECK(monitor.update(5000, Vec2{0.0, 1.0}, 5.0) == GeofenceEventType::kEntered);
  CHECK(monitor.state() == GeofenceState::kInside);
  CHECK_EQ(monitor.entered_since_ms(), static_cast<int64_t>(0));
  CHECK_EQ(monitor.inside_duration_ms(12000), static_cast<int64_t>(12000));

  // Brief excursion in hysteresis band (sdf=-1.5) does not start exit.
  CHECK(monitor.update(6000, Vec2{51.5, 0.0}, 5.0) == GeofenceEventType::kNone);
  CHECK(monitor.state() == GeofenceState::kInside);
  CHECK(!monitor.exit_pending());

  // Clearly outside: exit grace timer starts, event only after 2000 ms.
  CHECK(monitor.update(8000, Vec2{60.0, 0.0}, 5.0) == GeofenceEventType::kNone);
  CHECK(monitor.exit_pending());
  CHECK(monitor.state() == GeofenceState::kInside);
  CHECK(monitor.update(9000, Vec2{61.0, 0.0}, 5.0) == GeofenceEventType::kNone);
  CHECK(monitor.update(10000, Vec2{60.0, 0.0}, 5.0) == GeofenceEventType::kExited);
  CHECK(monitor.state() == GeofenceState::kOutside);
  CHECK_EQ(monitor.inside_duration_ms(20000), static_cast<int64_t>(0));

  // Returning inside re-arms enter dwell.
  CHECK(monitor.update(11000, Vec2{0.0, 0.0}, 5.0) == GeofenceEventType::kNone);
  CHECK(monitor.enter_pending());
  CHECK(monitor.update(15999, Vec2{0.0, 0.0}, 5.0) == GeofenceEventType::kNone);
  CHECK(monitor.update(16000, Vec2{0.0, 0.0}, 5.0) == GeofenceEventType::kEntered);
  CHECK_EQ(monitor.entered_since_ms(), static_cast<int64_t>(11000));
}

TEST_CASE(geofence_monitor_rejects_low_confidence_boundary_samples) {
  const Geofence fence = Geofence::circle(Vec2{0.0, 0.0}, 50.0);
  GeofenceConfig cfg;
  cfg.min_enter_confidence = 0.85;
  cfg.max_exit_confidence = 0.15;
  GeofenceMonitor monitor(fence, cfg);
  // On the boundary with 20 m accuracy: probability 0.5 -> not enter, not exit.
  CHECK(monitor.update(0, Vec2{50.0, 0.0}, 20.0) == GeofenceEventType::kNone);
  CHECK(monitor.state() == GeofenceState::kUnknown);
  CHECK_EQ(monitor.last_inside_probability(), 0.5);
  // Clearly outside sets silent Outside state without event.
  CHECK(monitor.update(1000, Vec2{200.0, 0.0}, 5.0) == GeofenceEventType::kNone);
  CHECK(monitor.state() == GeofenceState::kOutside);
  // Inside by 5 m with 2 m accuracy: p ~ 0.994 -> enter immediately (dwell 0).
  CHECK(monitor.update(2000, Vec2{45.0, 0.0}, 2.0) == GeofenceEventType::kEntered);
}

TEST_CASE(geofence_monitor_polygon_lifecycle_and_reset) {
  const Geofence fence = square_fence();
  GeofenceConfig cfg;
  cfg.enter_margin_m = 1.0;
  cfg.exit_margin_m = 1.0;
  cfg.min_dwell_ms = 1000;
  cfg.exit_grace_ms = 1000;
  GeofenceMonitor monitor(fence, cfg);
  CHECK(monitor.update(0, Vec2{5.0, 5.0}, 2.0) == GeofenceEventType::kNone);
  CHECK(monitor.update(1000, Vec2{5.0, 5.0}, 2.0) == GeofenceEventType::kEntered);
  // Still inside near the edge (sdf = 0.5 >= -1.0 hysteresis) -> no exit.
  CHECK(monitor.update(2000, Vec2{10.5, 5.0}, 1.0) == GeofenceEventType::kNone);
  CHECK(monitor.state() == GeofenceState::kInside);
  // Outside by 5 m for 1 s -> exit.
  CHECK(monitor.update(3000, Vec2{15.0, 5.0}, 1.0) == GeofenceEventType::kNone);
  CHECK(monitor.update(4000, Vec2{15.0, 5.0}, 1.0) == GeofenceEventType::kExited);
  monitor.reset();
  CHECK(monitor.state() == GeofenceState::kUnknown);
  CHECK(!monitor.enter_pending());
  CHECK(!monitor.exit_pending());
}