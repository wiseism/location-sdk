import os
import sys
import unittest

sys.path.insert(0, os.path.abspath(os.path.join(os.path.dirname(__file__), "..")))

from location_sdk_ref.geofence import CircleGeofence, GeofenceConfig, GeofenceMonitor, PolygonGeofence


class GeofenceTests(unittest.TestCase):
    def test_circle_geometry(self):
        fence = CircleGeofence(100.0, 200.0, 50.0)
        self.assertTrue(fence.contains(100.0, 200.0))
        self.assertTrue(fence.contains(150.0, 200.0))
        self.assertFalse(fence.contains(150.1, 200.0))
        self.assertAlmostEqual(fence.signed_distance_m(100.0, 200.0), 50.0, places=9)
        self.assertAlmostEqual(fence.signed_distance_m(165.0, 200.0), -15.0, places=9)
        self.assertAlmostEqual(fence.area_m2, 3.14159265358979323846 * 2500.0, places=9)

    def test_polygon_geometry(self):
        square = PolygonGeofence([(0.0, 0.0), (10.0, 0.0), (10.0, 10.0), (0.0, 10.0)])
        self.assertTrue(square.contains(5.0, 5.0))
        self.assertTrue(square.contains(0.0, 0.0))
        self.assertFalse(square.contains(10.5, 5.0))
        self.assertAlmostEqual(square.signed_distance_m(5.0, 5.0), 5.0, places=9)
        self.assertAlmostEqual(square.signed_distance_m(13.0, 5.0), -3.0, places=9)
        self.assertAlmostEqual(square.area_m2, 100.0, places=9)
        # Concave L-shape.
        lshape = PolygonGeofence([(0, 0), (10, 0), (10, 5), (5, 5), (5, 10), (0, 10)])
        self.assertFalse(lshape.contains(8.0, 8.0))
        self.assertTrue(lshape.contains(2.0, 8.0))
        self.assertAlmostEqual(lshape.area_m2, 75.0, places=9)

    def test_probability(self):
        fence = CircleGeofence(0.0, 0.0, 50.0)
        self.assertAlmostEqual(fence.inside_probability(50.0, 0.0, 10.0), 0.5, places=9)
        self.assertGreater(fence.inside_probability(45.0, 0.0, 2.0), 0.99)
        self.assertLess(fence.inside_probability(55.0, 0.0, 2.0), 0.01)

    def test_monitor_lifecycle(self):
        fence = CircleGeofence(0.0, 0.0, 50.0)
        cfg = GeofenceConfig(
            enter_margin_m=2.0,
            exit_margin_m=2.0,
            min_dwell_ms=5000,
            exit_grace_ms=2000,
        )
        mon = GeofenceMonitor(fence, cfg)
        self.assertEqual(mon.update(0, 0.0, 0.0, 5.0), "none")
        self.assertEqual(mon.update(3000, 1.0, 0.0, 5.0), "none")
        self.assertEqual(mon.update(5000, 0.0, 1.0, 5.0), "entered")
        self.assertEqual(mon.state, "inside")
        self.assertEqual(mon.inside_duration_ms(12000), 12000)
        # Hysteresis band: no exit.
        self.assertEqual(mon.update(6000, 51.5, 0.0, 5.0), "none")
        self.assertEqual(mon.state, "inside")
        self.assertEqual(mon.update(8000, 60.0, 0.0, 5.0), "none")
        self.assertEqual(mon.update(9000, 61.0, 0.0, 5.0), "none")
        self.assertEqual(mon.update(10000, 60.0, 0.0, 5.0), "exited")
        self.assertEqual(mon.state, "outside")
        self.assertEqual(mon.inside_duration_ms(20000), 0)


if __name__ == "__main__":
    unittest.main()