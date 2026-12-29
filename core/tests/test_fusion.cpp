#include "location_sdk/fusion.hpp"

#include "test_framework.hpp"

namespace {
using namespace location_sdk;

LocalMeasurement local_m(double t, double x, double y, double acc, PositionSource src, double trust = 1.0) {
  LocalMeasurement m;
  m.timestamp_s = t;
  m.position_m = Vec2{x, y};
  m.accuracy_m = acc;
  m.source = src;
  m.trust = trust;
  return m;
}
}  // namespace

TEST_CASE(fusion_weights_reflect_accuracy_recency_and_reliability) {
  MultiSourceFusion fusion;
  const double now = 100.0;
  const auto recent_gnss = local_m(100.0, 0.0, 0.0, 10.0, PositionSource::kGnss);
  const auto old_gnss = local_m(40.0, 0.0, 0.0, 10.0, PositionSource::kGnss);  // 60s old, half-life 30s
  const auto accurate_gnss = local_m(100.0, 0.0, 0.0, 5.0, PositionSource::kGnss);
  const auto cell = local_m(100.0, 0.0, 0.0, 10.0, PositionSource::kCell);
  const auto expired = local_m(-50.0, 0.0, 0.0, 5.0, PositionSource::kGnss);

  const double w_recent = fusion.compute_weight(recent_gnss, now);
  const double w_old = fusion.compute_weight(old_gnss, now);
  const double w_accurate = fusion.compute_weight(accurate_gnss, now);
  const double w_cell = fusion.compute_weight(cell, now);
  CHECK_GT(w_recent, 0.0);
  CHECK_NEAR(w_old / w_recent, 0.25, 1e-9);  // 2 half-lives -> 1/4
  CHECK_NEAR(w_accurate / w_recent, 4.0, 1e-9);  // inverse variance
  CHECK_LT(w_cell, w_recent);
  CHECK_EQ(fusion.compute_weight(expired, now), 0.0);
  // trust scales linearly and is clamped to [0,1].
  const auto half_trust = local_m(100.0, 0.0, 0.0, 10.0, PositionSource::kGnss, 0.5);
  CHECK_NEAR(fusion.compute_weight(half_trust, now), 0.5 * w_recent, 1e-9);
  const auto over_trust = local_m(100.0, 0.0, 0.0, 10.0, PositionSource::kGnss, 5.0);
  CHECK_NEAR(fusion.compute_weight(over_trust, now), w_recent, 1e-9);
}

TEST_CASE(fusion_inverse_variance_weighted_mean) {
  MultiSourceFusion fusion;
  // Same source, same time: weights proportional to 1/sigma^2.
  const std::vector<LocalMeasurement> ms = {
      local_m(10.0, 0.0, 0.0, 10.0, PositionSource::kWifi),
      local_m(10.0, 10.0, 0.0, 5.0, PositionSource::kWifi),
  };
  const FusedFix fix = fusion.fuse(ms, 10.0);
  CHECK(fix.valid);
  // w1 = 1/100, w2 = 1/25 -> x = (0*0.01 + 10*0.04)/0.05 = 8.0
  CHECK_NEAR(fix.position_m.x, 8.0, 1e-9);
  CHECK_NEAR(fix.position_m.y, 0.0, 1e-9);
  // Information = 0.75 * (1/100 + 1/25) = 0.0375 -> var = 26.6667.
  CHECK_NEAR(fix.covariance(0, 0), 1.0 / 0.0375, 1e-6);
  CHECK_NEAR(fix.accuracy_m, std::sqrt(2.0 / 0.0375), 1e-6);
  CHECK_NEAR(fix.effective_measurements, 2.0, 1e-9);
  CHECK_EQ(fix.contributing_sources, 1);
  CHECK(fix.dominant_source == PositionSource::kWifi);
}

TEST_CASE(fusion_low_quality_source_pulls_less) {
  MultiSourceFusion fusion;
  const std::vector<LocalMeasurement> ms = {
      local_m(0.0, 0.0, 0.0, 8.0, PositionSource::kGnss),
      local_m(0.0, 100.0, 0.0, 150.0, PositionSource::kCell),
  };
  const FusedFix fix = fusion.fuse(ms, 0.0);
  CHECK(fix.valid);
  // Fused point must stay much closer to GNSS than to cell tower.
  CHECK_GT(fix.position_m.x, 0.0);
  CHECK_LT(fix.position_m.x, 0.2);
  CHECK_EQ(fix.contributing_sources, 2);
  CHECK(fix.dominant_source == PositionSource::kGnss);
}

