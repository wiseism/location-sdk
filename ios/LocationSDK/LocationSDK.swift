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

/// Cross-platform unified geographic point. Legacy `GeoOrigin(latitude:longitude:altitude:)`
/// labels and properties stay available through the compatibility initializer/aliases.
public struct GeoPoint {
    public var latitudeDeg: Double
    public var longitudeDeg: Double
    public var altitudeM: Double

    public init(latitudeDeg: Double, longitudeDeg: Double, altitudeM: Double = 0) {
        self.latitudeDeg = latitudeDeg
        self.longitudeDeg = longitudeDeg
        self.altitudeM = altitudeM
    }

    public init(latitude: Double, longitude: Double, altitude: Double = 0) {
        self.init(latitudeDeg: latitude, longitudeDeg: longitude, altitudeM: altitude)
    }

    public var latitude: Double {
        get { latitudeDeg }
        set { latitudeDeg = newValue }
    }

    public var longitude: Double {
        get { longitudeDeg }
        set { longitudeDeg = newValue }
    }

    public var altitude: Double {
        get { altitudeM }
        set { altitudeM = newValue }
    }
}

public typealias GeoOrigin = GeoPoint

public struct Vec2 {
    public var eastM: Double
    public var northM: Double

    public init(eastM: Double, northM: Double) {
        self.eastM = eastM
        self.northM = northM
    }
}

public struct ClientConfig {
    public var origin: GeoPoint
    public var plugins: EnginePlugins
    public var enablePdr: Bool
    public var fusionWindowS: Double
    public var gnssGapPdrAfterS: Double

    public init(origin: GeoPoint,
                plugins: EnginePlugins = .default,
                enablePdr: Bool = false,
                fusionWindowS: Double = 0.75,
                gnssGapPdrAfterS: Double = 3.0) {
        self.origin = origin
        self.plugins = plugins
        self.enablePdr = enablePdr
        self.fusionWindowS = fusionWindowS
        self.gnssGapPdrAfterS = gnssGapPdrAfterS
    }
}

public struct LocationSample {
    public var timestampS: Double
    public var latitudeDeg: Double
    public var longitudeDeg: Double
    public var altitudeM: Double
    public var accuracyM: Double
    public var source: PositionSource
    public var trust: Double

    public init(timestampS: Double,
                latitudeDeg: Double,
                longitudeDeg: Double,
                altitudeM: Double = 0,
                accuracyM: Double,
                source: PositionSource = .gnss,
                trust: Double = 1.0) {
        self.timestampS = timestampS
        self.latitudeDeg = latitudeDeg
        self.longitudeDeg = longitudeDeg
        self.altitudeM = altitudeM
        self.accuracyM = accuracyM
        self.source = source
        self.trust = trust
    }
}

public struct ImuSample {
    public var timestampS: Double
    public var ax: Double
    public var ay: Double
    public var az: Double
    public var gx: Double
    public var gy: Double
    public var gz: Double

    public init(timestampS: Double, ax: Double, ay: Double, az: Double,
                gx: Double, gy: Double, gz: Double) {
        self.timestampS = timestampS
        self.ax = ax
        self.ay = ay
        self.az = az
        self.gx = gx
        self.gy = gy
        self.gz = gz
    }
}

public struct FenceOptions {
    public var minDwellMs: Int64
    public var exitGraceMs: Int64
    public var enterMarginM: Double
    public var exitMarginM: Double

    public init(minDwellMs: Int64 = 0, exitGraceMs: Int64 = 0,
                enterMarginM: Double = 0, exitMarginM: Double = 0) {
        self.minDwellMs = minDwellMs
        self.exitGraceMs = exitGraceMs
        self.enterMarginM = enterMarginM
        self.exitMarginM = exitMarginM
    }
}

public enum GeofenceState: Int32 {
    case unknown = 0
    case outside = 1
    case inside = 2
    case notFound = -1
}

public struct LocationEstimate {
    public let valid: Bool
    public let timestampS: Double
    public let eastM: Double
    public let northM: Double
    public let latitudeDeg: Double
    public let longitudeDeg: Double
    public let altitudeM: Double
    public let velocityEastMps: Double
    public let velocityNorthMps: Double
    public let accuracyM: Double
    public let nis: Double
    public let accepted: Bool
    public let outlierRejected: Bool
    public let outlierReason: Int32
    public let kalmanGated: Bool
    public let pdrOnly: Bool
    public let source: PositionSource

