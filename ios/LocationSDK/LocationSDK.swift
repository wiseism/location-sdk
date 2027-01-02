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

public struct CorrectionConfig {
    public var eastOffsetM: Double
    public var northOffsetM: Double
    public var upOffsetM: Double
    public var accuracyScale: Double

    public init(eastOffsetM: Double = 0, northOffsetM: Double = 0, upOffsetM: Double = 0,
                accuracyScale: Double = 1.0) {
        self.eastOffsetM = eastOffsetM
        self.northOffsetM = northOffsetM
        self.upOffsetM = upOffsetM
        self.accuracyScale = accuracyScale
    }
}

public struct SourcePolicyConfig {
    public var fallbackAfterS: Double
    public var networkTrustScale: Double
    public var networkAccuracyScale: Double
    public var allowNetworkSources: Bool

    public init(fallbackAfterS: Double = 3.0, networkTrustScale: Double = 0.85,
                networkAccuracyScale: Double = 1.5, allowNetworkSources: Bool = true) {
        self.fallbackAfterS = fallbackAfterS
        self.networkTrustScale = networkTrustScale
        self.networkAccuracyScale = networkAccuracyScale
        self.allowNetworkSources = allowNetworkSources
    }
}

public struct IndoorConfig {
    public var referencePressureHpa: Double
    public var floorHeightM: Double
    public var pressureHysteresisHpa: Double

    public init(referencePressureHpa: Double = 1013.25, floorHeightM: Double = 3.0,
                pressureHysteresisHpa: Double = 0.05) {
        self.referencePressureHpa = referencePressureHpa
        self.floorHeightM = floorHeightM
        self.pressureHysteresisHpa = pressureHysteresisHpa
    }
}

public struct IndoorState {
    public let valid: Bool
    public let floorKnown: Bool
    public let floor: Int
    public let floorId: String
    public let indoor: Bool
    public let indoorConfidence: Double
    public let relativeAltitudeM: Double
    public let pressureHpa: Double
    public let source: String
}

public struct IntegrityDecision {
    public let allowed: Bool
    public let riskScore: Double
    public let integrity: String
    public let reason: String
    public let observedFlags: Int32
    public let blockingFlags: Int32
}

public struct ClientConfig {
    public var origin: GeoPoint
    public var plugins: EnginePlugins
    public var enablePdr: Bool
    public var fusionWindowS: Double
    public var gnssGapPdrAfterS: Double
    public var correction: CorrectionConfig
    public var sourcePolicy: SourcePolicyConfig
    public var indoor: IndoorConfig

