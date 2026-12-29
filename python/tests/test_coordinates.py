import math
import os
import sys
import unittest

sys.path.insert(0, os.path.abspath(os.path.join(os.path.dirname(__file__), "..")))

from location_sdk_ref import coordinates as C


class CoordinateTests(unittest.TestCase):
    def test_ecef_roundtrip(self):
        for lat, lon, alt in [(31.8206, 117.2272, 30.0), (39.9042, 116.4074, 50.0), (-33.8688, 151.2093, 58.0)]:
            x, y, z = C.geodetic_to_ecef(lat, lon, alt)
            rlat, rlon, ralt = C.ecef_to_geodetic(x, y, z)
            self.assertAlmostEqual(rlat, lat, places=9)
            self.assertAlmostEqual(rlon, lon, places=9)
            self.assertAlmostEqual(ralt, alt, places=4)

    def test_gcj_roundtrip_and_outside(self):
        lat, lon = 31.8206, 117.2272
        glat, glon = C.wgs84_to_gcj02(lat, lon)
        self.assertGreater(C.haversine_m(lat, lon, glat, glon), 100.0)
        wlat, wlon = C.gcj02_to_wgs84(glat, glon)
        self.assertAlmostEqual(wlat, lat, places=8)
        self.assertAlmostEqual(wlon, lon, places=8)
        # Outside China identity.
        self.assertEqual(C.wgs84_to_gcj02(40.7128, -74.0060), (40.7128, -74.0060))

    def test_bd09_roundtrip(self):
        lat, lon = 39.9042, 116.4074
        blat, blon = C.wgs84_to_bd09(lat, lon)
        wlat, wlon = C.bd09_to_wgs84(blat, blon)
        self.assertAlmostEqual(wlat, lat, places=7)
        self.assertAlmostEqual(wlon, lon, places=7)

    def test_enu_roundtrip_and_distance(self):
        lat0, lon0 = 31.8206, 117.2272
        e, n, u = C.geodetic_to_enu(lat0 + 0.001, lon0, 0.0, lat0, lon0, 0.0)
        self.assertAlmostEqual(e, 0.0, places=2)
        self.assertGreater(n, 110.0)
        self.assertLess(n, 112.0)
        lat, lon, _ = C.enu_to_geodetic(e, n, u, lat0, lon0, 0.0)
        self.assertAlmostEqual(lat, lat0 + 0.001, places=9)
        self.assertAlmostEqual(lon, lon0, places=9)

    def test_vincenty_vs_haversine(self):
        lat1, lon1 = 31.8206, 117.2272
        lat2, lon2 = 31.9206, 117.2272
        v = C.vincenty_m(lat1, lon1, lat2, lon2)
        h = C.haversine_m(lat1, lon1, lat2, lon2)
        self.assertAlmostEqual(v, 11088.5, delta=5.0)
        self.assertLess(abs(v - h) / v, 0.005)
        self.assertEqual(C.vincenty_m(lat1, lon1, lat1, lon1), 0.0)


if __name__ == "__main__":
    unittest.main()