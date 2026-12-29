#pragma once

// Small fixed-size matrix/vector utilities for the Kalman filter.
// Deliberately dependency-free (no Eigen) so the core builds anywhere.

#include <array>
#include <cmath>
#include <cstddef>
#include <utility>

namespace location_sdk {
namespace math {

template <std::size_t N>
using Vec = std::array<double, N>;

template <std::size_t R, std::size_t C>
struct Mat {
  std::array<double, R * C> data{};

  double& operator()(std::size_t r, std::size_t c) noexcept { return data[r * C + c]; }
  double operator()(std::size_t r, std::size_t c) const noexcept { return data[r * C + c]; }

  static Mat zero() noexcept { return Mat{}; }
};

template <std::size_t N>
Mat<N, N> identity() noexcept {
  Mat<N, N> m;
  for (std::size_t i = 0; i < N; ++i) m(i, i) = 1.0;
  return m;
}

template <std::size_t R, std::size_t C>
Mat<C, R> transpose(const Mat<R, C>& a) noexcept {
  Mat<C, R> out;
  for (std::size_t r = 0; r < R; ++r) {
    for (std::size_t c = 0; c < C; ++c) out(c, r) = a(r, c);
  }
  return out;
}

template <std::size_t R, std::size_t K, std::size_t C>
Mat<R, C> multiply(const Mat<R, K>& a, const Mat<K, C>& b) noexcept {
  Mat<R, C> out;
  for (std::size_t r = 0; r < R; ++r) {
    for (std::size_t k = 0; k < K; ++k) {
      const double aik = a(r, k);
      if (aik == 0.0) continue;
      for (std::size_t c = 0; c < C; ++c) out(r, c) += aik * b(k, c);
    }
  }
  return out;
}

template <std::size_t R, std::size_t C>
Vec<R> multiply(const Mat<R, C>& a, const Vec<C>& v) noexcept {
  Vec<R> out{};
  for (std::size_t r = 0; r < R; ++r) {
    double sum = 0.0;
    for (std::size_t c = 0; c < C; ++c) sum += a(r, c) * v[c];
    out[r] = sum;
  }
  return out;
}

template <std::size_t R, std::size_t C>
Mat<R, C> add(const Mat<R, C>& a, const Mat<R, C>& b) noexcept {
  Mat<R, C> out;
  for (std::size_t i = 0; i < R * C; ++i) out.data[i] = a.data[i] + b.data[i];
  return out;
}

template <std::size_t R, std::size_t C>
Mat<R, C> sub(const Mat<R, C>& a, const Mat<R, C>& b) noexcept {
  Mat<R, C> out;
  for (std::size_t i = 0; i < R * C; ++i) out.data[i] = a.data[i] - b.data[i];
  return out;
}

template <std::size_t R, std::size_t C>
Mat<R, C> scale(const Mat<R, C>& a, double s) noexcept {
  Mat<R, C> out;
  for (std::size_t i = 0; i < R * C; ++i) out.data[i] = a.data[i] * s;
  return out;
}

template <std::size_t N>
Mat<N, N> symmetrize(const Mat<N, N>& a) noexcept {
  Mat<N, N> out;
  for (std::size_t r = 0; r < N; ++r) {
    for (std::size_t c = 0; c < N; ++c) out(r, c) = 0.5 * (a(r, c) + a(c, r));
  }
  return out;
}

template <std::size_t N>
double trace(const Mat<N, N>& a) noexcept {
  double sum = 0.0;
  for (std::size_t i = 0; i < N; ++i) sum += a(i, i);
  return sum;
}

/// Gauss-Jordan inverse with partial pivoting. Returns false if singular.
template <std::size_t N>
bool invert(const Mat<N, N>& a, Mat<N, N>* out) noexcept {
  Mat<N, N> m = a;
  Mat<N, N> inv = identity<N>();
  for (std::size_t col = 0; col < N; ++col) {
    std::size_t pivot = col;
    double best = std::fabs(m(col, col));
    for (std::size_t r = col + 1; r < N; ++r) {
      const double v = std::fabs(m(r, col));
      if (v > best) {
        best = v;
        pivot = r;
      }
    }
    if (best < 1e-15) return false;
    if (pivot != col) {
      for (std::size_t c = 0; c < N; ++c) {
        std::swap(m(col, c), m(pivot, c));
        std::swap(inv(col, c), inv(pivot, c));
      }
    }
    const double diag = m(col, col);
    for (std::size_t c = 0; c < N; ++c) {
      m(col, c) /= diag;
      inv(col, c) /= diag;
    }
    for (std::size_t r = 0; r < N; ++r) {
      if (r == col) continue;
      const double factor = m(r, col);
      if (factor == 0.0) continue;
      for (std::size_t c = 0; c < N; ++c) {
        m(r, c) -= factor * m(col, c);
        inv(r, c) -= factor * inv(col, c);
      }
    }
  }
  *out = inv;
  return true;
}

/// Quadratic form v^T * M * v.
template <std::size_t N>
double quadratic_form(const Vec<N>& v, const Mat<N, N>& m) noexcept {
  const Vec<N> mv = multiply(m, v);
  double sum = 0.0;
  for (std::size_t i = 0; i < N; ++i) sum += v[i] * mv[i];
  return sum;
}

}  // namespace math
}  // namespace location_sdk