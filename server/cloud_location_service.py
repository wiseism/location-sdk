#!/usr/bin/env python3
"""Reference cloud companion service for LocationSDK (Radar-like optional cloud).

Capabilities (standard library only):
  * polygon/circle geofence evaluation server-side,
  * place visit detection with dwell time and ENTER/DWELL/EXIT events,
  * trip distance + ETA estimation,
  * HMAC-SHA256 signed receipts for every response,
  * SQLite audit + event logs for compliance review.

Run: python server/cloud_location_service.py --port 8090
Tests: python -m unittest discover -s server -p 'test_*.py' -v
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
from typing import Any, Callable, Dict, List, Optional, Sequence, Tuple
from urllib.parse import parse_qs, urlparse

EARTH_RADIUS_M = 6371008.8
DEFAULT_SPEED_MPS = 12.0
ALLOWED_INTEGRITY = {
    "ok",
    "mock_location",
    "developer_options",
    "usb_debugging",
    "emulator",
    "rooted_or_jailbroken",
    "virtual_location_app",
    "vpn_or_proxy",
    "mock_time",
    "inconsistent_sources",
    "untrusted_source",
}


def _is_number(value: Any) -> bool:
    return (
        isinstance(value, (int, float))
        and not isinstance(value, bool)
        and math.isfinite(float(value))
    )


def _valid_lat_lon(latitude: Any, longitude: Any) -> bool:
    return (
        _is_number(latitude)
        and _is_number(longitude)
        and -90.0 <= float(latitude) <= 90.0
        and -180.0 <= float(longitude) <= 180.0
    )


def haversine_m(lat1: float, lon1: float, lat2: float, lon2: float) -> float:
    phi1 = math.radians(lat1)
    phi2 = math.radians(lat2)
    d_phi = math.radians(lat2 - lat1)
    d_lambda = math.radians(lon2 - lon1)
    a = math.sin(d_phi / 2) ** 2 + math.cos(phi1) * math.cos(phi2) * math.sin(d_lambda / 2) ** 2
    return 2 * EARTH_RADIUS_M * math.atan2(math.sqrt(a), math.sqrt(max(0.0, 1.0 - a)))


def _project_local(latitude: float, longitude: float, origin_lat: float, origin_lon: float) -> Tuple[float, float]:
    """Equirectangular projection into local meters around origin."""
    x = math.radians(longitude - origin_lon) * math.cos(math.radians(origin_lat)) * EARTH_RADIUS_M
    y = math.radians(latitude - origin_lat) * EARTH_RADIUS_M
    return x, y


def point_in_polygon(latitude: float, longitude: float, polygon: Sequence[Sequence[float]]) -> bool:
    """Ray-casting point-in-polygon on lat/lon coordinates (boundary inclusive-ish)."""
    inside = False
    n = len(polygon)
    if n < 3:
        return False
    j = n - 1
    for i in range(n):
        xi, yi = float(polygon[i][1]), float(polygon[i][0])  # lon, lat
        xj, yj = float(polygon[j][1]), float(polygon[j][0])
        if ((yi > latitude) != (yj > latitude)) and (
            longitude < (xj - xi) * (latitude - yi) / ((yj - yi) or 1e-18) + xi
        ):
            inside = not inside
        j = i
    return inside


def distance_to_polygon_boundary_m(
    latitude: float, longitude: float, polygon: Sequence[Sequence[float]]
) -> float:
    """Minimum distance in meters from point to polygon edges (local projection)."""
    px, py = 0.0, 0.0
    best = float("inf")
    n = len(polygon)
    for i in range(n):
        lat1, lon1 = float(polygon[i][0]), float(polygon[i][1])
        lat2, lon2 = float(polygon[(i + 1) % n][0]), float(polygon[(i + 1) % n][1])
        x1, y1 = _project_local(lat1, lon1, latitude, longitude)
        x2, y2 = _project_local(lat2, lon2, latitude, longitude)
        dx, dy = x2 - x1, y2 - y1
        denom = dx * dx + dy * dy
        t = 0.0 if denom <= 1e-18 else max(0.0, min(1.0, ((px - x1) * dx + (py - y1) * dy) / denom))
        cx, cy = x1 + t * dx, y1 + t * dy
        best = min(best, math.hypot(px - cx, py - cy))
    return best


def canonical_json(payload: Dict[str, Any]) -> str:
    unsigned = {key: value for key, value in payload.items() if key != "signature"}
    return json.dumps(unsigned, sort_keys=True, separators=(",", ":"), ensure_ascii=True)


def sign_payload(secret: str, payload: Dict[str, Any]) -> str:
    return hmac.new(secret.encode("utf-8"), canonical_json(payload).encode("utf-8"), hashlib.sha256).hexdigest()


def verify_payload(secret: str, payload: Dict[str, Any], signature: str) -> bool:
    return hmac.compare_digest(sign_payload(secret, payload), str(signature).lower())


class CloudLocationError(Exception):
    """Domain error carrying an HTTP status code and machine reason."""

    def __init__(self, status_code: int, error: str, detail: str = "") -> None:
        super().__init__(error)
        self.status_code = status_code
        self.error = error
        self.detail = detail


class CloudLocationService:
    """Pure cloud logic + SQLite persistence, independent of HTTP."""

    def __init__(self, db_path: str, secret: str, now_fn: Callable[[], float] = time.time) -> None:
        self.db_path = db_path
        self.secret = secret
        self.now_fn = now_fn
        self._lock = threading.Lock()
        self._conn = sqlite3.connect(db_path, check_same_thread=False)
        self._conn.row_factory = sqlite3.Row
        self._init_db()

    def _init_db(self) -> None:
        with self._conn:
            self._conn.execute(
                """
                CREATE TABLE IF NOT EXISTS fences (
                    fence_id TEXT PRIMARY KEY,
                    name TEXT NOT NULL,
                    kind TEXT NOT NULL,
                    definition_json TEXT NOT NULL
                )
                """
            )
            self._conn.execute(
                """
                CREATE TABLE IF NOT EXISTS places (
                    place_id TEXT PRIMARY KEY,
                    name TEXT NOT NULL,
                    fence_id TEXT NOT NULL,
                    min_dwell_s REAL NOT NULL DEFAULT 0
                )
                """
            )
            self._conn.execute(
                """
                CREATE TABLE IF NOT EXISTS visits (
                    user_id TEXT NOT NULL,
                    place_id TEXT NOT NULL,
                    inside INTEGER NOT NULL,
                    confirmed INTEGER NOT NULL DEFAULT 0,
                    entered_at REAL,
                    last_seen_at REAL,
                    dwell_s REAL NOT NULL DEFAULT 0,
                    PRIMARY KEY (user_id, place_id)
                )
                """
            )
            self._conn.execute(
                """
                CREATE TABLE IF NOT EXISTS event_log (
                    id INTEGER PRIMARY KEY AUTOINCREMENT,
                    user_id TEXT NOT NULL,
                    place_id TEXT NOT NULL,
                    event TEXT NOT NULL,
                    timestamp_s REAL NOT NULL,
                    payload_json TEXT NOT NULL,
                    signature TEXT NOT NULL
                )
                """
            )
            self._conn.execute(
                """
                CREATE TABLE IF NOT EXISTS audit_log (
                    id INTEGER PRIMARY KEY AUTOINCREMENT,
                    endpoint TEXT NOT NULL,
                    created_at REAL NOT NULL,
                    request_json TEXT NOT NULL,
                    response_json TEXT NOT NULL,
                    signature TEXT NOT NULL
                )
                """
            )
            self._conn.execute(
                "CREATE INDEX IF NOT EXISTS idx_event_user ON event_log(user_id, timestamp_s)"
            )

    def close(self) -> None:
        with self._lock:
            self._conn.close()

    # ---------- configuration ----------

    def register_fence(
        self, fence_id: str, name: str, kind: str, definition: Dict[str, Any]
    ) -> Dict[str, Any]:
        if not isinstance(fence_id, str) or not fence_id.strip():
            raise CloudLocationError(400, "invalid_fence_id")
        if kind not in ("circle", "polygon"):
            raise CloudLocationError(400, "invalid_fence_kind")
        if not isinstance(definition, dict):
            raise CloudLocationError(400, "invalid_fence_definition")
        if kind == "circle":
            if not _valid_lat_lon(definition.get("latitude"), definition.get("longitude")):
                raise CloudLocationError(400, "invalid_fence_center")
            radius = definition.get("radius_m")
            if not _is_number(radius) or float(radius) <= 0.0:
                raise CloudLocationError(400, "invalid_fence_radius")
            normalized = {
                "latitude": float(definition["latitude"]),
                "longitude": float(definition["longitude"]),
                "radius_m": float(radius),
            }
        else:
            points = definition.get("points")
            if not isinstance(points, list) or len(points) < 3:
                raise CloudLocationError(400, "invalid_polygon_vertices")
            normalized_points: List[List[float]] = []
            for point in points:
                if (
                    not isinstance(point, (list, tuple))
                    or len(point) != 2
                    or not _valid_lat_lon(point[0], point[1])
                ):
                    raise CloudLocationError(400, "invalid_polygon_vertex")
                normalized_points.append([float(point[0]), float(point[1])])
            normalized = {"points": normalized_points}
        with self._lock, self._conn:
            self._conn.execute(
                "INSERT OR REPLACE INTO fences(fence_id, name, kind, definition_json) VALUES(?,?,?,?)",
                (fence_id.strip(), str(name or fence_id.strip()), kind, json.dumps(normalized)),
            )
        return {"fence_id": fence_id.strip(), "name": str(name or fence_id.strip()), "kind": kind}

    def register_place(
        self, place_id: str, name: str, fence_id: str, min_dwell_s: float = 0.0
    ) -> Dict[str, Any]:
        if not isinstance(place_id, str) or not place_id.strip():
            raise CloudLocationError(400, "invalid_place_id")
        if not _is_number(min_dwell_s) or float(min_dwell_s) < 0.0:
            raise CloudLocationError(400, "invalid_min_dwell")
        with self._lock:
            fence = self._conn.execute(
                "SELECT fence_id FROM fences WHERE fence_id = ?", (fence_id,)
            ).fetchone()
            if fence is None:
                raise CloudLocationError(404, "unknown_fence", str(fence_id))
            with self._conn:
                self._conn.execute(
                    "INSERT OR REPLACE INTO places(place_id, name, fence_id, min_dwell_s) VALUES(?,?,?,?)",
                    (place_id.strip(), str(name or place_id.strip()), fence_id, float(min_dwell_s)),
                )
        return {
            "place_id": place_id.strip(),
            "name": str(name or place_id.strip()),
            "fence_id": fence_id,
            "min_dwell_s": float(min_dwell_s),
        }

    # ---------- helpers ----------

    def _get_fence(self, fence_id: str) -> sqlite3.Row:
        with self._lock:
            row = self._conn.execute(
                "SELECT * FROM fences WHERE fence_id = ?", (fence_id,)
            ).fetchone()
        if row is None:
            raise CloudLocationError(404, "unknown_fence", str(fence_id))
        return row

    def _signed_response(
        self, endpoint: str, request: Dict[str, Any], response: Dict[str, Any]
    ) -> Dict[str, Any]:
        issued_at = float(self.now_fn())
        body = dict(response)
        body["issued_at_s"] = issued_at
        body["signature"] = sign_payload(self.secret, body)
        with self._lock, self._conn:
            self._conn.execute(
                "INSERT INTO audit_log(endpoint, created_at, request_json, response_json, signature) "
                "VALUES(?,?,?,?,?)",
                (
                    endpoint,
                    issued_at,
                    json.dumps(request, ensure_ascii=False, sort_keys=True),
                    json.dumps(body, ensure_ascii=False, sort_keys=True),
                    body["signature"],
                ),
            )
        return body

    # ---------- geofence ----------

    def evaluate_geofence(
        self,
        fence_id: str,
        latitude: float,
        longitude: float,
        timestamp_s: Optional[float] = None,
        accuracy_m: float = 0.0,
        integrity: str = "ok",
    ) -> Dict[str, Any]:
        if not _valid_lat_lon(latitude, longitude):
            raise CloudLocationError(400, "invalid_coordinates")
        if timestamp_s is not None and not _is_number(timestamp_s):
            raise CloudLocationError(400, "invalid_timestamp")
        if not _is_number(accuracy_m) or float(accuracy_m) < 0.0:
            raise CloudLocationError(400, "invalid_accuracy")
        if integrity not in ALLOWED_INTEGRITY:
            raise CloudLocationError(400, "invalid_integrity")
        row = self._get_fence(fence_id)
        definition = json.loads(row["definition_json"])
        lat, lon, acc = float(latitude), float(longitude), float(accuracy_m)
        if row["kind"] == "circle":
            distance_to_center = haversine_m(
                lat, lon, definition["latitude"], definition["longitude"]
            )
            radius = float(definition["radius_m"])
            inside = distance_to_center <= radius
            signed_distance = distance_to_center - radius
            boundary_distance = abs(signed_distance)
            confidence = 0.99 if signed_distance <= -acc else (0.5 if boundary_distance <= acc else 0.95)
            if not inside and boundary_distance <= acc:
                confidence = 0.5
            result = {
                "fence_id": row["fence_id"],
                "kind": "circle",
                "inside": inside,
                "distance_m": round(distance_to_center, 3),
                "signed_distance_m": round(signed_distance, 3),
                "radius_m": radius,
                "confidence": confidence,
                "integrity": integrity,
                "reason": "within_fence" if inside else "outside_fence",
            }
        else:
            points = definition["points"]
            inside = point_in_polygon(lat, lon, points)
            boundary_distance = distance_to_polygon_boundary_m(lat, lon, points)
            signed_distance = boundary_distance if inside else -boundary_distance
            confidence = 0.95 if boundary_distance > acc else 0.5
            result = {
                "fence_id": row["fence_id"],
                "kind": "polygon",
                "inside": inside,
                "distance_m": round(boundary_distance, 3),
                "signed_distance_m": round(signed_distance, 3),
                "confidence": confidence,
                "integrity": integrity,
                "reason": "within_fence" if inside else "outside_fence",
            }
        result["timestamp_s"] = float(timestamp_s) if timestamp_s is not None else float(self.now_fn())
        request = {
            "fence_id": fence_id,
            "latitude": lat,
            "longitude": lon,
            "accuracy_m": acc,
            "integrity": integrity,
        }
        return self._signed_response("geofence.evaluate", request, result)

    # ---------- place visits ----------

    def observe_place(
        self,
        user_id: str,
        place_id: str,
        latitude: float,
        longitude: float,
        timestamp_s: Optional[float] = None,
        accuracy_m: float = 0.0,
        integrity: str = "ok",
    ) -> Dict[str, Any]:
        if not isinstance(user_id, str) or not user_id.strip():
            raise CloudLocationError(400, "invalid_user_id")
        if not _valid_lat_lon(latitude, longitude):
            raise CloudLocationError(400, "invalid_coordinates")
        if timestamp_s is not None and not _is_number(timestamp_s):
            raise CloudLocationError(400, "invalid_timestamp")
        ts = float(timestamp_s) if timestamp_s is not None else float(self.now_fn())
        if not _is_number(accuracy_m) or float(accuracy_m) < 0.0:
            raise CloudLocationError(400, "invalid_accuracy")
        if integrity not in ALLOWED_INTEGRITY:
            raise CloudLocationError(400, "invalid_integrity")
        with self._lock:
            place = self._conn.execute(
                "SELECT * FROM places WHERE place_id = ?", (place_id,)
            ).fetchone()
        if place is None:
            raise CloudLocationError(404, "unknown_place", str(place_id))
        fence_result = self.evaluate_geofence(
            place["fence_id"],
            latitude,
            longitude,
            timestamp_s=ts,
            accuracy_m=float(accuracy_m),
            integrity=integrity,
        )
        inside = bool(fence_result["inside"])
        user = user_id.strip()
        with self._lock:
            existing = self._conn.execute(
                "SELECT * FROM visits WHERE user_id = ? AND place_id = ?", (user, place_id)
            ).fetchone()
            was_inside = bool(existing["inside"]) if existing is not None else False
            confirmed_before = bool(existing["confirmed"]) if existing is not None else False
            entered_at = existing["entered_at"] if existing is not None else None
            dwell_before = float(existing["dwell_s"]) if existing is not None else 0.0
            event = "OUTSIDE"
            dwell_s = 0.0
            confirmed = confirmed_before
            if inside:
                if not was_inside or entered_at is None:
                    entered_at = ts
                    dwell_s = 0.0
                    event = "ENTERED"
                else:
                    dwell_s = max(dwell_before, ts - float(entered_at))
                    confirmed = confirmed_before or dwell_s >= float(place["min_dwell_s"])
                    event = "VISIT_CONFIRMED" if confirmed and not confirmed_before else "DWELLING"
            else:
                if was_inside:
                    dwell_s = max(
                        dwell_before,
                        ts - float(entered_at) if entered_at is not None else dwell_before,
                    )
                    event = "EXITED"
                else:
                    dwell_s = 0.0
                entered_at = None
                confirmed = False
            with self._conn:
                self._conn.execute(
                    "INSERT OR REPLACE INTO visits(user_id, place_id, inside, confirmed, entered_at, "
                    "last_seen_at, dwell_s) VALUES(?,?,?,?,?,?,?)",
                    (
                        user,
                        place_id,
                        1 if inside else 0,
                        1 if confirmed else 0,
                        entered_at,
                        ts,
                        dwell_s,
                    ),
                )
        result = {
            "user_id": user,
            "place_id": place_id,
            "place_name": place["name"],
            "fence_id": place["fence_id"],
            "inside": inside,
            "event": event,
            "confirmed": bool(confirmed and inside),
            "dwell_s": round(dwell_s, 3),
            "min_dwell_s": float(place["min_dwell_s"]),
            "latitude": float(latitude),
            "longitude": float(longitude),
            "timestamp_s": ts,
            "fence_inside": inside,
            "fence_distance_m": fence_result["distance_m"],
            "integrity": integrity,
        }
        response = self._signed_response(
            "places.observe",
            {
                "user_id": user,
                "place_id": place_id,
                "latitude": float(latitude),
                "longitude": float(longitude),
                "timestamp_s": ts,
                "integrity": integrity,
            },
            result,
        )
        with self._lock, self._conn:
            self._conn.execute(
                "INSERT INTO event_log(user_id, place_id, event, timestamp_s, payload_json, signature) "
                "VALUES(?,?,?,?,?,?)",
                (
                    user,
                    place_id,
                    event,
                    ts,
                    json.dumps(response, ensure_ascii=False, sort_keys=True),
                    response["signature"],
                ),
            )
        return response

    # ---------- trips / ETA ----------

    def estimate_trip(
        self,
        origin_latitude: float,
        origin_longitude: float,
        destination_latitude: float,
        destination_longitude: float,
        speed_mps: Optional[float] = None,
        depart_at_s: Optional[float] = None,
    ) -> Dict[str, Any]:
        if not _valid_lat_lon(origin_latitude, origin_longitude):
            raise CloudLocationError(400, "invalid_origin")
        if not _valid_lat_lon(destination_latitude, destination_longitude):
            raise CloudLocationError(400, "invalid_destination")
        speed = DEFAULT_SPEED_MPS if speed_mps is None else speed_mps
        if not _is_number(speed) or float(speed) <= 0.0:
            raise CloudLocationError(400, "invalid_speed")
        if depart_at_s is not None and not _is_number(depart_at_s):
            raise CloudLocationError(400, "invalid_depart_time")
        distance_m = haversine_m(
            float(origin_latitude),
            float(origin_longitude),
            float(destination_latitude),
            float(destination_longitude),
        )
        duration_s = distance_m / float(speed)
        depart = float(depart_at_s) if depart_at_s is not None else float(self.now_fn())
        result = {
            "origin": {"latitude": float(origin_latitude), "longitude": float(origin_longitude)},
            "destination": {
                "latitude": float(destination_latitude),
                "longitude": float(destination_longitude),
            },
            "distance_m": round(distance_m, 3),
            "speed_mps": float(speed),
            "duration_s": round(duration_s, 3),
            "depart_at_s": depart,
            "eta_timestamp_s": round(depart + duration_s, 3),
            "method": "haversine",
        }
        return self._signed_response(
            "trips.eta",
            {
                "origin": result["origin"],
                "destination": result["destination"],
                "speed_mps": float(speed),
                "depart_at_s": depart,
            },
            result,
        )

    # ---------- logs ----------

    def list_events(self, user_id: Optional[str] = None, limit: int = 50) -> Dict[str, Any]:
        limit = max(1, min(int(limit), 200))
        with self._lock:
            if user_id:
                rows = self._conn.execute(
                    "SELECT * FROM event_log WHERE user_id = ? ORDER BY id DESC LIMIT ?",
                    (user_id, limit),
                ).fetchall()
            else:
                rows = self._conn.execute(
                    "SELECT * FROM event_log ORDER BY id DESC LIMIT ?", (limit,)
                ).fetchall()
        events = []
        for row in rows:
            item = dict(row)
            try:
                item["payload"] = json.loads(item.pop("payload_json"))
            except json.JSONDecodeError:
                item["payload"] = {}
            events.append(item)
        return {"ok": True, "events": events}

    def list_audit(self, limit: int = 50) -> Dict[str, Any]:
        limit = max(1, min(int(limit), 200))
        with self._lock:
            rows = self._conn.execute(
                "SELECT * FROM audit_log ORDER BY id DESC LIMIT ?", (limit,)
            ).fetchall()
        audit = []
        for row in rows:
            item = dict(row)
            try:
                item["request"] = json.loads(item.pop("request_json"))
                item["response"] = json.loads(item.pop("response_json"))
            except json.JSONDecodeError:
                item["request"] = {}
                item["response"] = {}
            audit.append(item)
        return {"ok": True, "audit": audit}


class CloudLocationHTTPServer(ThreadingHTTPServer):
    daemon_threads = True

    def __init__(self, server_address, service: CloudLocationService):
        super().__init__(server_address, CloudLocationRequestHandler)
        self.service = service


class CloudLocationRequestHandler(BaseHTTPRequestHandler):
    server: CloudLocationHTTPServer

    def _send_json(self, status_code: int, body: Dict[str, Any]) -> None:
        data = json.dumps(body, ensure_ascii=False).encode("utf-8")
        self.send_response(status_code)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def log_message(self, fmt: str, *args: Any) -> None:
        if os.environ.get("CLOUD_LOCATION_VERBOSE") == "1":
            super().log_message(fmt, *args)

    def _read_json(self) -> Dict[str, Any]:
        try:
            length = int(self.headers.get("Content-Length", "0"))
        except ValueError:
            length = 0
        if length <= 0 or length > 65536:
            raise CloudLocationError(400, "invalid_body")
        try:
            payload = json.loads(self.rfile.read(length).decode("utf-8"))
        except (UnicodeDecodeError, json.JSONDecodeError):
            raise CloudLocationError(400, "invalid_json")
        if not isinstance(payload, dict):
            raise CloudLocationError(400, "invalid_json")
        return payload

    def do_GET(self) -> None:  # noqa: N802
        parsed = urlparse(self.path)
        query = parse_qs(parsed.query)
        try:
            if parsed.path == "/healthz":
                self._send_json(200, {"ok": True, "service": "cloud-location-service"})
                return
            if parsed.path == "/v1/cloud/events":
                user_id = query.get("user_id", [None])[0]
                limit = int(query.get("limit", ["50"])[0])
                self._send_json(200, self.server.service.list_events(user_id, limit))
                return
            if parsed.path == "/v1/cloud/audit":
                limit = int(query.get("limit", ["50"])[0])
                self._send_json(200, self.server.service.list_audit(limit))
                return
            self._send_json(404, {"ok": False, "error": "not_found"})
        except ValueError:
            self._send_json(400, {"ok": False, "error": "invalid_limit"})
        except CloudLocationError as exc:
            self._send_json(exc.status_code, {"ok": False, "error": exc.error, "detail": exc.detail})

    def do_POST(self) -> None:  # noqa: N802
        parsed = urlparse(self.path)
        try:
            payload = self._read_json()
            if parsed.path == "/v1/cloud/geofence/evaluate":
                response = self.server.service.evaluate_geofence(
                    payload.get("fence_id"),
                    payload.get("latitude"),
                    payload.get("longitude"),
                    payload.get("timestamp_s"),
                    payload.get("accuracy_m", 0.0),
                    payload.get("integrity", "ok"),
                )
            elif parsed.path == "/v1/cloud/places/observe":
                response = self.server.service.observe_place(
                    payload.get("user_id"),
                    payload.get("place_id"),
                    payload.get("latitude"),
                    payload.get("longitude"),
                    payload.get("timestamp_s"),
                    payload.get("accuracy_m", 0.0),
                    payload.get("integrity", "ok"),
                )
            elif parsed.path == "/v1/cloud/trips/eta":
                origin = payload.get("origin") or {}
                destination = payload.get("destination") or {}
                if not isinstance(origin, dict) or not isinstance(destination, dict):
                    raise CloudLocationError(400, "invalid_trip_endpoints")
                response = self.server.service.estimate_trip(
                    origin.get("latitude"),
                    origin.get("longitude"),
                    destination.get("latitude"),
                    destination.get("longitude"),
                    payload.get("speed_mps"),
                    payload.get("depart_at_s"),
                )
            else:
                self._send_json(404, {"ok": False, "error": "not_found"})
                return
            self._send_json(200, response)
        except CloudLocationError as exc:
            body = {"ok": False, "error": exc.error}
            if exc.detail:
                body["detail"] = exc.detail
            self._send_json(exc.status_code, body)
        except Exception as exc:  # pragma: no cover - defensive
            self._send_json(500, {"ok": False, "error": "internal_error", "detail": str(exc)})


def main() -> None:
    parser = argparse.ArgumentParser(description="Reference cloud location service")
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=8090)
    parser.add_argument("--db", default="cloud_location.sqlite3")
    parser.add_argument("--secret", default=os.environ.get("CLOUD_LOCATION_SECRET", "dev-secret-change-me"))
    parser.add_argument("--demo-data", action="store_true", help="register Hefei HQ demo circle + place")
    args = parser.parse_args()
    service = CloudLocationService(args.db, args.secret)
    if args.demo_data:
        service.register_fence(
            "hefei-hq",
            "Hefei HQ",
            "circle",
            {"latitude": 31.8206, "longitude": 117.2272, "radius_m": 50.0},
        )
        service.register_place("hefei-hq-office", "Hefei HQ Office", "hefei-hq", 30.0)
    server = CloudLocationHTTPServer((args.host, args.port), service)
    print(f"Cloud location service listening on http://{args.host}:{args.port}")
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        server.server_close()
        service.close()


if __name__ == "__main__":
    main()
