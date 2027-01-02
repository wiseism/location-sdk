#!/usr/bin/env python3
"""Unit + HTTP tests for the P0 attendance gateway."""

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

from attendance_server import (  # noqa: E402
    AttendanceGateway,
    AttendanceHTTPServer,
    INTEGRITY_DEVELOPER_OPTIONS,
    INTEGRITY_MOCK_LOCATION,
    INTEGRITY_MOCK_TIME,
    INTEGRITY_VPN_OR_PROXY,
    sign_request,
    verify_receipt,
)

SECRET = "test-secret"
NOW = 1_800_000_000.0
OFFICE = {"hefei-hq": {"name": "Hefei HQ", "latitude": 31.8206, "longitude": 117.2272, "radius_m": 50.0}}


def make_payload(
    user_id: str = "U1001",
    office_id: str = "hefei-hq",
    latitude: float = 31.8206,
    longitude: float = 117.2272,
    accuracy_m: float = 5.0,
    timestamp_s: float = NOW,
    nonce: str = "nonce-00000001",
    integrity_flags: int = 0,
    trust: float = 1.0,
    gnss_wifi_imu_consistent: Any = None,
    server_time_verified: Any = None,
    integrity_policy: Any = None,
) -> Dict[str, Any]:
    payload: Dict[str, Any] = {
        "user_id": user_id,
        "office_id": office_id,
        "latitude": latitude,
        "longitude": longitude,
        "accuracy_m": accuracy_m,
        "timestamp_s": timestamp_s,
        "nonce": nonce,
        "integrity_flags": integrity_flags,
        "trust": trust,
    }
    if gnss_wifi_imu_consistent is not None:
        payload["gnss_wifi_imu_consistent"] = gnss_wifi_imu_consistent
    if server_time_verified is not None:
        payload["server_time_verified"] = server_time_verified
    if integrity_policy is not None:
        payload["integrity_policy"] = integrity_policy
    payload["signature"] = sign_request(
        SECRET,
        user_id,
        office_id,
        latitude,
        longitude,
        accuracy_m,
        timestamp_s,
        nonce,
        integrity_flags,
        trust,
        gnss_wifi_imu_consistent,
        server_time_verified,
        integrity_policy,
    )
    return payload


