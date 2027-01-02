#!/usr/bin/env python3
"""Reference P0 attendance gateway with server-side enforcement.

Why this exists: the device-side LocationSDK decides locally for UX, but a real
attendance product must never trust a client-reported distance. This gateway:

  * owns office coordinates and radius x (never trusts client radius),
  * verifies HMAC-SHA256 request signatures,
  * rejects replayed nonces and stale timestamps,
  * rate-limits attempts per user,
  * rejects virtual-location / rooted / emulator environment flags,
  * re-validates accuracy and recomputes distance/geofence server-side,
  * stores structured audit rows in SQLite.

Only Python standard library is required. Contract and curl example are in
server/README.md; tests live in server/test_attendance_server.py.
"""

from __future__ import annotations

import argparse
import hashlib
import hmac
import json
import math
import os
import sqlite3
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from typing import Any, Dict, Optional, Tuple
from urllib.parse import parse_qs, urlparse

# Mirror location_sdk::AttendanceIntegrityFlag / Android IntegrityChecker.
INTEGRITY_MOCK_LOCATION = 1 << 0
INTEGRITY_DEVELOPER_OPTIONS = 1 << 1
INTEGRITY_USB_DEBUGGING = 1 << 2
INTEGRITY_EMULATOR = 1 << 3
INTEGRITY_ROOTED_OR_JAILBROKEN = 1 << 4
INTEGRITY_VIRTUAL_LOCATION_APP = 1 << 5
INTEGRITY_VPN_OR_PROXY = 1 << 6
INTEGRITY_MOCK_TIME = 1 << 7
ALL_INTEGRITY_FLAGS = (1 << 8) - 1
BLOCKING_INTEGRITY_FLAGS = (
    INTEGRITY_MOCK_LOCATION
    | INTEGRITY_VIRTUAL_LOCATION_APP
    | INTEGRITY_ROOTED_OR_JAILBROKEN
    | INTEGRITY_EMULATOR
)

DEFAULT_OFFICES: Dict[str, Dict[str, Any]] = {
    "hefei-hq": {
        "name": "Hefei HQ",
        "latitude": 31.8206,
        "longitude": 117.2272,
        "radius_m": 50.0,
    }
}


def integrity_name(flags: int) -> str:
    if flags & INTEGRITY_MOCK_LOCATION:
        return "mock_location"
    if flags & INTEGRITY_VIRTUAL_LOCATION_APP:
        return "virtual_location_app"
    if flags & INTEGRITY_ROOTED_OR_JAILBROKEN:
        return "rooted_or_jailbroken"
    if flags & INTEGRITY_EMULATOR:
        return "emulator"
    if flags & INTEGRITY_DEVELOPER_OPTIONS:
        return "developer_options"
    if flags & INTEGRITY_USB_DEBUGGING:
        return "usb_debugging"
    if flags & INTEGRITY_VPN_OR_PROXY:
        return "vpn_or_proxy"
    if flags & INTEGRITY_MOCK_TIME:
        return "mock_time"
    if flags:
        return "unknown_integrity_flag"
    return "ok"


def integrity_risk_score(
    integrity_flags: int, trust: float, gnss_wifi_imu_consistent: bool, server_time_verified: bool
) -> float:
    """Heuristic risk in [0, 1], mirrors location_sdk::RuleBasedIntegrity."""
    score = 0.2 * bin(int(integrity_flags) & ALL_INTEGRITY_FLAGS).count("1")
    if not gnss_wifi_imu_consistent:
        score += 0.4
    if trust < 0.5:
        score += 0.3
    if not server_time_verified:
        score += 0.2
    return max(0.0, min(1.0, score))


def sign_receipt(secret: str, fields: Dict[str, Any]) -> str:
    """HMAC-SHA256 over a canonical JSON encoding of a server receipt."""
    canonical = json.dumps(fields, sort_keys=True, separators=(",", ":"), ensure_ascii=True)
    return hmac.new(secret.encode("utf-8"), canonical.encode("utf-8"), hashlib.sha256).hexdigest()


