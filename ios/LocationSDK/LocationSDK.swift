import Foundation
import CLocationSDK

public enum PositionSource: Int32 {
    case unknown = 0
    case gnss = 1
    case wifi = 2
    case cell = 3
    case bluetooth = 4
    case pdr = 5
    case fused = 6
}

public struct GeoOrigin {
    public var latitude: Double
    public var longitude: Double
    public var altitude: Double

    public init(latitude: Double, longitude: Double, altitude: Double = 0) {
        self.latitude = latitude
        self.longitude = longitude
        self.altitude = altitude
    }
}

public struct LocationEstimate {
    public let valid: Bool
    public let timestamp: Double
    public let eastM: Double
    public let northM: Double
    public let latitude: Double
    public let longitude: Double
    public let accuracyM: Double
    public let accepted: Bool
    public let outlierRejected: Bool
    public let outlierReason: Int32
    public let pdrOnly: Bool
    public let source: PositionSource
}

public struct GeofenceEvent {
    public let geofenceId: String
    public let type: Int32  // 1 entered, 2 exited
    public let timestampMs: Int64
    public let eastM: Double
    public let northM: Double
    public let signedDistanceM: Double
    public let insideProbability: Double
    public let insideDurationMs: Int64
}

public final class LocationEngine {
    private var handle: OpaquePointer?

    public init(origin: GeoOrigin) {
        let point = ls_geo_point(latitude_deg: origin.latitude,
                                 longitude_deg: origin.longitude,
                                 altitude_m: origin.altitude)
        var originCopy = point
        handle = ls_engine_create(&originCopy)
    }

    deinit {
        if let handle = handle {
            ls_engine_destroy(handle)
        }
    }

    @discardableResult
    public func addCircleFence(id: String, centerEast: Double, centerNorth: Double, radius: Double,
                               minDwellMs: Int64 = 0, exitGraceMs: Int64 = 0,
                               enterMarginM: Double = 0, exitMarginM: Double = 0) -> Bool {
        guard let handle = handle else { return false }
        return id.withCString { cid in
            ls_engine_add_circle_geofence(handle, cid, ls_vec2(x: centerEast, y: centerNorth), radius,
                                          minDwellMs, exitGraceMs, enterMarginM, exitMarginM) == 1
        }
    }

    public func ingest(timestamp: Double, latitude: Double, longitude: Double, altitude: Double = 0,
                       accuracy: Double, source: PositionSource = .gnss, trust: Double = 1.0) -> LocationEstimate? {
        guard let handle = handle else { return nil }
        var est = ls_estimate()
        let ok = ls_engine_ingest(handle, timestamp, latitude, longitude, altitude, accuracy,
                                  source.rawValue, trust, &est)
        guard ok == 1 else { return nil }
        return LocationEstimate(
            valid: est.valid != 0,
            timestamp: est.timestamp_s,
            eastM: est.east_m,
            northM: est.north_m,
            latitude: est.geo.latitude_deg,
            longitude: est.geo.longitude_deg,
            accuracyM: est.accuracy_m,
            accepted: est.measurement_accepted != 0,
            outlierRejected: est.outlier_rejected != 0,
            outlierReason: est.outlier_reason,
            pdrOnly: est.pdr_only != 0,
            source: PositionSource(rawValue: est.source) ?? .unknown
        )
    }

    public func pollEvents(maxEvents: Int = 8) -> [GeofenceEvent] {
        guard let handle = handle, maxEvents > 0 else { return [] }
        var buffer = [ls_geofence_event](repeating: ls_geofence_event(), count: maxEvents)
        let count = Int(ls_engine_poll_geofence_events(handle, &buffer, Int32(maxEvents)))
        return (0..<count).map { i in
            var ev = buffer[i]
            let idCapacity = MemoryLayout.size(ofValue: ev.geofence_id)
            let id = withUnsafePointer(to: &ev.geofence_id) { ptr in
                ptr.withMemoryRebound(to: CChar.self, capacity: idCapacity) {
                    String(cString: $0)
                }
            }
            return GeofenceEvent(geofenceId: id, type: ev.type, timestampMs: ev.timestamp_ms,
                                 eastM: ev.east_m, northM: ev.north_m,
                                 signedDistanceM: ev.signed_distance_m,
                                 insideProbability: ev.inside_probability,
                                 insideDurationMs: ev.inside_duration_ms)
        }
    }
}