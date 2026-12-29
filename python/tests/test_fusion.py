import math
import os
import sys
import unittest

sys.path.insert(0, os.path.abspath(os.path.join(os.path.dirname(__file__), "..")))

from location_sdk_ref.fusion import (
    FusionConfig,
    LocalMeasurement,
    compute_weight,
    covariance_intersection,
    fuse,
)


class FusionTests(unittest.TestCase):
    def test_weights(self):
        cfg = FusionConfig(half_life_s=30.0)
        recent = LocalMeasurement(100.0, 0.0, 0.0, 10.0, "gnss")
        old = LocalMeasurement(40.0, 0.0, 0.0, 10.0, "gnss")
        accurate = LocalMeasurement(100.0, 0.0, 0.0, 5.0, "gnss")
        cell = LocalMeasurement(100.0, 0.0, 0.0, 10.0, "cell")
        w = compute_weight(recent, 100.0, cfg)
        self.assertAlmostEqual(compute_weight(old, 100.0, cfg) / w, 0.25, places=9)
        self.assertAlmostEqual(compute_weight(accurate, 100.0, cfg) / w, 4.0, places=9)
        self.assertLess(compute_weight(cell, 100.0, cfg), w)
        expired = LocalMeasurement(-100.0, 0.0, 0.0, 5.0, "gnss")
        self.assertEqual(compute_weight(expired, 100.0, cfg), 0.0)

    def test_weighted_mean_and_variance(self):
        ms = [
            LocalMeasurement(10.0, 0.0, 0.0, 10.0, "wifi"),
            LocalMeasurement(10.0, 10.0, 0.0, 5.0, "wifi"),
        ]
        fix = fuse(ms, 10.0)
        self.assertTrue(fix.valid)
        self.assertAlmostEqual(fix.x, 8.0, places=9)
        self.assertAlmostEqual(fix.y, 0.0, places=9)
        self.assertAlmostEqual(fix.variance, 1.0 / (0.75 * (0.01 + 0.04)), places=6)
        self.assertAlmostEqual(fix.effective_measurements, 2.0, places=9)

    def test_huber_downweights_outlier(self):
        ms = [
            LocalMeasurement(0.0, 0.0, 0.0, 5.0, "gnss"),
            LocalMeasurement(0.0, 1.0, 0.0, 5.0, "gnss"),
            LocalMeasurement(0.0, 100.0, 0.0, 5.0, "gnss"),
        ]
        robust = fuse(ms, 0.0)
        self.assertLess(abs(robust.x), 5.0)
        plain = fuse(ms, 0.0, FusionConfig(use_huber=False))
        self.assertAlmostEqual(plain.x, 101.0 / 3.0, places=6)

    def test_low_quality_source_pulls_less(self):
        ms = [
            LocalMeasurement(0.0, 0.0, 0.0, 8.0, "gnss"),
            LocalMeasurement(0.0, 100.0, 0.0, 150.0, "cell"),
        ]
        fix = fuse(ms, 0.0)
        self.assertGreater(fix.x, 0.0)
        self.assertLess(fix.x, 0.3)
        self.assertEqual(fix.contributing_sources, 2)
        self.assertEqual(fix.dominant_source, "gnss")

    def test_covariance_intersection(self):
        res = covariance_intersection([(0.0, 0.0, [[4.0, 0.0], [0.0, 1.0]]), (10.0, 0.0, [[1.0, 0.0], [0.0, 4.0]])])
        self.assertIsNotNone(res)
        x, y, cov = res
        self.assertGreater(x, 0.0)
        self.assertLess(x, 10.0)
        self.assertAlmostEqual(y, 0.0, places=9)
        self.assertLessEqual(cov[0][0] + cov[1][1], 5.0 + 1e-6)
        self.assertIsNone(covariance_intersection([]))


if __name__ == "__main__":
    unittest.main()