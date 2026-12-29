import math
import os
import sys
import unittest

sys.path.insert(0, os.path.abspath(os.path.join(os.path.dirname(__file__), "..")))

from location_sdk_ref.engine import ReferenceConfig, ReferenceEngine
from location_sdk_ref.fusion import FusionConfig
from location_sdk_ref.geofence import CircleGeofence, GeofenceConfig
from location_sdk_ref.kalman import KalmanConfig
from location_sdk_ref.metrics import evaluate_positions, geofence_metrics, percentile
from location_sdk_ref.simulator import generate_measurements, generate_track


class PipelineTests(unittest.TestCase):
    def test_metrics(self):
        truth = [(0.0, 0.0), (1.0, 0.0), (0.0, 1.0), (0.0, 0.0)]
        est = [(0.0, 0.0), (2.0, 0.0), (0.0, 2.0), (0.0, 0.0)]
        stats = evaluate_positions(truth, est)
        self.assertEqual(stats.count, 4)
        self.assertAlmostEqual(stats.rmse_2d, math.sqrt((0 + 1 + 1 + 0) / 4.0), places=9)
        self.assertAlmostEqual(stats.max_error, 1.0, places=9)
        self.assertAlmostEqual(stats.cep50, 0.5, places=9)
        self.assertAlmostEqual(percentile([1, 2, 3, 4], 50), 2.5, places=9)
        m = geofence_metrics([True, True, False, False], [True, False, False, True])
        self.assertEqual(m["tp"], 1)
        self.assertEqual(m["fp"], 1)
        self.assertEqual(m["fn"], 1)
        self.assertEqual(m["tn"], 1)

    def test_reference_engine_replay_accuracy_and_events(self):
        track = generate_track(start_east_m=-80.0, speed_mps=3.0, duration_s=60.0, dt_s=1.0)
        measurements = generate_measurements(track, seed=7, gnss_sigma_m=5.0, outlier_probability=0.03)
        cfg = ReferenceConfig(
            fusion=FusionConfig(half_life_s=30.0),
            kalman=KalmanConfig(accel_noise_psd=0.8, adaptive_process_noise=False),
        )
        engine = ReferenceEngine(config=cfg)
        engine.add_geofence(
            "office",
            CircleGeofence(0.0, 0.0, 20.0),
            GeofenceConfig(enter_margin_m=2.0, exit_margin_m=2.0, min_enter_confidence=0.85, max_exit_confidence=0.15),
        )
        estimates, events = engine.ingest_all(measurements)
        accepted = [e for e in estimates if e.accepted]
        self.assertGreater(len(accepted), 40)
        self.assertTrue(any(e.rejected_reason in ("jump", "implied_speed") for e in estimates))

        def truth_at(t: float):
            # Track walks east at 3 m/s from -80 m, one sample per second.
            return (-80.0 + 3.0 * t, 0.0)

        truth = [truth_at(e.timestamp_s) for e in accepted]
        est = [(e.x, e.y) for e in accepted]
        stats = evaluate_positions(truth, est)
        self.assertLess(stats.rmse_2d, 5.0)
        self.assertLess(stats.cep95, 12.0)

        # Raw GNSS RMSE should be worse than the filtered estimate.
        gnss = [m for m in measurements if m.source == "gnss"]
        raw_stats = evaluate_positions(
            [truth_at(m.timestamp_s) for m in gnss], [(m.x, m.y) for m in gnss]
        )
        self.assertLess(stats.rmse_2d, raw_stats.rmse_2d)

        types = [ev[1] for ev in events]
        self.assertIn("entered", types)
        self.assertIn("exited", types)
        self.assertLess(types.index("entered"), types.index("exited"))


if __name__ == "__main__":
    unittest.main()