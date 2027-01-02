#!/usr/bin/env python3
"""Unit + HTTP tests for the reference cloud location service."""

from __future__ import annotations

import json
import os
import sys
import tempfile
import threading
import unittest
import urllib.error
import urllib.request
from typing import Any, Dict, Tuple

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from cloud_location_service import (  # noqa: E402
    CloudLocationError,
    CloudLocationHTTPServer,
    CloudLocationService,
    haversine_m,
    sign_payload,
    verify_payload,
)

SECRET = "cloud-test-secret"
NOW = 1_900_000_000.0
LAT = 31.8206
LON = 117.2272


class CloudServiceTest(unittest.TestCase):
    def setUp(self) -> None:
        self.tmp = tempfile.TemporaryDirectory()
        self.service = CloudLocationService(
            os.path.join(self.tmp.name, "cloud.sqlite3"), SECRET, now_fn=lambda: NOW
        )
        self.service.register_fence(
            "hq-circle",
            "Hefei HQ",
            "circle",
            {"latitude": LAT, "longitude": LON, "radius_m": 50.0},
        )
        self.service.register_fence(
            "hq-polygon",
            "Hefei HQ Polygon",
            "polygon",
            {
                "points": [
                    [LAT - 0.0005, LON - 0.0005],
                    [LAT - 0.0005, LON + 0.0005],
                    [LAT + 0.0005, LON + 0.0005],
                    [LAT + 0.0005, LON - 0.0005],
                ]
            },
        )
        self.service.register_place("hq-office", "Hefei HQ Office", "hq-circle", 30.0)

    def tearDown(self) -> None:
        self.service.close()
        self.tmp.cleanup()

    def test_circle_and_polygon_geofence_evaluation_and_signature(self) -> None:
        circle = self.service.evaluate_geofence("hq-circle", LAT, LON, timestamp_s=NOW, accuracy_m=5.0)
        self.assertTrue(circle["inside"])
        self.assertEqual(circle["reason"], "within_fence")
        self.assertEqual(circle["issued_at_s"], NOW)
        self.assertTrue(verify_payload(SECRET, circle, circle["signature"]))
        tampered = dict(circle)
        tampered["inside"] = False
        self.assertFalse(verify_payload(SECRET, tampered, circle["signature"]))

        outside = self.service.evaluate_geofence(
            "hq-circle", LAT + 0.001, LON, timestamp_s=NOW + 1, accuracy_m=5.0
        )
        self.assertFalse(outside["inside"])
        self.assertEqual(outside["reason"], "outside_fence")
        self.assertGreater(outside["distance_m"], 100.0)

        polygon = self.service.evaluate_geofence("hq-polygon", LAT, LON, accuracy_m=3.0)
        self.assertTrue(polygon["inside"])
        self.assertEqual(polygon["kind"], "polygon")
        self.assertGreater(polygon["distance_m"], 0.0)
        polygon_out = self.service.evaluate_geofence("hq-polygon", LAT + 0.002, LON, accuracy_m=3.0)
        self.assertFalse(polygon_out["inside"])
        self.assertLess(polygon_out["signed_distance_m"], 0.0)

    def test_geofence_validation_errors(self) -> None:
        with self.assertRaises(CloudLocationError) as ctx:
            self.service.evaluate_geofence("missing", LAT, LON)
        self.assertEqual(ctx.exception.status_code, 404)
        with self.assertRaises(CloudLocationError) as ctx:
            self.service.evaluate_geofence("hq-circle", 91.0, LON)
        self.assertEqual(ctx.exception.status_code, 400)
        with self.assertRaises(CloudLocationError) as ctx:
            self.service.register_fence("bad", "Bad", "polygon", {"points": [[0, 0], [1, 1]]})
        self.assertEqual(ctx.exception.status_code, 400)
        with self.assertRaises(CloudLocationError) as ctx:
            self.service.register_fence("bad", "Bad", "circle", {"latitude": LAT, "longitude": LON, "radius_m": -1})
        self.assertEqual(ctx.exception.status_code, 400)
        with self.assertRaises(CloudLocationError) as ctx:
            self.service.register_place("p", "P", "unknown-fence")
        self.assertEqual(ctx.exception.status_code, 404)

    def test_place_visit_state_machine_and_confirmation(self) -> None:
        entered = self.service.observe_place("U1", "hq-office", LAT, LON, timestamp_s=NOW, accuracy_m=5.0)
        self.assertEqual(entered["event"], "ENTERED")
        self.assertTrue(entered["inside"])
        self.assertFalse(entered["confirmed"])
        self.assertEqual(entered["dwell_s"], 0.0)

        dwelling = self.service.observe_place(
            "U1", "hq-office", LAT, LON, timestamp_s=NOW + 10.0, accuracy_m=5.0
        )
        self.assertEqual(dwelling["event"], "DWELLING")
        self.assertAlmostEqual(dwelling["dwell_s"], 10.0, places=3)
        self.assertFalse(dwelling["confirmed"])

        confirmed = self.service.observe_place(
            "U1", "hq-office", LAT, LON, timestamp_s=NOW + 35.0, accuracy_m=5.0
        )
        self.assertEqual(confirmed["event"], "VISIT_CONFIRMED")
        self.assertTrue(confirmed["confirmed"])
        self.assertAlmostEqual(confirmed["dwell_s"], 35.0, places=3)
        self.assertTrue(verify_payload(SECRET, confirmed, confirmed["signature"]))

        still = self.service.observe_place(
            "U1", "hq-office", LAT, LON, timestamp_s=NOW + 40.0, accuracy_m=5.0
        )
        self.assertEqual(still["event"], "DWELLING")
        self.assertTrue(still["confirmed"])

        exited = self.service.observe_place(
            "U1", "hq-office", LAT + 0.002, LON, timestamp_s=NOW + 50.0, accuracy_m=5.0
        )
        self.assertEqual(exited["event"], "EXITED")
        self.assertFalse(exited["inside"])
        self.assertFalse(exited["confirmed"])
        self.assertAlmostEqual(exited["dwell_s"], 50.0, places=3)

        outside = self.service.observe_place(
            "U1", "hq-office", LAT + 0.002, LON, timestamp_s=NOW + 60.0, accuracy_m=5.0
        )
        self.assertEqual(outside["event"], "OUTSIDE")

        events = self.service.list_events("U1")["events"]
        self.assertEqual(
            [item["event"] for item in reversed(events)],
            ["ENTERED", "DWELLING", "VISIT_CONFIRMED", "DWELLING", "EXITED", "OUTSIDE"],
        )
        self.assertTrue(verify_payload(SECRET, events[0]["payload"], events[0]["signature"]))

    def test_place_errors(self) -> None:
        with self.assertRaises(CloudLocationError) as ctx:
            self.service.observe_place("U1", "unknown-place", LAT, LON)
        self.assertEqual(ctx.exception.status_code, 404)
        with self.assertRaises(CloudLocationError) as ctx:
            self.service.observe_place("", "hq-office", LAT, LON)
        self.assertEqual(ctx.exception.status_code, 400)
        with self.assertRaises(CloudLocationError) as ctx:
            self.service.observe_place("U1", "hq-office", LAT, LON, integrity="bogus")
        self.assertEqual(ctx.exception.status_code, 400)

    def test_trip_eta_estimation_and_signature(self) -> None:
        destination_lat = LAT + 0.001  # ~111.2 m north
        result = self.service.estimate_trip(
            LAT, LON, destination_lat, LON, speed_mps=10.0, depart_at_s=NOW
        )
        expected_distance = haversine_m(LAT, LON, destination_lat, LON)
        self.assertAlmostEqual(result["distance_m"], round(expected_distance, 3), places=3)
        self.assertAlmostEqual(result["duration_s"], round(expected_distance / 10.0, 3), places=3)
        self.assertAlmostEqual(result["eta_timestamp_s"], NOW + expected_distance / 10.0, places=2)
        self.assertEqual(result["method"], "haversine")
        self.assertTrue(verify_payload(SECRET, result, result["signature"]))

        with self.assertRaises(CloudLocationError):
            self.service.estimate_trip(LAT, LON, LAT, LON, speed_mps=0.0)
        default_speed = self.service.estimate_trip(LAT, LON, destination_lat, LON)
        self.assertEqual(default_speed["speed_mps"], 12.0)

    def test_audit_log_tracks_endpoints(self) -> None:
        self.service.evaluate_geofence("hq-circle", LAT, LON)
        self.service.observe_place("U1", "hq-office", LAT, LON, timestamp_s=NOW)
        self.service.estimate_trip(LAT, LON, LAT + 0.001, LON)
        audit = self.service.list_audit()["audit"]
        endpoints = {item["endpoint"] for item in audit}
        self.assertEqual(
            endpoints, {"geofence.evaluate", "places.observe", "trips.eta"}
        )
        for item in audit:
            self.assertTrue(verify_payload(SECRET, item["response"], item["signature"]))
            self.assertTrue(sign_payload(SECRET, item["response"]) == item["signature"])