def verify_receipt(secret: str, fields: Dict[str, Any], signature: str) -> bool:
    expected = sign_receipt(secret, fields)
    return hmac.compare_digest(expected, str(signature).lower())


def canonical_signature_payload(
    user_id: str,
    office_id: str,
    latitude: float,
    longitude: float,
    accuracy_m: float,
    timestamp_s: float,
    nonce: str,
    integrity_flags: int,
    trust: float,
    gnss_wifi_imu_consistent: Optional[bool] = None,
    server_time_verified: Optional[bool] = None,
    integrity_policy: Optional[str] = None,
) -> str:
    """Canonical request string signed by clients with HMAC-SHA256.

    Base format:
      user_id|office_id|lat:.6f|lon:.6f|acc:.1f|ts:.3f|nonce|flags|trust:.2f
    Optional evidence fields are appended only when the client sends them so
    older clients remain compatible:
      |c{0|1} (multi-source consistency), |t{0|1} (server time verified),
      |p{policy} (default|strict)
    """
    parts = [
        user_id,
        office_id,
        f"{latitude:.6f}",
        f"{longitude:.6f}",
        f"{accuracy_m:.1f}",
        f"{timestamp_s:.3f}",
        nonce,
        str(int(integrity_flags)),
        f"{trust:.2f}",
    ]
    if gnss_wifi_imu_consistent is not None:
        parts.append(f"c{1 if gnss_wifi_imu_consistent else 0}")
    if server_time_verified is not None:
        parts.append(f"t{1 if server_time_verified else 0}")
    if integrity_policy is not None:
        parts.append(f"p{integrity_policy}")
    return "|".join(parts)


