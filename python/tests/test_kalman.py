import math
import os
import random
import sys
import unittest

sys.path.insert(0, os.path.abspath(os.path.join(os.path.dirname(__file__), "..")))

from location_sdk_ref.kalman import KalmanConfig, KalmanFilter2D


class KalmanTests(unittest.TestCase):
    def test_predict_constant_velocity(self):
        kf = KalmanFilter2D()
        kf.initialize((0.0, 0.0), [[1.0, 0.0], [0.0, 1.0]], velocity=(10.0, -5.0))
        kf.predict(2.0)
        self.assertAlmostEqual(kf.state[0], 20.0, places=9)
        self.assertAlmostEqual(kf.state[1], -10.0, places=9)
        self.assertAlmostEqual(kf.state[2], 10.0, places=9)
        self.assertAlmostEqual(kf.state[3], -5.0, places=9)
        self.assertGreater(kf.covariance[0][0], 1.0)

    def test_gate_rejects_outlier(self):
        kf = KalmanFilter2D()
        kf.initialize_with_accuracy((0.0, 0.0), 2.0)
        kf.predict(1.0)
        before = kf.state
        self.assertEqual(kf.update((1000.0, 1000.0), [[9.0, 0.0], [0.0, 9.0]]), "rejected")
        self.assertGreater(kf.last_nis, 100.0)
        for a, b in zip(before, kf.state):
            self.assertAlmostEqual(a, b, places=12)
        self.assertGreater(kf.q_scale, 1.0)

    def test_update_reduces_uncertainty(self):
        kf = KalmanFilter2D()
        kf.initialize_with_accuracy((0.0, 0.0), 10.0)
        before = kf.covariance[0][0]
        kf.predict(1.0)
        self.assertEqual(kf.update((5.0, -3.0), [[16.0, 0.0], [0.0, 16.0]]), "accepted")
        self.assertLess(kf.covariance[0][0], before)

    def test_tracking_and_smoothing(self):
        rng = random.Random(123)
        cfg = KalmanConfig(accel_noise_psd=1.0, adaptive_process_noise=False)
        kf = KalmanFilter2D(cfg)
        kf.initialize_with_accuracy((0.0, 0.0), 8.0)
        truth = []
        filt_sq = 0.0
        for k in range(1, 81):
            tx, ty = 2.0 * k, 0.5 * k
            kf.predict(1.0)
            kf.update((tx + rng.gauss(0, 8), ty + rng.gauss(0, 8)), [[64.0, 0.0], [0.0, 64.0]])
            truth.append((tx, ty))
            ex, ey = kf.position
            filt_sq += (ex - tx) ** 2 + (ey - ty) ** 2
        smoothed = kf.smooth()
        self.assertEqual(len(smoothed), 80)
        smooth_sq = sum(
            (smoothed[i].state[0] - truth[i][0]) ** 2 + (smoothed[i].state[1] - truth[i][1]) ** 2
            for i in range(1, 80)
        )
        self.assertLess(smooth_sq, filt_sq)
        self.assertAlmostEqual(kf.position[0], 160.0, delta=15.0)


if __name__ == "__main__":
    unittest.main()