class CloudHTTPTest(unittest.TestCase):
    def setUp(self) -> None:
        self.tmp = tempfile.TemporaryDirectory()
        self.service = CloudLocationService(
            os.path.join(self.tmp.name, "cloud.sqlite3"), SECRET, now_fn=lambda: NOW
        )
        self.service.register_fence(
            "hq-circle", "Hefei HQ", "circle", {"latitude": LAT, "longitude": LON, "radius_m": 50.0}
        )
        self.service.register_place("hq-office", "Hefei HQ Office", "hq-circle", 30.0)
        self.server = CloudLocationHTTPServer(("127.0.0.1", 0), self.service)
        self.port = self.server.server_address[1]
        self.thread = threading.Thread(target=self.server.serve_forever, daemon=True)
        self.thread.start()

    def tearDown(self) -> None:
        self.server.shutdown()
        self.server.server_close()
        self.thread.join(timeout=3)
        self.service.close()
        self.tmp.cleanup()

    def _request(
        self, method: str, path: str, payload: Dict[str, Any] | None = None
    ) -> Tuple[int, Dict[str, Any]]:
        data = None if payload is None else json.dumps(payload).encode("utf-8")
        req = urllib.request.Request(
            f"http://127.0.0.1:{self.port}{path}",
            data=data,
            headers={"Content-Type": "application/json"},
            method=method,
        )
        try:
            with urllib.request.urlopen(req, timeout=3) as resp:
                return resp.status, json.loads(resp.read().decode("utf-8"))
        except urllib.error.HTTPError as exc:
            return exc.code, json.loads(exc.read().decode("utf-8"))

    def test_http_roundtrip_all_endpoints(self) -> None:
        status, body = self._request(
            "POST",
            "/v1/cloud/geofence/evaluate",
            {"fence_id": "hq-circle", "latitude": LAT, "longitude": LON, "accuracy_m": 5.0},
        )
        self.assertEqual(status, 200)
        self.assertTrue(body["inside"])
        self.assertTrue(verify_payload(SECRET, body, body["signature"]))

        status, body = self._request(
            "POST",
            "/v1/cloud/places/observe",
            {"user_id": "U1", "place_id": "hq-office", "latitude": LAT, "longitude": LON},
        )
        self.assertEqual(status, 200)
        self.assertEqual(body["event"], "ENTERED")

        status, body = self._request(
            "POST",
            "/v1/cloud/trips/eta",
            {
                "origin": {"latitude": LAT, "longitude": LON},
                "destination": {"latitude": LAT + 0.001, "longitude": LON},
            },
        )
        self.assertEqual(status, 200)
        self.assertGreater(body["duration_s"], 0.0)

        with urllib.request.urlopen(
            f"http://127.0.0.1:{self.port}/healthz", timeout=3
        ) as resp:
            self.assertTrue(json.loads(resp.read().decode("utf-8"))["ok"])
        with urllib.request.urlopen(
            f"http://127.0.0.1:{self.port}/v1/cloud/events?user_id=U1", timeout=3
        ) as resp:
            events = json.loads(resp.read().decode("utf-8"))["events"]
            self.assertEqual(len(events), 1)
        with urllib.request.urlopen(
            f"http://127.0.0.1:{self.port}/v1/cloud/audit?limit=10", timeout=3
        ) as resp:
            audit = json.loads(resp.read().decode("utf-8"))["audit"]
            self.assertGreaterEqual(len(audit), 3)

        status, body = self._request(
            "POST",
            "/v1/cloud/geofence/evaluate",
            {"fence_id": "missing", "latitude": LAT, "longitude": LON},
        )
        self.assertEqual(status, 404)
        self.assertEqual(body["error"], "unknown_fence")
        status, body = self._request("POST", "/v1/cloud/geofence/evaluate", {"fence_id": "hq-circle"})
        self.assertEqual(status, 400)
        self.assertEqual(body["error"], "invalid_coordinates")


if __name__ == "__main__":
    unittest.main()