class GatewayTest(unittest.TestCase):
    def setUp(self) -> None:
        self.tmp = tempfile.TemporaryDirectory()
        self.gateway = AttendanceGateway(
            os.path.join(self.tmp.name, "attendance.sqlite3"), SECRET, OFFICE, now_fn=lambda: NOW
        )

    def tearDown(self) -> None:
        self.gateway.close()
        self.tmp.cleanup()

    def test_inside_success_and_record(self) -> None:
        status, body = self.gateway.check_in(make_payload())
        self.assertEqual(status, 200)
        self.assertTrue(body["success"])
        self.assertEqual(body["result"], "SUCCESS")
        self.assertEqual(body["integrity"], "ok")
        records = self.gateway.list_records("U1001")["records"]
        self.assertEqual(len(records), 1)
        self.assertEqual(records[0]["result"], "SUCCESS")

    def test_outside_uses_server_radius(self) -> None:
        # ~111 m north of office -> outside 50 m radius, even if client tries to claim success.
        payload = make_payload(latitude=31.8216, nonce="nonce-outside-1")
        payload["radius_m"] = 500.0  # ignored: server owns x
        status, body = self.gateway.check_in(payload)
        self.assertEqual(status, 200)
        self.assertFalse(body["success"])
        self.assertEqual(body["result"], "OUTSIDE")
        self.assertEqual(body["radius_m"], 50.0)
        self.assertGreater(body["distance_m"], 100.0)

    def test_bad_signature_rejected(self) -> None:
        payload = make_payload()
        payload["signature"] = "0" * 64
        status, body = self.gateway.check_in(payload)
        self.assertEqual(status, 401)
        self.assertEqual(body["error"], "invalid_signature")
        self.assertEqual(self.gateway.list_records("U1001")["records"], [])

    def test_replay_nonce_rejected(self) -> None:
        payload = make_payload(nonce="nonce-replay-01")
        status, _ = self.gateway.check_in(payload)
        self.assertEqual(status, 200)
        payload2 = make_payload(nonce="nonce-replay-01")
        status2, body2 = self.gateway.check_in(payload2)
        self.assertEqual(status2, 409)
        self.assertEqual(body2["error"], "replay_nonce")

    def test_stale_timestamp_rejected(self) -> None:
        payload = make_payload(timestamp_s=NOW - 3600.0, nonce="nonce-stale-01")
        status, body = self.gateway.check_in(payload)
        self.assertEqual(status, 400)
        self.assertEqual(body["error"], "stale_timestamp")

    def test_mock_location_rejected_and_audited(self) -> None:
        payload = make_payload(integrity_flags=INTEGRITY_MOCK_LOCATION, nonce="nonce-mock-01")
        status, body = self.gateway.check_in(payload)
        self.assertEqual(status, 403)
        self.assertEqual(body["error"], "integrity_violation")
        self.assertEqual(body["reason"], "mock_location")
        records = self.gateway.list_records("U1001")["records"]
        self.assertEqual(records[0]["result"], "REJECTED_INTEGRITY")
        self.assertEqual(records[0]["integrity"], "mock_location")

    def test_developer_options_audited_not_blocked(self) -> None:
        payload = make_payload(
            integrity_flags=INTEGRITY_DEVELOPER_OPTIONS, nonce="nonce-dev-01"
        )
        status, body = self.gateway.check_in(payload)
        self.assertEqual(status, 200)
        self.assertTrue(body["success"])
        self.assertEqual(body["integrity"], "developer_options")

    def test_low_trust_rejected(self) -> None:
        payload = make_payload(trust=0.2, nonce="nonce-trust-01")
        status, body = self.gateway.check_in(payload)
        self.assertEqual(status, 422)
        self.assertEqual(body["result"], "REJECTED_INTEGRITY")
        self.assertEqual(body["reason"], "untrusted_source")

    def test_invalid_accuracy_rejected(self) -> None:
        payload = make_payload(accuracy_m=150.0, nonce="nonce-acc-01")
        status, body = self.gateway.check_in(payload)
        self.assertEqual(status, 422)
        self.assertEqual(body["result"], "INVALID_MEASUREMENT")
        self.assertEqual(body["reason"], "invalid_accuracy")

    def test_vpn_and_mock_time_audited_by_default(self) -> None:
        payload = make_payload(integrity_flags=INTEGRITY_VPN_OR_PROXY, nonce="nonce-vpn-001")
        status, body = self.gateway.check_in(payload)
        self.assertEqual(status, 200)
        self.assertTrue(body["success"])
        self.assertEqual(body["integrity"], "vpn_or_proxy")
        self.assertAlmostEqual(body["integrity_risk_score"], 0.2, places=6)
        payload = make_payload(integrity_flags=INTEGRITY_MOCK_TIME, nonce="nonce-time-01")
        status, body = self.gateway.check_in(payload)
        self.assertEqual(status, 200)
        self.assertEqual(body["integrity"], "mock_time")

    def test_strict_policy_blocks_audit_only_flags(self) -> None:
        payload = make_payload(
            integrity_flags=INTEGRITY_DEVELOPER_OPTIONS,
            nonce="nonce-strict-1",
            integrity_policy="strict",
        )
        status, body = self.gateway.check_in(payload)
        self.assertEqual(status, 403)
        self.assertEqual(body["error"], "integrity_violation")
        self.assertEqual(body["reason"], "developer_options")
        self.assertAlmostEqual(body["integrity_risk_score"], 0.2, places=6)

    def test_inconsistent_sources_rejected(self) -> None:
        payload = make_payload(
            gnss_wifi_imu_consistent=False, nonce="nonce-inconsistent-1"
        )
        status, body = self.gateway.check_in(payload)
        self.assertEqual(status, 403)
        self.assertEqual(body["result"], "REJECTED_INTEGRITY")
        self.assertEqual(body["reason"], "inconsistent_sources")
        self.assertAlmostEqual(body["integrity_risk_score"], 0.4, places=6)

    def test_strict_policy_requires_server_time(self) -> None:
        payload = make_payload(
            server_time_verified=False, nonce="nonce-servertime-1", integrity_policy="strict"
        )
        status, body = self.gateway.check_in(payload)
        self.assertEqual(status, 403)
        self.assertEqual(body["reason"], "unverified_server_time")
        # Default policy accepts unverified client time but audits it.
        payload = make_payload(server_time_verified=False, nonce="nonce-servertime-2")
        status, body = self.gateway.check_in(payload)
        self.assertEqual(status, 200)
        self.assertTrue(body["success"])
        self.assertAlmostEqual(body["integrity_risk_score"], 0.2, places=6)

    def test_receipt_signature_verifies(self) -> None:
        status, body = self.gateway.check_in(make_payload(nonce="nonce-receipt-1"))
        self.assertEqual(status, 200)
        self.assertTrue(verify_receipt(SECRET, body["receipt_payload"], body["receipt"]))
        fields = dict(body["receipt_payload"])
        fields["result"] = "OUTSIDE"
        self.assertFalse(verify_receipt(SECRET, fields, body["receipt"]))
        records = self.gateway.list_records("U1001")["records"]
        self.assertEqual(records[0]["receipt"], body["receipt"])
        self.assertAlmostEqual(records[0]["integrity_risk_score"], 0.0, places=6)

    def test_rate_limit(self) -> None:
        for i in range(5):
            status, _ = self.gateway.check_in(make_payload(nonce=f"nonce-rate-{i:04d}"))
            self.assertEqual(status, 200)
        status, body = self.gateway.check_in(make_payload(nonce="nonce-rate-9999"))
        self.assertEqual(status, 429)
        self.assertEqual(body["error"], "rate_limited")