def sign_request(
    secret: str,
    user_id: str,
    office_id: str,
    latitude: float,
    longitude: float,
    accuracy_m: float,
    timestamp_s: float,
    nonce: str,
    integrity_flags: int = 0,
    trust: float = 1.0,
    gnss_wifi_imu_consistent: Optional[bool] = None,
    server_time_verified: Optional[bool] = None,
    integrity_policy: Optional[str] = None,
) -> str:
    payload = canonical_signature_payload(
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
    return hmac.new(secret.encode("utf-8"), payload.encode("utf-8"), hashlib.sha256).hexdigest()


def haversine_m(lat1: float, lon1: float, lat2: float, lon2: float) -> float:
    radius = 6371008.8
    phi1 = math.radians(lat1)
    phi2 = math.radians(lat2)
    d_phi = math.radians(lat2 - lat1)
    d_lambda = math.radians(lon2 - lon1)
    a = math.sin(d_phi / 2) ** 2 + math.cos(phi1) * math.cos(phi2) * math.sin(d_lambda / 2) ** 2
    return 2 * radius * math.atan2(math.sqrt(a), math.sqrt(max(0.0, 1.0 - a)))


def _is_number(value: Any) -> bool:
    return isinstance(value, (int, float)) and not isinstance(value, bool) and math.isfinite(float(value))


class AttendanceGateway:
    """Pure validation + persistence logic, independent from HTTP."""

    def __init__(
        self,
        db_path: str,
        secret: str,
        offices: Optional[Dict[str, Dict[str, Any]]] = None,
        now_fn=time.time,
        timestamp_window_s: float = 120.0,
        rate_limit_count: int = 5,
        rate_limit_window_s: float = 60.0,
        max_accuracy_m: float = 100.0,
    ) -> None:
        self.db_path = db_path
        self.secret = secret
        self.offices = offices if offices is not None else dict(DEFAULT_OFFICES)
        self.now_fn = now_fn
        self.timestamp_window_s = timestamp_window_s
        self.rate_limit_count = rate_limit_count
        self.rate_limit_window_s = rate_limit_window_s
        self.max_accuracy_m = max_accuracy_m
        self._lock = threading.Lock()
        self._conn = sqlite3.connect(db_path, check_same_thread=False)
        self._conn.row_factory = sqlite3.Row
        self._init_db()

    def _init_db(self) -> None:
        with self._conn:
            self._conn.execute(
                """
                CREATE TABLE IF NOT EXISTS nonces (
                    nonce TEXT PRIMARY KEY,
                    seen_at REAL NOT NULL
                )
                """
            )
            self._conn.execute(
                """
                CREATE TABLE IF NOT EXISTS attendance_records (
                    id INTEGER PRIMARY KEY AUTOINCREMENT,
                    created_at REAL NOT NULL,
                    user_id TEXT NOT NULL,
                    office_id TEXT NOT NULL,
                    office_name TEXT NOT NULL,
                    latitude REAL NOT NULL,
                    longitude REAL NOT NULL,
                    accuracy_m REAL NOT NULL,
                    distance_m REAL NOT NULL,
                    radius_m REAL NOT NULL,
                    result TEXT NOT NULL,
                    reason TEXT NOT NULL,
                    integrity TEXT NOT NULL,
                    integrity_flags INTEGER NOT NULL,
                    timestamp_s REAL NOT NULL,
                    nonce TEXT NOT NULL,
                    integrity_risk_score REAL NOT NULL DEFAULT 0,
                    receipt TEXT NOT NULL DEFAULT ''
                )
                """
            )
            columns = {
                row["name"] for row in self._conn.execute("PRAGMA table_info(attendance_records)").fetchall()
            }
            if "integrity_risk_score" not in columns:
                self._conn.execute(
                    "ALTER TABLE attendance_records ADD COLUMN integrity_risk_score REAL NOT NULL DEFAULT 0"
                )
            if "receipt" not in columns:
                self._conn.execute(
                    "ALTER TABLE attendance_records ADD COLUMN receipt TEXT NOT NULL DEFAULT ''"
                )
            self._conn.execute(
                "CREATE INDEX IF NOT EXISTS idx_attendance_user_created "
                "ON attendance_records(user_id, created_at)"
            )

    def close(self) -> None:
        with self._lock:
            self._conn.close()

    def _insert_record(
        self,
        now: float,
        user_id: str,
        office_id: str,
        office: Dict[str, Any],
        latitude: float,
        longitude: float,
        accuracy_m: float,
        distance: float,
        radius: float,
        status: str,
        reason: str,
        integrity: str,
        integrity_flags: int,
        timestamp_s: float,
        nonce: str,
        risk_score: float,
        receipt: str,
    ) -> None:
        self._conn.execute(
            "INSERT INTO attendance_records(created_at,user_id,office_id,office_name,latitude,"
            "longitude,accuracy_m,distance_m,radius_m,result,reason,integrity,integrity_flags,"
            "timestamp_s,nonce,integrity_risk_score,receipt) VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)",
            (
                now,
                user_id,
                office_id,
                str(office.get("name", office_id)),
                latitude,
                longitude,
                accuracy_m,
                distance,
                radius,
                status,
                reason,
                integrity,
                integrity_flags,
                timestamp_s,
                nonce,
                risk_score,
                receipt,
            ),
        )

    def _error(self, status_code: int, error: str, reason: str = "") -> Tuple[int, Dict[str, Any]]:
        body: Dict[str, Any] = {"ok": False, "error": error}
        if reason:
            body["reason"] = reason
        return status_code, body

    def check_in(self, payload: Dict[str, Any]) -> Tuple[int, Dict[str, Any]]:
        if not isinstance(payload, dict):
            return self._error(400, "invalid_json")
        required = [
            "user_id",
            "office_id",
            "latitude",
            "longitude",
            "accuracy_m",
            "timestamp_s",
            "nonce",
            "integrity_flags",
            "trust",
            "signature",
        ]
        missing = [key for key in required if key not in payload]
        if missing:
            return self._error(400, "missing_fields", ",".join(missing))

        user_id = payload.get("user_id")
        office_id = payload.get("office_id")
        nonce = payload.get("nonce")
        signature = payload.get("signature")
        if not isinstance(user_id, str) or not user_id.strip():
            return self._error(400, "invalid_user_id")
        if not isinstance(office_id, str) or not office_id:
            return self._error(400, "invalid_office_id")
        if not isinstance(nonce, str) or len(nonce) < 8 or len(nonce) > 128:
            return self._error(400, "invalid_nonce")
        if not isinstance(signature, str) or len(signature) != 64:
            return self._error(401, "invalid_signature")
        for key in ("latitude", "longitude", "accuracy_m", "timestamp_s", "trust"):
            if not _is_number(payload.get(key)):
                return self._error(400, "invalid_number", key)
        integrity_flags = payload.get("integrity_flags")
        if not isinstance(integrity_flags, int) or isinstance(integrity_flags, bool) or integrity_flags < 0:
            return self._error(400, "invalid_integrity_flags")
        gnss_consistent_present = "gnss_wifi_imu_consistent" in payload
        server_time_present = "server_time_verified" in payload
        policy_present = "integrity_policy" in payload
        gnss_wifi_imu_consistent = True
        server_time_verified = True
        integrity_policy = "default"
        if gnss_consistent_present:
            value = payload["gnss_wifi_imu_consistent"]
            if not isinstance(value, bool):
                return self._error(400, "invalid_boolean", "gnss_wifi_imu_consistent")
            gnss_wifi_imu_consistent = value
        if server_time_present:
            value = payload["server_time_verified"]
            if not isinstance(value, bool):
                return self._error(400, "invalid_boolean", "server_time_verified")
            server_time_verified = value
        if policy_present:
            value = payload["integrity_policy"]
            if value not in ("default", "strict"):
                return self._error(400, "invalid_integrity_policy")
            integrity_policy = value

        latitude = float(payload["latitude"])
        longitude = float(payload["longitude"])
        accuracy_m = float(payload["accuracy_m"])
        timestamp_s = float(payload["timestamp_s"])
        trust = float(payload["trust"])
        if not (-90.0 <= latitude <= 90.0 and -180.0 <= longitude <= 180.0):
            return self._error(400, "invalid_coordinates")

        expected = sign_request(
            self.secret,
            user_id.strip(),
            office_id,
            latitude,
            longitude,
            accuracy_m,
            timestamp_s,
            nonce,
            integrity_flags,
            trust,
            gnss_wifi_imu_consistent if gnss_consistent_present else None,
            server_time_verified if server_time_present else None,
            integrity_policy if policy_present else None,
        )
        if not hmac.compare_digest(expected, signature.lower()):
            return self._error(401, "invalid_signature")

        now = float(self.now_fn())
        if abs(now - timestamp_s) > self.timestamp_window_s:
            return self._error(400, "stale_timestamp", f"window={self.timestamp_window_s:.0f}s")

        office = self.offices.get(office_id)
        if office is None:
            return self._error(404, "unknown_office", office_id)

        with self._lock:
            try:
                self._conn.execute("BEGIN IMMEDIATE")
                recent = self._conn.execute(
                    "SELECT COUNT(*) AS n FROM attendance_records "
                    "WHERE user_id = ? AND created_at >= ?",
                    (user_id.strip(), now - self.rate_limit_window_s),
                ).fetchone()["n"]
                if recent >= self.rate_limit_count:
                    self._conn.execute("ROLLBACK")
                    return self._error(429, "rate_limited")

                integrity = integrity_name(integrity_flags)
                distance = haversine_m(latitude, longitude, float(office["latitude"]), float(office["longitude"]))
                radius = float(office["radius_m"])
                risk_score = round(
                    integrity_risk_score(
                        integrity_flags, trust, gnss_wifi_imu_consistent, server_time_verified
                    ),
                    3,
                )
                blocking_flags = (
                    ALL_INTEGRITY_FLAGS if integrity_policy == "strict" else BLOCKING_INTEGRITY_FLAGS
                )
                http_status = 200
                early_integrity_reject = False
                if integrity_flags & blocking_flags:
                    status, reason, success = "REJECTED_INTEGRITY", integrity, False
                    http_status = 403
                    early_integrity_reject = True
                elif not gnss_wifi_imu_consistent:
                    status, reason, success = "REJECTED_INTEGRITY", "inconsistent_sources", False
                    integrity = "inconsistent_sources" if integrity == "ok" else integrity
                    http_status = 403
                    early_integrity_reject = True
                elif integrity_policy == "strict" and not server_time_verified:
                    status, reason, success = "REJECTED_INTEGRITY", "unverified_server_time", False
                    integrity = "unverified_server_time" if integrity == "ok" else integrity
                    http_status = 403
                    early_integrity_reject = True
                elif trust < 0.5:
                    integrity = "untrusted_source"
                    status, reason, success = "REJECTED_INTEGRITY", "untrusted_source", False
                    http_status = 422
                elif accuracy_m <= 0.0 or accuracy_m > self.max_accuracy_m:
                    status, reason, success = "INVALID_MEASUREMENT", "invalid_accuracy", False
                    http_status = 422
                elif distance <= radius:
                    status, reason, success = "SUCCESS", "within_radius", True
                else:
                    status, reason, success = "OUTSIDE", "outside_radius", False

                receipt_fields = {
                    "user_id": user_id.strip(),
                    "office_id": office_id,
                    "latitude": latitude,
                    "longitude": longitude,
                    "accuracy_m": accuracy_m,
                    "timestamp_s": timestamp_s,
                    "nonce": nonce,
                    "integrity_flags": integrity_flags,
                    "trust": trust,
                    "gnss_wifi_imu_consistent": gnss_wifi_imu_consistent,
                    "server_time_verified": server_time_verified,
                    "integrity_policy": integrity_policy,
                    "result": status,
                    "reason": reason,
                    "success": success,
                    "distance_m": round(distance, 3),
                    "radius_m": radius,
                    "integrity": integrity,
                    "integrity_risk_score": risk_score,
                    "server_time_s": now,
                }
                receipt = sign_receipt(self.secret, receipt_fields)

                self._insert_record(
                    now,
                    user_id.strip(),
                    office_id,
                    office,
                    latitude,
                    longitude,
                    accuracy_m,
                    distance,
                    radius,
                    status,
                    reason,
                    integrity,
                    integrity_flags,
                    timestamp_s,
                    nonce,
                    risk_score,
                    receipt,
                )
                if early_integrity_reject:
                    # Early integrity rejections are audited but do not consume the nonce,
                    # matching the previous gateway contract.
                    self._conn.commit()
                    return http_status, {
                        "ok": False,
                        "error": "integrity_violation",
                        "reason": reason,
                        "result": status,
                        "success": False,
                        "integrity": integrity,
                        "integrity_flags": integrity_flags,
                        "integrity_risk_score": risk_score,
                        "receipt": receipt,
                        "receipt_payload": receipt_fields,
                        "server_time_s": now,
                    }
                try:
                    self._conn.execute("INSERT INTO nonces(nonce, seen_at) VALUES(?, ?)", (nonce, now))
                except sqlite3.IntegrityError:
                    self._conn.execute("ROLLBACK")
                    return self._error(409, "replay_nonce")
                self._conn.commit()
            except Exception:
                self._conn.execute("ROLLBACK")
                raise

        body = {
            "ok": status in ("SUCCESS", "OUTSIDE"),
            "success": success,
            "result": status,
            "reason": reason,
            "user_id": user_id.strip(),
            "office_id": office_id,
            "office_name": str(office.get("name", office_id)),
            "distance_m": round(distance, 3),
            "radius_m": radius,
            "accuracy_m": accuracy_m,
            "integrity": integrity,
            "integrity_flags": integrity_flags,
            "integrity_risk_score": risk_score,
            "integrity_policy": integrity_policy,
            "receipt": receipt,
            "receipt_payload": receipt_fields,
            "server_time_s": now,
        }
        return (200 if status in ("SUCCESS", "OUTSIDE") else http_status), body

    def server_time(self) -> Dict[str, Any]:
        """Trusted server clock ticket for clients to verify/correct device time."""
        payload = {"server_time_s": float(self.now_fn())}
        return {
            "ok": True,
            "server_time_s": payload["server_time_s"],
            "receipt_payload": payload,
            "signature": sign_receipt(self.secret, payload),
        }

    def list_records(self, user_id: Optional[str] = None, limit: int = 50) -> Dict[str, Any]:
        limit = max(1, min(int(limit), 200))
        with self._lock:
            if user_id:
                rows = self._conn.execute(
                    "SELECT * FROM attendance_records WHERE user_id = ? ORDER BY id DESC LIMIT ?",
                    (user_id, limit),
                ).fetchall()
            else:
                rows = self._conn.execute(
                    "SELECT * FROM attendance_records ORDER BY id DESC LIMIT ?", (limit,)
                ).fetchall()
        return {"ok": True, "records": [dict(row) for row in rows]}


class AttendanceHTTPServer(ThreadingHTTPServer):
    daemon_threads = True

    def __init__(self, server_address, gateway: AttendanceGateway):
        super().__init__(server_address, AttendanceRequestHandler)
        self.gateway = gateway


class AttendanceRequestHandler(BaseHTTPRequestHandler):
    server: AttendanceHTTPServer

    def _send_json(self, status_code: int, body: Dict[str, Any]) -> None:
        data = json.dumps(body, ensure_ascii=False).encode("utf-8")
        self.send_response(status_code)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def log_message(self, fmt: str, *args: Any) -> None:  # keep test output quiet
        if os.environ.get("ATTENDANCE_SERVER_VERBOSE") == "1":
            super().log_message(fmt, *args)

    def do_GET(self) -> None:  # noqa: N802
        parsed = urlparse(self.path)
        if parsed.path == "/healthz":
            self._send_json(200, {"ok": True, "service": "attendance-gateway"})
            return
        if parsed.path == "/v1/time":
            self._send_json(200, self.server.gateway.server_time())
            return
        if parsed.path == "/v1/attendance/records":
            query = parse_qs(parsed.query)
            user_id = query.get("user_id", [None])[0]
            limit = query.get("limit", ["50"])[0]
            try:
                body = self.server.gateway.list_records(user_id, int(limit))
            except ValueError:
                self._send_json(400, {"ok": False, "error": "invalid_limit"})
                return
            self._send_json(200, body)
            return
        self._send_json(404, {"ok": False, "error": "not_found"})

    def do_POST(self) -> None:  # noqa: N802
        parsed = urlparse(self.path)
        if parsed.path != "/v1/attendance/check-in":
            self._send_json(404, {"ok": False, "error": "not_found"})
            return
        try:
            length = int(self.headers.get("Content-Length", "0"))
        except ValueError:
            length = 0
        if length <= 0 or length > 65536:
            self._send_json(400, {"ok": False, "error": "invalid_body"})
            return
        try:
            payload = json.loads(self.rfile.read(length).decode("utf-8"))
        except (UnicodeDecodeError, json.JSONDecodeError):
            self._send_json(400, {"ok": False, "error": "invalid_json"})
            return
        try:
            status_code, body = self.server.gateway.check_in(payload)
        except Exception as exc:  # pragma: no cover - defensive
            status_code, body = 500, {"ok": False, "error": "internal_error", "detail": str(exc)}
        self._send_json(status_code, body)


def main() -> None:
    parser = argparse.ArgumentParser(description="Reference P0 attendance gateway")
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=8080)
    parser.add_argument("--db", default="attendance_server.sqlite3")
    parser.add_argument("--secret", default=os.environ.get("ATTENDANCE_SHARED_SECRET", "dev-secret-change-me"))
    parser.add_argument("--offices", default="", help="optional JSON file mapping office_id to office config")
    args = parser.parse_args()
    offices = None
    if args.offices:
        with open(args.offices, "r", encoding="utf-8") as handle:
            offices = json.load(handle)
    gateway = AttendanceGateway(args.db, args.secret, offices)
    server = AttendanceHTTPServer((args.host, args.port), gateway)
    print(f"Attendance gateway listening on http://{args.host}:{args.port}")
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        server.server_close()
        gateway.close()


if __name__ == "__main__":
    main()