TEST_CASE(fusion_huber_irls_downweights_outlier) {
  FusionConfig cfg;
  cfg.use_huber = true;
  MultiSourceFusion fusion(cfg);
  const std::vector<LocalMeasurement> ms = {
      local_m(0.0, 0.0, 0.0, 5.0, PositionSource::kGnss),
      local_m(0.0, 1.0, 0.0, 5.0, PositionSource::kGnss),
      local_m(0.0, 100.0, 0.0, 5.0, PositionSource::kGnss),
  };
  const FusedFix robust = fusion.fuse(ms, 0.0);
  CHECK(robust.valid);
  // Plain mean would be 33.7; Huber must pull the result near the consistent cluster.
  CHECK_LT(std::fabs(robust.position_m.x), 5.0);

  FusionConfig plain_cfg;
  plain_cfg.use_huber = false;
  MultiSourceFusion plain(plain_cfg);
  const FusedFix non_robust = plain.fuse(ms, 0.0);
  CHECK_NEAR(non_robust.position_m.x, (0.0 + 1.0 + 100.0) / 3.0, 1e-6);
  CHECK_GT(std::fabs(non_robust.position_m.x), 30.0);
}

TEST_CASE(fusion_multiple_identical_sources_reduce_variance) {
  MultiSourceFusion fusion;
  std::vector<LocalMeasurement> ms;
  for (int i = 0; i < 4; ++i) ms.push_back(local_m(0.0, 0.0, 0.0, 10.0, PositionSource::kGnss));
  const FusedFix fix = fusion.fuse(ms, 0.0);
  CHECK(fix.valid);
  CHECK_NEAR(fix.covariance(0, 0), 100.0 / 4.0, 1e-6);
  CHECK_NEAR(fix.effective_measurements, 4.0, 1e-9);
}

TEST_CASE(fusion_empty_and_expired_returns_invalid) {
  MultiSourceFusion fusion;
  CHECK(!fusion.fuse({}, 0.0).valid);
  const std::vector<LocalMeasurement> old = {local_m(-1000.0, 0.0, 0.0, 5.0, PositionSource::kGnss)};
  CHECK(!fusion.fuse(old, 0.0).valid);
}

TEST_CASE(fusion_covariance_intersection_combines_correlated_sources) {
  MultiSourceFusion fusion;
  CovarianceMeasurement a;
  a.position_m = Vec2{0.0, 0.0};
  a.covariance(0, 0) = 4.0;
  a.covariance(1, 1) = 1.0;
  CovarianceMeasurement b;
  b.position_m = Vec2{10.0, 0.0};
  b.covariance(0, 0) = 1.0;
  b.covariance(1, 1) = 4.0;
  const FusedFix fix = fusion.fuse_covariance_intersection({a, b});
  CHECK(fix.valid);
  CHECK_GT(fix.position_m.x, 0.0);
  CHECK_LT(fix.position_m.x, 10.0);
  CHECK_NEAR(fix.position_m.y, 0.0, 1e-9);
  // CI must not be overconfident: trace <= best individual trace (5.0).
  CHECK_LE(math::trace(fix.covariance), 5.0 + 1e-6);
  CHECK_GT(math::trace(fix.covariance), 0.0);

  // Single source is returned as-is.
  const FusedFix single = fusion.fuse_covariance_intersection({a});
  CHECK(single.valid);
  CHECK_NEAR(single.position_m.x, 0.0, 1e-12);
  CHECK_NEAR(single.covariance(0, 0), 4.0, 1e-12);

  // Singular covariance input is ignored.
  CovarianceMeasurement bad;
  bad.covariance(0, 0) = 0.0;
  CHECK(!fusion.fuse_covariance_intersection({bad}).valid);
}

TEST_CASE(fusion_geo_measurement_projection) {
  const GeoPoint origin{31.8206, 117.2272, 30.0};
  PositionMeasurement pm;
  pm.timestamp_s = 1.0;
  pm.geo = origin;
  pm.geo.latitude_deg += 0.001;
  pm.horizontal_accuracy_m = 6.0;
  pm.source = PositionSource::kGnss;
  const LocalMeasurement lm = to_local_measurement(pm, origin);
  CHECK_NEAR(lm.position_m.x, 0.0, 1e-6);
  CHECK_GT(lm.position_m.y, 110.0);
  CHECK_LT(lm.position_m.y, 112.0);
  CHECK_EQ(lm.accuracy_m, 6.0);
  CHECK(lm.source == PositionSource::kGnss);
}