    public init(origin: GeoPoint,
                plugins: EnginePlugins = .default,
                enablePdr: Bool = false,
                fusionWindowS: Double = 0.75,
                gnssGapPdrAfterS: Double = 3.0,
                correction: CorrectionConfig = CorrectionConfig(),
                sourcePolicy: SourcePolicyConfig = SourcePolicyConfig(),
                indoor: IndoorConfig = IndoorConfig()) {
        self.origin = origin
        self.plugins = plugins
        self.enablePdr = enablePdr
        self.fusionWindowS = fusionWindowS
        self.gnssGapPdrAfterS = gnssGapPdrAfterS
        self.correction = correction
        self.sourcePolicy = sourcePolicy
        self.indoor = indoor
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
    public var correction: String
    public var sourcePolicy: String
    public var indoor: String

    public init(outlier: String = "hampel_speed_gate",
                fusion: String = "weighted_irls",
                filter: String = "kalman_cv",
                pdr: String = "weinberg_pdr",
                geofence: String = "hysteresis_sdf",
                correction: String = "pass_through_correction",
                sourcePolicy: String = "strict_source_policy",
                indoor: String = "pass_through_indoor") {
        self.outlier = outlier
        self.fusion = fusion
        self.filter = filter
        self.pdr = pdr
        self.geofence = geofence
        self.correction = correction
        self.sourcePolicy = sourcePolicy
        self.indoor = indoor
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
    public var integrityAlgorithm: String

    public init(office: GeoPoint, radiusM: Double = 50.0, officeName: String = "",
                integrityAlgorithm: String = "") {
        self.office = office
        self.radiusM = radiusM
        self.officeName = officeName
        self.integrityAlgorithm = integrityAlgorithm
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
    public var gnssWifiImuConsistent: Bool
    public var serverTimeVerified: Bool
    public var integrityAlgorithm: String

    public init(userId: String, position: GeoPoint,
                timestampS: Double = Date().timeIntervalSince1970,
                timestampText: String = "", accuracyM: Double = 10.0,
                source: PositionSource = .gnss, trust: Double = 1.0,
                addressText: String = "", integrityFlags: Int32 = 0,
                gnssWifiImuConsistent: Bool = true,
                serverTimeVerified: Bool = true,
                integrityAlgorithm: String = "") {
        self.userId = userId
        self.position = position
        self.timestampS = timestampS
        self.timestampText = timestampText
        self.accuracyM = accuracyM
        self.source = source
        self.trust = trust
        self.addressText = addressText
        self.integrityFlags = integrityFlags
        self.gnssWifiImuConsistent = gnssWifiImuConsistent
        self.serverTimeVerified = serverTimeVerified
        self.integrityAlgorithm = integrityAlgorithm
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
    public let integrityRiskScore: Double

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

private func makeIndoorState(_ raw: ls_indoor_state) -> IndoorState {
    var floorId = raw.floor_id
    var source = raw.source
    return IndoorState(
        valid: raw.valid != 0,
        floorKnown: raw.floor_known != 0,
        floor: Int(raw.floor),
        floorId: fixedCString(&floorId),
        indoor: raw.indoor != 0,
        indoorConfidence: raw.indoor_confidence,
        relativeAltitudeM: raw.relative_altitude_m,
        pressureHpa: raw.pressure_hpa,
        source: fixedCString(&source)
    )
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
        let algorithm = request.integrityAlgorithm.isEmpty
            ? config.integrityAlgorithm : request.integrityAlgorithm
        let ok: Int32 = withUnsafeMutablePointer(to: &raw) { outPtr in
            config.officeName.withCString { officeName in
                request.userId.withCString { userId in
                    request.timestampText.withCString { timestampText in
                        request.addressText.withCString { addressText in
                            algorithm.withCString { algorithmPtr in
                                ls_attendance_check_in_ex2(
                                    &officePoint, officeName, config.radiusM, userId,
                                    &positionPoint, request.timestampS, timestampText,
                                    request.accuracyM, request.source.rawValue, request.trust,
                                    request.integrityFlags,
                                    request.gnssWifiImuConsistent ? 1 : 0,
                                    request.serverTimeVerified ? 1 : 0,
                                    addressText, algorithmPtr, outPtr)
                            }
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
            plainText: fixedCString(&plainText),
            integrityRiskScore: raw.integrity_risk_score
        )
    }
}

public final class LocationEngine {
    private var handle: OpaquePointer?

    private static func createHandle(origin: GeoPoint, plugins: EnginePlugins,
                                     config: ClientConfig?) -> OpaquePointer? {
        let effectiveConfig = config ?? ClientConfig(origin: origin, plugins: plugins)
        var originPoint = ls_geo_point(latitude_deg: origin.latitudeDeg,
                                       longitude_deg: origin.longitudeDeg,
                                       altitude_m: origin.altitudeM)
        var nativeConfig = ls_extended_engine_config()
        nativeConfig.base.enable_pdr = effectiveConfig.enablePdr ? 1 : 0
        nativeConfig.base.fusion_window_s = effectiveConfig.fusionWindowS
        nativeConfig.base.gnss_gap_pdr_after_s = effectiveConfig.gnssGapPdrAfterS
        nativeConfig.correction_east_m = effectiveConfig.correction.eastOffsetM
        nativeConfig.correction_north_m = effectiveConfig.correction.northOffsetM
        nativeConfig.correction_up_m = effectiveConfig.correction.upOffsetM
        nativeConfig.correction_accuracy_scale = effectiveConfig.correction.accuracyScale
        nativeConfig.source_fallback_after_s = effectiveConfig.sourcePolicy.fallbackAfterS
        nativeConfig.source_network_trust_scale = effectiveConfig.sourcePolicy.networkTrustScale
        nativeConfig.source_network_accuracy_scale = effectiveConfig.sourcePolicy.networkAccuracyScale
        nativeConfig.allow_network_sources = effectiveConfig.sourcePolicy.allowNetworkSources ? 1 : 0
        nativeConfig.indoor_reference_pressure_hpa = effectiveConfig.indoor.referencePressureHpa
        nativeConfig.indoor_floor_height_m = effectiveConfig.indoor.floorHeightM
        nativeConfig.indoor_pressure_hysteresis_hpa = effectiveConfig.indoor.pressureHysteresisHpa
        let activePlugins = effectiveConfig.plugins
        return withUnsafePointer(to: &originPoint) { originPtr in
            withUnsafeMutablePointer(to: &nativeConfig) { configPtr in
                activePlugins.outlier.withCString { outlier in
                    activePlugins.fusion.withCString { fusion in
                        activePlugins.filter.withCString { filter in
                            activePlugins.pdr.withCString { pdr in
                                activePlugins.geofence.withCString { geofence in
                                    activePlugins.correction.withCString { correction in
                                        activePlugins.sourcePolicy.withCString { sourcePolicy in
                                            activePlugins.indoor.withCString { indoor in
                                                configPtr.pointee.outlier = outlier
                                                configPtr.pointee.fusion = fusion
                                                configPtr.pointee.filter = filter
                                                configPtr.pointee.pdr = pdr
                                                configPtr.pointee.geofence = geofence
                                                configPtr.pointee.correction = correction
                                                configPtr.pointee.source_policy = sourcePolicy
                                                configPtr.pointee.indoor = indoor
                                                return ls_engine_create_ex(originPtr, configPtr)
                                            }
                                        }
                                    }
                                }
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
              let geofence = Self.pluginName(handle, category: .geofence),
              let correction = Self.pluginName(handle, category: .correction),
              let sourcePolicy = Self.pluginName(handle, category: .sourcePolicy),
              let indoor = Self.pluginName(handle, category: .indoor) else {
            return nil
        }
        return EnginePlugins(outlier: outlier, fusion: fusion, filter: filter, pdr: pdr,
                             geofence: geofence, correction: correction,
                             sourcePolicy: sourcePolicy, indoor: indoor)
    }

    public func setCorrection(_ config: CorrectionConfig) -> Bool {
        guard let handle = handle else { return false }
        return ls_engine_set_correction(handle, config.eastOffsetM, config.northOffsetM,
                                        config.upOffsetM, config.accuracyScale) == 1
    }

    public func setSourcePolicy(_ config: SourcePolicyConfig) -> Bool {
        guard let handle = handle else { return false }
        return ls_engine_set_source_policy(handle, config.fallbackAfterS,
                                           config.networkTrustScale,
                                           config.networkAccuracyScale,
                                           config.allowNetworkSources ? 1 : 0) == 1
    }

    public func calibrateBarometer(referencePressureHpa: Double) -> Bool {
        guard let handle = handle else { return false }
        return ls_engine_calibrate_barometer(handle, referencePressureHpa) == 1
    }

    public func ingestBarometer(timestampS: Double, pressureHpa: Double,
                                indoorHint: Int32 = -1) -> IndoorState? {
        guard let handle = handle else { return nil }
        var raw = ls_indoor_state()
        guard ls_engine_ingest_barometer(handle, timestampS, pressureHpa, indoorHint, &raw) == 1 else {
            return nil
        }
        return makeIndoorState(raw)
    }

    public func ingestFingerprint(timestampS: Double, fingerprintKey: String) -> IndoorState? {
        guard let handle = handle else { return nil }
        var raw = ls_indoor_state()
        let ok: Int32 = fingerprintKey.withCString { key in
            ls_engine_ingest_fingerprint(handle, timestampS, key, &raw)
        }
        return ok == 1 ? makeIndoorState(raw) : nil
    }

    public func indoorState() -> IndoorState? {
        guard let handle = handle else { return nil }
        var raw = ls_indoor_state()
        guard ls_engine_indoor_state(handle, &raw) == 1 else { return nil }
        return makeIndoorState(raw)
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

    public func setCorrection(_ config: CorrectionConfig) -> Bool {
        engine?.setCorrection(config) ?? false
    }

    public func setSourcePolicy(_ config: SourcePolicyConfig) -> Bool {
        engine?.setSourcePolicy(config) ?? false
    }

    public func calibrateBarometer(referencePressureHpa: Double) -> Bool {
        engine?.calibrateBarometer(referencePressureHpa: referencePressureHpa) ?? false
    }

    public func ingestBarometer(timestampS: Double, pressureHpa: Double,
                                indoorHint: Int32 = -1) -> IndoorState? {
        engine?.ingestBarometer(timestampS: timestampS, pressureHpa: pressureHpa,
                                indoorHint: indoorHint)
    }

    public func ingestFingerprint(timestampS: Double, fingerprintKey: String) -> IndoorState? {
        engine?.ingestFingerprint(timestampS: timestampS, fingerprintKey: fingerprintKey)
    }

    public var indoorState: IndoorState? { engine?.indoorState() }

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
              let geofence = defaultName(.geofence),
              let correction = defaultName(.correction),
              let sourcePolicy = defaultName(.sourcePolicy),
              let indoor = defaultName(.indoor) else {
            return .default
        }
        return EnginePlugins(outlier: outlier, fusion: fusion, filter: filter, pdr: pdr,
                             geofence: geofence, correction: correction,
                             sourcePolicy: sourcePolicy, indoor: indoor)
    }

    public static func integrityEvaluate(integrityFlags: Int32, trust: Double,
                                         gnssWifiImuConsistent: Bool = true,
                                         serverTimeVerified: Bool = true,
                                         minTrust: Double = 0.5,
                                         blockingFlags: Int32 = 0,
                                         algorithmName: String = "") -> IntegrityDecision? {
        var raw = ls_integrity_decision()
        let ok: Int32 = algorithmName.withCString { name in
            ls_integrity_evaluate_ex(integrityFlags, trust,
                                     gnssWifiImuConsistent ? 1 : 0,
                                     serverTimeVerified ? 1 : 0,
                                     minTrust, blockingFlags, name, &raw)
        }
        guard ok == 1 else { return nil }
        var integrity = raw.integrity
        var reason = raw.reason
        return IntegrityDecision(
            allowed: raw.allowed != 0,
            riskScore: raw.risk_score,
            integrity: fixedCString(&integrity),
            reason: fixedCString(&reason),
            observedFlags: raw.observed_flags,
            blockingFlags: raw.blocking_flags
        )
    }

    public static func createClient(_ config: ClientConfig) -> LocationClient? {
        LocationClient(config: config)
    }

    public static func createAttendanceService(_ config: AttendanceConfig) -> AttendanceService {
        AttendanceService(config: config)
    }
}
