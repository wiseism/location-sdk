#include "location_sdk/kalman_filter.hpp"

#include <cmath>

#include "test_framework.hpp"

namespace {
using namespace location_sdk;

math::Mat<2, 2> iso_cov(double sigma) {
  math::Mat<2, 2> m;
  m(0, 0) = sigma * sigma;
  m(1, 1) = sigma * sigma;
  return m;
}
}  // namespace

TEST_CASE(kalman_predict_constant_velocity) {
  KalmanFilter2D filter;
  CHECK(!filter.initialized());
  math::Mat<2, 2> p0;
  p0(0, 0) = 1.0;
  p0(1, 1) = 1.0;
  filter.initialize(Vec2{0.0, 0.0}, p0, Vec2{10.0, -5.0});
  filter.predict(2.0);
  const auto& x = filter.state();
  CHECK_NEAR(x[0], 20.0, 1e-9);
  CHECK_NEAR(x[1], -10.0, 1e-9);
  CHECK_NEAR(x[2], 10.0, 1e-9);
  CHECK_NEAR(x[3], -5.0, 1e-9);
  // Position covariance grows according to Q; velocity variance grows as q * dt^2.
  CHECK_GT(filter.covariance()(0, 0), 1.0);
  CHECK_NEAR(filter.covariance()(2, 2), 4.0 + 1.5 * 4.0, 1e-9);
}

TEST_CASE(kalman_update_reduces_uncertainty) {
  KalmanFilter2D filter;
  filter.initialize_with_accuracy(Vec2{0.0, 0.0}, 10.0);
  const double before = filter.covariance()(0, 0);
  filter.predict(1.0);
  const auto result = filter.update(Vec2{5.0, -3.0}, iso_cov(4.0));
  CHECK(result == KalmanFilter2D::UpdateResult::kAccepted);
  CHECK_LT(filter.covariance()(0, 0), before);
  CHECK_NEAR(filter.position().x, 5.0, 4.0);
  CHECK_NEAR(filter.position().y, -3.0, 4.0);
  // Covariance must stay symmetric.
  CHECK_NEAR(filter.covariance()(0, 2), filter.covariance()(2, 0), 1e-12);
  CHECK_NEAR(filter.covariance()(1, 3), filter.covariance()(3, 1), 1e-12);
}

TEST_CASE(kalman_gate_rejects_outlier) {
  KalmanFilter2D filter;
  filter.initialize_with_accuracy(Vec2{0.0, 0.0}, 2.0);
  filter.predict(1.0);
  const auto state_before = filter.state();
  const auto cov_before = filter.covariance();
  const auto result = filter.update(Vec2{1000.0, 1000.0}, iso_cov(3.0));
  CHECK(result == KalmanFilter2D::UpdateResult::kRejectedGate);
  CHECK_GT(filter.last_nis(), 100.0);
  for (int i = 0; i < 4; ++i) CHECK_NEAR(filter.state()[i], state_before[i], 1e-12);
  CHECK_NEAR(filter.covariance()(0, 0), cov_before(0, 0), 1e-12);
  // Adaptive Q should have widened after the rejected innovation.
  CHECK_GT(filter.adaptive_q_scale(), 1.0);
}

TEST_CASE(kalman_update_before_init_is_ignored) {
  KalmanFilter2D filter;
  const auto result = filter.update(Vec2{1.0, 2.0}, iso_cov(1.0));
  CHECK(result == KalmanFilter2D::UpdateResult::kNotInitialized);
}

TEST_CASE(kalman_adaptive_q_reacts_to_innovation) {
  KalmanConfig cfg;
  cfg.gate_chi2 = 100.0;
  cfg.adaptive_alpha = 0.5;
  cfg.accel_noise_psd = 0.0;
  cfg.initial_velocity_sigma_mps = 0.0;
  KalmanFilter2D filter(cfg);
  filter.initialize_with_accuracy(Vec2{0.0, 0.0}, 0.1);
  filter.predict(1.0);
  // S = 0.01 + 0.01 = 0.02, innovation 0.3 m => NIS = 4.5, below gate; target scale = 2.25.
  const auto res = filter.update(Vec2{0.3, 0.0}, iso_cov(0.1));
  CHECK(res == KalmanFilter2D::UpdateResult::kAccepted);
  CHECK_GT(filter.last_nis(), 4.0);
  CHECK_GT(filter.adaptive_q_scale(), 1.5);
}