class HTTPTest(unittest.TestCase):
    def setUp(self) -> None:
        self.tmp = tempfile.TemporaryDirectory()
        self.gateway = AttendanceGateway(
            os.path.join(self.tmp.name, "attendance.sqlite3"), SECRET, OFFICE, now_fn=lambda: NOW
        )
        self.server = AttendanceHTTPServer(("127.0.0.1", 0), self.gateway)
        self.port = self.server.server_address[1]
        self.thread = threading.Thread(target=self.server.serve_forever, daemon=True)
        self.thread.start()

    def tearDown(self) -> None:
        self.server.shutdown()
        self.server.server_close()
        self.thread.join(timeout=3)
        self.gateway.close()
        self.tmp.cleanup()

    def _post(self, payload: Dict[str, Any]) -> Tuple[int, Dict[str, Any]]:
        data = json.dumps(payload).encode("utf-8")
        req = urllib.request.Request(
            f"http://127.0.0.1:{self.port}/v1/attendance/check-in",
            data=data,
            headers={"Content-Type": "application/json"},
            method="POST",
        )
        try:
            with urllib.request.urlopen(req, timeout=3) as resp:
                return resp.status, json.loads(resp.read().decode("utf-8"))
        except urllib.error.HTTPError as exc:
            return exc.code, json.loads(exc.read().decode("utf-8"))

    def test_http_roundtrip(self) -> None:
        status, body = self._post(make_payload(nonce="nonce-http-0001"))
        self.assertEqual(status, 200)
        self.assertEqual(body["result"], "SUCCESS")
        with urllib.request.urlopen(f"http://127.0.0.1:{self.port}/healthz", timeout=3) as resp:
            self.assertEqual(json.loads(resp.read().decode("utf-8"))["ok"], True)
        with urllib.request.urlopen(
            f"http://127.0.0.1:{self.port}/v1/attendance/records?user_id=U1001", timeout=3
        ) as resp:
            records = json.loads(resp.read().decode("utf-8"))["records"]
            self.assertEqual(len(records), 1)

    def test_trusted_server_time_ticket(self) -> None:
        with urllib.request.urlopen(f"http://127.0.0.1:{self.port}/v1/time", timeout=3) as resp:
            body = json.loads(resp.read().decode("utf-8"))
        self.assertEqual(body["ok"], True)
        self.assertEqual(body["server_time_s"], NOW)
        self.assertTrue(
            verify_receipt(SECRET, body["receipt_payload"], body["signature"])
        )
        self.assertFalse(
            verify_receipt(SECRET, {"server_time_s": NOW + 1.0}, body["signature"])
        )


if __name__ == "__main__":
    unittest.main()
