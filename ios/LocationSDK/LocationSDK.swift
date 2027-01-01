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

public enum AlgorithmCategory: Int32 {
    case outlier = 0
    case fusion = 1
    case filter = 2
    case pdr = 3
    case geofence = 4
}

public struct AlgorithmInfo {
    public let category: AlgorithmCategory
    public let name: String
    public let summary: String
    public let isDefault: Bool
}

public struct EnginePlugins {
    public var outlier: String
    public var fusion: String
    public var filter: String
    public var pdr: String
    public var geofence: String

    public init(outlier: String = "hampel_speed_gate",
                fusion: String = "weighted_irls",
                filter: String = "kalman_cv",
                pdr: String = "weinberg_pdr",
                geofence: String = "hysteresis_sdf") {
        self.outlier = outlier
        self.fusion = fusion
        self.filter = filter
        self.pdr = pdr
        self.geofence = geofence
    }

    public static let `default` = EnginePlugins()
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

public struct AttendanceConfig {
    public var office: GeoOrigin
    public var radiusM: Double
    public var officeName: String

    public init(office: GeoOrigin, radiusM: Double = 50.0, officeName: String = "") {
        self.office = office
        self.radiusM = radiusM
        self.officeName = officeName
    }
}

public struct AttendancePunch {
    public var userId: String
    public var position: GeoOrigin
    public var timestampS: Double
    public var timestampText: String
    public var accuracyM: Double
    public var source: PositionSource
    public var trust: Double
    public var addressText: String
    public var integrityFlags: Int32

    public init(userId: String, position: GeoOrigin, timestampS: Double = Date().timeIntervalSince1970,
                timestampText: String = "", accuracyM: Double = 10.0,
                source: PositionSource = .gnss, trust: Double = 1.0, addressText: String = "",
                integrityFlags: Int32 = 0) {
        self.userId = userId
        self.position = position
        self.timestampS = timestampS
        self.timestampText = timestampText
        self.accuracyM = accuracyM
        self.source = source
        self.trust = trust
        self.addressText = addressText
        self.integrityFlags = integrityFlags
    }
}

public struct AttendanceResult {
    public let success: Bool
    public let status: String
    public let reason: String
    public let userId: String
    public let timestamp: String
    public let address: String
    public let officeName: String
    public let distanceM: Double
    public let radiusM: Double
    public let accuracyM: Double
    public let latitude: Double
    public let longitude: Double
    public let altitude: Double
    public let integrity: String
    public let plainText: String
}

private func fixedCString<T>(_ value: inout T) -> String {
    withUnsafePointer(to: &value) { ptr in
        ptr.withMemoryRebound(to: CChar.self, capacity: MemoryLayout<T>.size) {
            String(cString: $0)
        }
    }
}

/// Attendance check-in built on the C++ AttendanceService through the C ABI.
public final class AttendanceService {
    public let config: AttendanceConfig

    public init(config: AttendanceConfig) {
        self.config = config
    }