TEST_CASE(kalman_tracks_noisy_linear_trajectory_better_than_raw) {
  KalmanConfig cfg;
  cfg.accel_noise_psd = 0.5;
  cfg.adaptive_process_noise = false;
  KalmanFilter2D filter(cfg);
  filter.initialize_with_accuracy(Vec2{0.0, 0.0}, 8.0);
  filter.predict(1.0);
  filter.update(Vec2{0.0, 0.0}, iso_cov(8.0));

  // Deterministic pseudo-noise.
  unsigned int seed = 12345u;
  auto next_noise = [&seed]() {
    seed = seed * 1664525u + 1013904223u;
    const double u = static_cast<double>((seed >> 8) & 0xFFFFu) / 65535.0 - 0.5;
    return u * 2.0 * 16.0;  // ~ uniform [-16,16] m noise
  };

  double raw_sq = 0.0;
  double filt_sq = 0.0;
  constexpr int kSteps = 120;
  for (int k = 1; k <= kSteps; ++k) {
    const double true_x = 1.5 * k;
    const double true_y = -0.5 * k;
    const double zx = true_x + next_noise();
    const double zy = true_y + next_noise();
    filter.predict(1.0);
    filter.update(Vec2{zx, zy}, iso_cov(8.0));
    const Vec2 est = filter.position();
    if (k > 10) {
      raw_sq += (zx - true_x) * (zx - true_x) + (zy - true_y) * (zy - true_y);
      filt_sq += (est.x - true_x) * (est.x - true_x) + (est.y - true_y) * (est.y - true_y);
    }
  }
  const double raw_rmse = std::sqrt(raw_sq / (2.0 * (kSteps - 10)));
  const double filt_rmse = std::sqrt(filt_sq / (2.0 * (kSteps - 10)));
  CHECK_GT(raw_rmse, 6.0);
  CHECK_LT(filt_rmse, raw_rmse * 0.6);
  CHECK_NEAR(filter.velocity().x, 1.5, 0.5);
}

TEST_CASE(kalman_rts_smoother_improves_offline_estimate) {
  KalmanConfig cfg;
  cfg.accel_noise_psd = 1.0;
  cfg.adaptive_process_noise = false;
  KalmanFilter2D filter(cfg);
  filter.initialize_with_accuracy(Vec2{0.0, 0.0}, 8.0);

  int seed = 777;
  auto noise = [&seed]() {
    seed = (seed * 1103515245 + 12345) & 0x7fffffff;
    return (static_cast<double>(seed) / 0x7fffffff - 0.5) * 16.0;
  };
  std::vector<Vec2> truth;
  double filter_sq = 0.0;
  for (int k = 1; k <= 80; ++k) {
    const Vec2 true_pos{2.0 * k, 0.5 * k};
    filter.predict(1.0);
    filter.update(Vec2{true_pos.x + noise(), true_pos.y + noise()}, iso_cov(8.0));
    truth.push_back(true_pos);
    const Vec2 est = filter.position();
    if (k > 1) filter_sq += (est.x - true_pos.x) * (est.x - true_pos.x) + (est.y - true_pos.y) * (est.y - true_pos.y);
  }
  const auto smoothed = filter.smooth();
  CHECK_EQ(smoothed.size(), truth.size());
  double smooth_sq = 0.0;
  for (std::size_t i = 1; i < smoothed.size(); ++i) {
    const Vec2 est{smoothed[i].state[0], smoothed[i].state[1]};
    smooth_sq += (est.x - truth[i].x) * (est.x - truth[i].x) + (est.y - truth[i].y) * (est.y - truth[i].y);
  }
  // RTS smoothing must reduce total squared error versus the causal filter.
  CHECK_GT(filter_sq, smooth_sq);
  CHECK_GT(smoothed[40].covariance(0, 0), 0.0);
}