    // Legacy names kept for existing callers/tests.
    public var timestamp: Double { timestampS }
    public var latitude: Double { latitudeDeg }
    public var longitude: Double { longitudeDeg }
    public var altitude: Double { altitudeM }
}

public enum AlgorithmCategory: Int32 {
    case outlier = 0
    case fusion = 1
    case filter = 2
    case pdr = 3
    case geofence = 4
    case correction = 5
    case sourcePolicy = 6
    case indoor = 7
    case integrity = 8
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
    public var office: GeoPoint
    public var radiusM: Double
    public var officeName: String

    public init(office: GeoPoint, radiusM: Double = 50.0, officeName: String = "") {
        self.office = office
        self.radiusM = radiusM
        self.officeName = officeName
    }
}

/// Unified request name; `AttendancePunch` is the legacy alias.
public struct AttendanceRequest {
    public var userId: String
    public var position: GeoPoint
    public var timestampS: Double
    public var timestampText: String
    public var accuracyM: Double
    public var source: PositionSource
    public var trust: Double
    public var addressText: String
    public var integrityFlags: Int32

    public init(userId: String, position: GeoPoint,
                timestampS: Double = Date().timeIntervalSince1970,
                timestampText: String = "", accuracyM: Double = 10.0,
                source: PositionSource = .gnss, trust: Double = 1.0,
                addressText: String = "", integrityFlags: Int32 = 0) {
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

public typealias AttendancePunch = AttendanceRequest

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
    public let latitudeDeg: Double
    public let longitudeDeg: Double
    public let altitudeM: Double
    public let integrity: String
    public let plainText: String

    // Legacy names for existing UI/tests.
    public var latitude: Double { latitudeDeg }
    public var longitude: Double { longitudeDeg }
    public var altitude: Double { altitudeM }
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

    public func checkIn(_ request: AttendanceRequest) -> AttendanceResult? {
        var officePoint = ls_geo_point(latitude_deg: config.office.latitudeDeg,
                                       longitude_deg: config.office.longitudeDeg,
                                       altitude_m: config.office.altitudeM)
        var positionPoint = ls_geo_point(latitude_deg: request.position.latitudeDeg,
                                         longitude_deg: request.position.longitudeDeg,
                                         altitude_m: request.position.altitudeM)
        var raw = ls_attendance_result()
        let ok: Int32 = withUnsafeMutablePointer(to: &raw) { outPtr in
            config.officeName.withCString { officeName in
                request.userId.withCString { userId in
                    request.timestampText.withCString { timestampText in
                        request.addressText.withCString { addressText in
                            ls_attendance_check_in_ex(&officePoint, officeName, config.radiusM, userId,
                                                      &positionPoint, request.timestampS, timestampText,
                                                      request.accuracyM, request.source.rawValue,
                                                      request.trust, request.integrityFlags,
                                                      addressText, outPtr)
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
            latitudeDeg: raw.latitude_deg,
            longitudeDeg: raw.longitude_deg,
            altitudeM: raw.altitude_m,
            integrity: fixedCString(&integrity),
            plainText: fixedCString(&plainText)
        )
    }
}

public final class LocationEngine {
    private var handle: OpaquePointer?

    private static func createHandle(origin: GeoPoint, plugins: EnginePlugins,
                                     config: ClientConfig?) -> OpaquePointer? {
        var originPoint = ls_geo_point(latitude_deg: origin.latitudeDeg,
                                       longitude_deg: origin.longitudeDeg,
                                       altitude_m: origin.altitudeM)
        if let config = config {
            var nativeConfig = ls_engine_config()
            nativeConfig.enable_pdr = config.enablePdr ? 1 : 0
            nativeConfig.fusion_window_s = config.fusionWindowS
            nativeConfig.gnss_gap_pdr_after_s = config.gnssGapPdrAfterS
            return withUnsafePointer(to: &originPoint) { originPtr in
                withUnsafePointer(to: &nativeConfig) { configPtr in
                    plugins.outlier.withCString { outlier in
                        plugins.fusion.withCString { fusion in
                            plugins.filter.withCString { filter in
                                plugins.pdr.withCString { pdr in
                                    plugins.geofence.withCString { geofence in
                                        ls_engine_create_with_plugin_names(
                                            originPtr, configPtr, outlier, fusion, filter, pdr, geofence)
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
        return withUnsafePointer(to: &originPoint) { originPtr in
            plugins.outlier.withCString { outlier in
                plugins.fusion.withCString { fusion in
                    plugins.filter.withCString { filter in
                        plugins.pdr.withCString { pdr in
                            plugins.geofence.withCString { geofence in
                                ls_engine_create_with_plugin_names(
                                    originPtr, nil, outlier, fusion, filter, pdr, geofence)
                            }
                        }
                    }
                }
            }
        }
    }

    public init(origin: GeoOrigin, plugins: EnginePlugins = .default) {
        handle = Self.createHandle(origin: origin, plugins: plugins, config: nil)
    }

    /// Unified construction path carrying origin + engine options + plugins.
    public init(origin: GeoOrigin, config: ClientConfig) {
        self.handle = Self.createHandle(origin: origin, plugins: config.plugins, config: config)
    }

    deinit {
        if let handle = handle {
            ls_engine_destroy(handle)
        }
    }

    public var isValid: Bool { handle != nil }

    public func close() {
        if let handle = handle {
            ls_engine_destroy(handle)
            self.handle = nil
        }
    }

    public func reset() {
        guard let handle = handle else { return }
        ls_engine_reset(handle)
    }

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

    @discardableResult
    public func addCircleFence(id: String, center: Vec2, radiusM: Double,
                               options: FenceOptions = FenceOptions()) -> Bool {
        return addCircleFence(id: id, centerEast: center.eastM, centerNorth: center.northM,
                              radius: radiusM, minDwellMs: options.minDwellMs,
                              exitGraceMs: options.exitGraceMs,
                              enterMarginM: options.enterMarginM,
                              exitMarginM: options.exitMarginM)
    }

    @discardableResult
    public func addPolygonFence(id: String, vertices: [Vec2],
                                options: FenceOptions = FenceOptions()) -> Bool {
        guard let handle = handle, vertices.count >= 3 else { return false }
        let nativeVertices = vertices.map { ls_vec2(x: $0.eastM, y: $0.northM) }
        return id.withCString { cid in
            nativeVertices.withUnsafeBufferPointer { pointer in
                ls_engine_add_polygon_geofence(handle, cid, pointer.baseAddress,
                                               Int32(pointer.count), options.minDwellMs,
                                               options.exitGraceMs, options.enterMarginM,
                                               options.exitMarginM) == 1
            }
        }
    }

    @discardableResult
    public func removeFence(id: String) -> Bool {
        guard let handle = handle else { return false }
        return id.withCString { ls_engine_remove_geofence(handle, $0) == 1 }
    }

    public func geofenceState(id: String) -> GeofenceState {
        guard let handle = handle else { return .notFound }
        let raw: Int32 = id.withCString { ls_engine_geofence_state(handle, $0) }
        return GeofenceState(rawValue: raw) ?? .notFound
    }

    private static func makeEstimate(_ est: ls_estimate) -> LocationEstimate {
        return LocationEstimate(
            valid: est.valid != 0,
            timestampS: est.timestamp_s,
            eastM: est.east_m,
            northM: est.north_m,
            latitudeDeg: est.geo.latitude_deg,
            longitudeDeg: est.geo.longitude_deg,
            altitudeM: est.geo.altitude_m,
            velocityEastMps: est.velocity_east_mps,
            velocityNorthMps: est.velocity_north_mps,
            accuracyM: est.accuracy_m,
            nis: est.nis,
            accepted: est.measurement_accepted != 0,
            outlierRejected: est.outlier_rejected != 0,
            outlierReason: est.outlier_reason,
            kalmanGated: est.kalman_gated != 0,
            pdrOnly: est.pdr_only != 0,
            source: PositionSource(rawValue: est.source) ?? .unknown
        )
    }

    public func ingest(timestamp: Double, latitude: Double, longitude: Double, altitude: Double = 0,
                       accuracy: Double, source: PositionSource = .gnss,
                       trust: Double = 1.0) -> LocationEstimate? {
        guard let handle = handle else { return nil }
        var est = ls_estimate()
        let ok = ls_engine_ingest(handle, timestamp, latitude, longitude, altitude, accuracy,
                                  source.rawValue, trust, &est)
        guard ok == 1 else { return nil }
        return Self.makeEstimate(est)
    }

    public func ingest(_ sample: LocationSample) -> LocationEstimate? {
        return ingest(timestamp: sample.timestampS, latitude: sample.latitudeDeg,
                      longitude: sample.longitudeDeg, altitude: sample.altitudeM,
                      accuracy: sample.accuracyM, source: sample.source, trust: sample.trust)
    }

    public func ingestNmea(_ line: String, timestampS: Double) -> LocationEstimate? {
        guard let handle = handle else { return nil }
        var est = ls_estimate()
        let ok = line.withCString { ls_engine_ingest_nmea(handle, $0, timestampS, &est) }
        guard ok == 1 else { return nil }
        return Self.makeEstimate(est)
    }

    public func ingestImu(_ sample: ImuSample) -> LocationEstimate? {
        guard let handle = handle else { return nil }
        var est = ls_estimate()
        let ok = ls_engine_ingest_imu(handle, sample.timestampS, sample.ax, sample.ay, sample.az,
                                      sample.gx, sample.gy, sample.gz, &est)
        guard ok == 1 else { return nil }
        return Self.makeEstimate(est)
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

/// Unified positioning and geofencing facade mirroring C++/Android/H5 LocationClient.
public final class LocationClient {
    private var engine: LocationEngine?

    public init?(config: ClientConfig) {
        let created = LocationEngine(origin: config.origin, config: config)
        guard created.isValid else { return nil }
        self.engine = created
    }

    public var isValid: Bool { engine?.isValid ?? false }

    public var activePlugins: EnginePlugins? { engine?.activePlugins() }

    public func reset() {
        engine?.reset()
    }

    public func close() {
        engine?.close()
        engine = nil
    }

    public func ingest(_ sample: LocationSample) -> LocationEstimate? {
        engine?.ingest(sample)
    }

    public func ingestNmea(_ line: String, timestampS: Double) -> LocationEstimate? {
        engine?.ingestNmea(line, timestampS: timestampS)
    }

    public func ingestImu(_ sample: ImuSample) -> LocationEstimate? {
        engine?.ingestImu(sample)
    }

    @discardableResult
    public func addCircleFence(id: String, center: Vec2, radiusM: Double,
                               options: FenceOptions = FenceOptions()) -> Bool {
        engine?.addCircleFence(id: id, center: center, radiusM: radiusM, options: options) ?? false
    }

    @discardableResult
    public func addPolygonFence(id: String, vertices: [Vec2],
                                options: FenceOptions = FenceOptions()) -> Bool {
        engine?.addPolygonFence(id: id, vertices: vertices, options: options) ?? false
    }

    @discardableResult
    public func removeFence(id: String) -> Bool {
        engine?.removeFence(id: id) ?? false
    }

    public func geofenceState(id: String) -> GeofenceState {
        engine?.geofenceState(id: id) ?? .notFound
    }

    public func pollEvents(maxEvents: Int = 8) -> [GeofenceEvent] {
        engine?.pollEvents(maxEvents: maxEvents) ?? []
    }
}

/// Top-level module facade shared by all platforms.
public enum LocationSdk {
    public static var version: String {
        String(cString: ls_version())
    }

    public static func lastError() -> String {
        String(cString: ls_last_error())
    }

    public static func availableAlgorithms() -> [AlgorithmInfo] {
        LocationEngine.availableAlgorithms()
    }

    public static func defaultPlugins() -> EnginePlugins {
        func defaultName(_ category: AlgorithmCategory) -> String? {
            guard let pointer = ls_algorithm_default_name(category.rawValue) else { return nil }
            return String(cString: pointer)
        }
        guard let outlier = defaultName(.outlier),
              let fusion = defaultName(.fusion),
              let filter = defaultName(.filter),
              let pdr = defaultName(.pdr),
              let geofence = defaultName(.geofence) else {
            return .default
        }
        return EnginePlugins(outlier: outlier, fusion: fusion, filter: filter, pdr: pdr,
                             geofence: geofence)
    }

    public static func createClient(_ config: ClientConfig) -> LocationClient? {
        LocationClient(config: config)
    }

    public static func createAttendanceService(_ config: AttendanceConfig) -> AttendanceService {
        AttendanceService(config: config)
    }
}