    public func checkIn(_ punch: AttendancePunch) -> AttendanceResult? {
        var officePoint = ls_geo_point(latitude_deg: config.office.latitude,
                                       longitude_deg: config.office.longitude,
                                       altitude_m: config.office.altitude)
        var positionPoint = ls_geo_point(latitude_deg: punch.position.latitude,
                                         longitude_deg: punch.position.longitude,
                                         altitude_m: punch.position.altitude)
        var raw = ls_attendance_result()
        let ok: Int32 = withUnsafeMutablePointer(to: &raw) { outPtr in
            config.officeName.withCString { officeName in
                punch.userId.withCString { userId in
                    punch.timestampText.withCString { timestampText in
                        punch.addressText.withCString { addressText in
                            ls_attendance_check_in_ex(&officePoint, officeName, config.radiusM, userId,
                                                      &positionPoint, punch.timestampS, timestampText,
                                                      punch.accuracyM, punch.source.rawValue, punch.trust,
                                                      punch.integrityFlags, addressText, outPtr)
                        }
                    }
                }
            }
        }
        guard ok == 1 else { return nil }
        var status = raw.status
        var reason = raw.reason
        var userId = raw.user_id
        var timestamp = raw.timestamp
        var address = raw.address
        var officeName = raw.office_name
        var integrity = raw.integrity
        var plainText = raw.plain_text
        return AttendanceResult(
            success: raw.success != 0,
            status: fixedCString(&status),
            reason: fixedCString(&reason),
            userId: fixedCString(&userId),
            timestamp: fixedCString(&timestamp),
            address: fixedCString(&address),
            officeName: fixedCString(&officeName),
            distanceM: raw.distance_m,
            radiusM: raw.radius_m,
            accuracyM: raw.accuracy_m,
            latitude: raw.latitude_deg,
            longitude: raw.longitude_deg,
            altitude: raw.altitude_m,
            integrity: fixedCString(&integrity),
            plainText: fixedCString(&plainText)
        )
    }
}

public final class LocationEngine {
    private var handle: OpaquePointer?

    public init(origin: GeoOrigin, plugins: EnginePlugins = .default) {
        let point = ls_geo_point(latitude_deg: origin.latitude,
                                 longitude_deg: origin.longitude,
                                 altitude_m: origin.altitude)
        var originCopy = point
        handle = withUnsafePointer(to: &originCopy) { originPtr in
            plugins.outlier.withCString { outlier in
                plugins.fusion.withCString { fusion in
                    plugins.filter.withCString { filter in
                        plugins.pdr.withCString { pdr in
                            plugins.geofence.withCString { geofence in
                                ls_engine_create_with_plugin_names(originPtr, nil, outlier, fusion, filter,
                                                                   pdr, geofence)
                            }
                        }
                    }
                }
            }
        }
    }

    deinit {
        if let handle = handle {
            ls_engine_destroy(handle)
        }
    }

    public var isValid: Bool { handle != nil }

    /// Active plugin names resolved by the native engine, or nil for an invalid engine.
    public func activePlugins() -> EnginePlugins? {
        guard let handle = handle else { return nil }
        guard let outlier = Self.pluginName(handle, category: .outlier),
              let fusion = Self.pluginName(handle, category: .fusion),
              let filter = Self.pluginName(handle, category: .filter),
              let pdr = Self.pluginName(handle, category: .pdr),
              let geofence = Self.pluginName(handle, category: .geofence) else {
            return nil
        }
        return EnginePlugins(outlier: outlier, fusion: fusion, filter: filter, pdr: pdr,
                             geofence: geofence)
    }

    /// Discovery for all built-in and registered algorithm plugins.
    public static func availableAlgorithms() -> [AlgorithmInfo] {
        let count = Int(ls_algorithm_count())
        guard count > 0 else { return [] }
        var buffer = [ls_algorithm_info](repeating: ls_algorithm_info(), count: count)
        let written = buffer.withUnsafeMutableBufferPointer { pointer in
            Int(ls_algorithm_list(pointer.baseAddress, Int32(count)))
        }
        return (0..<min(written, count)).map { index in
            var info = buffer[index]
            var nameStorage = info.name
            var summaryStorage = info.description
            let name = fixedCString(&nameStorage)
            let summary = fixedCString(&summaryStorage)
            return AlgorithmInfo(
                category: AlgorithmCategory(rawValue: info.category) ?? .outlier,
                name: name,
                summary: summary,
                isDefault: info.is_default != 0
            )
        }
    }

    private static func pluginName(_ handle: OpaquePointer, category: AlgorithmCategory) -> String? {
        var buffer = [CChar](repeating: 0, count: 64)
        let ok: Int32 = buffer.withUnsafeMutableBufferPointer { pointer in
            ls_engine_plugin_name(handle, category.rawValue, pointer.baseAddress, Int32(pointer.count))
        }
        guard ok == 1 else { return nil }
        return String(cString: buffer)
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