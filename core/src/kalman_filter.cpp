#include "location_sdk/kalman_filter.hpp"

#include <algorithm>
#include <cmath>

namespace location_sdk {
namespace {

using math::Mat;
using math::Vec;

Mat<4, 4> make_transition(double dt) noexcept {
  Mat<4, 4> f = math::identity<4>();
  f(0, 2) = dt;
  f(1, 3) = dt;
  return f;
}

Mat<4, 4> make_process_noise(double dt, double psd, double scale) noexcept {
  const double dt2 = dt * dt;
  const double dt3 = dt2 * dt;
  const double dt4 = dt2 * dt2;
  const double q = psd * scale;
  Mat<4, 4> out;
  out(0, 0) = q * dt4 / 4.0;
  out(0, 2) = q * dt3 / 2.0;
  out(1, 1) = q * dt4 / 4.0;
  out(1, 3) = q * dt3 / 2.0;
  out(2, 0) = q * dt3 / 2.0;
  out(2, 2) = q * dt2;
  out(3, 1) = q * dt3 / 2.0;
  out(3, 3) = q * dt2;
  return out;
}

}  // namespace

KalmanFilter2D::KalmanFilter2D(const KalmanConfig& config) : config_(config) { reset(); }

void KalmanFilter2D::reset() noexcept {
  initialized_ = false;
  x_.fill(0.0);
  P_ = Covariance{};
  q_scale_ = 1.0;
  last_nis_ = 0.0;
  last_dt_s_ = 0.0;
  history_.clear();
}

void KalmanFilter2D::initialize(const Vec2& position_m, const MeasurementCovariance& position_cov,
                                const Vec2& velocity_mps) noexcept {
  x_[0] = position_m.x;
  x_[1] = position_m.y;
  x_[2] = velocity_mps.x;
  x_[3] = velocity_mps.y;
  P_ = Covariance{};
  P_(0, 0) = position_cov(0, 0);
  P_(0, 1) = position_cov(0, 1);
  P_(1, 0) = position_cov(1, 0);
  P_(1, 1) = position_cov(1, 1);
  const double v2 = config_.initial_velocity_sigma_mps * config_.initial_velocity_sigma_mps;
  P_(2, 2) = v2;
  P_(3, 3) = v2;
  initialized_ = true;
  q_scale_ = 1.0;
  last_nis_ = 0.0;
  last_dt_s_ = 0.0;
  history_.clear();
}

void KalmanFilter2D::initialize_with_accuracy(const Vec2& position_m, double horizontal_accuracy_m) noexcept {
  const double sigma = std::max(horizontal_accuracy_m, 1e-3);
  MeasurementCovariance cov{};
  cov(0, 0) = sigma * sigma;
  cov(1, 1) = sigma * sigma;
  initialize(position_m, cov);
}

double KalmanFilter2D::position_sigma_m() const noexcept {
  // Approximate radial 1-sigma (RMS of two axes): sqrt(trace(P_pos)).
  return std::sqrt(std::max(0.0, P_(0, 0) + P_(1, 1)));
}

void KalmanFilter2D::record_transition(const Mat<4, 4>& f, const State& x_pred,
                                       const Covariance& p_pred) noexcept {
  Step step;
  step.transition = f;
  step.x_pred = x_pred;
  step.p_pred = p_pred;
  step.x_filt = x_pred;
  step.p_filt = p_pred;
  if (history_.size() >= config_.max_history && !history_.empty()) {
    history_.erase(history_.begin());
  }
  history_.push_back(step);
}

void KalmanFilter2D::predict(double dt_s) noexcept {
  if (!initialized_ || !(dt_s > 0.0) || !std::isfinite(dt_s)) return;
  const double dt = std::min(dt_s, config_.max_predict_dt_s);
  last_dt_s_ = dt;
  const Mat<4, 4> f = make_transition(dt);
  const Mat<4, 4> q = make_process_noise(dt, config_.accel_noise_psd, q_scale_);
  const State x_pred = math::multiply(f, x_);
  const Covariance p_pred = math::symmetrize(math::add(math::multiply(math::multiply(f, P_), math::transpose(f)), q));
  x_ = x_pred;
  P_ = p_pred;
  record_transition(f, x_pred, p_pred);
}

KalmanFilter2D::UpdateResult KalmanFilter2D::update(const Vec2& measurement_m,
                                                    const MeasurementCovariance& measurement_cov) noexcept {
  if (!initialized_) return UpdateResult::kNotInitialized;

  // H = [I2 0].
  const Vec<2> innovation{measurement_m.x - x_[0], measurement_m.y - x_[1]};

  // S = H P H^T + R = P_pos + R.
  Mat<2, 2> s;
  s(0, 0) = P_(0, 0) + measurement_cov(0, 0);
  s(0, 1) = P_(0, 1) + measurement_cov(0, 1);
  s(1, 0) = P_(1, 0) + measurement_cov(1, 0);
  s(1, 1) = P_(1, 1) + measurement_cov(1, 1);
  Mat<2, 2> s_inv;
  if (!math::invert(s, &s_inv)) {
    last_nis_ = 0.0;
    return UpdateResult::kRejectedGate;
  }

  // NIS = y^T S^-1 y.
  const Vec<2> s_inv_y = math::multiply(s_inv, innovation);
  const double nis = innovation[0] * s_inv_y[0] + innovation[1] * s_inv_y[1];
  last_nis_ = nis;

  if (!std::isfinite(nis) || nis > config_.gate_chi2) {
    // Reject outlier; keep predicted state, but let adaptive Q widen next time.
    if (config_.adaptive_process_noise) {
      const double target = std::clamp(nis / 2.0, config_.min_adaptive_scale, config_.max_adaptive_scale);
      q_scale_ = std::clamp((1.0 - config_.adaptive_alpha) * q_scale_ + config_.adaptive_alpha * target,
                            config_.min_adaptive_scale, config_.max_adaptive_scale);
    }
    if (!history_.empty()) {
      history_.back().x_filt = x_;
      history_.back().p_filt = P_;
    }
    return UpdateResult::kRejectedGate;
  }

  // Kalman gain K = P H^T S^-1 (4x2). P H^T is the first two columns of P.
  Mat<4, 2> pht;
  for (std::size_t r = 0; r < 4; ++r) {
    pht(r, 0) = P_(r, 0);
    pht(r, 1) = P_(r, 1);
  }
  const Mat<4, 2> k = math::multiply(pht, s_inv);
  const Vec<4> k_y = math::multiply(k, innovation);
  for (std::size_t i = 0; i < 4; ++i) x_[i] += k_y[i];

  // Joseph form: P = (I - K H) P (I - K H)^T + K R K^T.
  Mat<4, 4> i_kh = math::identity<4>();
  for (std::size_t r = 0; r < 4; ++r) {
    i_kh(r, 0) -= k(r, 0);
    i_kh(r, 1) -= k(r, 1);
  }
  const Mat<4, 4> left = math::multiply(math::multiply(i_kh, P_), math::transpose(i_kh));
  const Mat<4, 2> kr = math::multiply(k, measurement_cov);
  const Mat<4, 4> right = math::multiply(kr, math::transpose(k));
  P_ = math::symmetrize(math::add(left, right));

  if (config_.adaptive_process_noise) {
    const double target = std::clamp(nis / 2.0, config_.min_adaptive_scale, config_.max_adaptive_scale);
    q_scale_ = std::clamp((1.0 - config_.adaptive_alpha) * q_scale_ + config_.adaptive_alpha * target,
                          config_.min_adaptive_scale, config_.max_adaptive_scale);
  }

  if (history_.empty()) {
    Step step;
    step.transition = math::identity<4>();
    step.x_pred = x_;
    step.p_pred = P_;
    history_.push_back(step);
  }
  history_.back().x_filt = x_;
  history_.back().p_filt = P_;
  return UpdateResult::kAccepted;
}

std::vector<KalmanFilter2D::SmoothedEstimate> KalmanFilter2D::smooth() const {
  std::vector<SmoothedEstimate> out;
  if (!initialized_ || history_.empty()) return out;
  const std::size_t n = history_.size();
  out.resize(n);
  out[n - 1].state = history_[n - 1].x_filt;
  out[n - 1].covariance = history_[n - 1].p_filt;
  for (std::size_t idx = n - 1; idx-- > 0;) {
    const Step& cur = history_[idx];
    const Step& next = history_[idx + 1];
    Covariance p_pred_next_inv;
    if (!math::invert(next.p_pred, &p_pred_next_inv)) {
      out[idx].state = cur.x_filt;
      out[idx].covariance = cur.p_filt;
      continue;
    }
    // C = P_filt[k] * F_{k+1}^T * inv(P_pred[k+1]).
    const Covariance c = math::multiply(math::multiply(cur.p_filt, math::transpose(next.transition)),
                                        p_pred_next_inv);
    State delta{};
    for (std::size_t i = 0; i < 4; ++i) delta[i] = out[idx + 1].state[i] - next.x_pred[i];
    const State c_delta = math::multiply(c, delta);
    for (std::size_t i = 0; i < 4; ++i) out[idx].state[i] = cur.x_filt[i] + c_delta[i];

    const Covariance p_diff = math::sub(out[idx + 1].covariance, next.p_pred);
    const Covariance c_p = math::multiply(c, p_diff);
    const Covariance c_p_ct = math::multiply(c_p, math::transpose(c));
    out[idx].covariance = math::symmetrize(math::add(cur.p_filt, c_p_ct));
  }
  return out;
}

}  // namespace location_sdk