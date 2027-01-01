import Foundation
import CoreLocation
#if canImport(MapKit)
import MapKit
#endif

// MARK: - P0 device integrity (mirrors C++ AttendanceIntegrityFlag / Android IntegrityChecker)

public enum AttendanceIntegrityFlag {
    public static let ok: Int32 = 0
    public static let mockLocation: Int32 = 1 << 0
    public static let developerOptions: Int32 = 1 << 1
    public static let usbDebugging: Int32 = 1 << 2
    public static let emulator: Int32 = 1 << 3
    public static let rootedOrJailbroken: Int32 = 1 << 4
    public static let virtualLocationApp: Int32 = 1 << 5

    public static let blockingMask: Int32 =
        mockLocation | emulator | rootedOrJailbroken | virtualLocationApp

    public static func name(for flags: Int32) -> String {
        if (flags & mockLocation) != 0 { return "mock_location" }
        if (flags & virtualLocationApp) != 0 { return "virtual_location_app" }
        if (flags & rootedOrJailbroken) != 0 { return "rooted_or_jailbroken" }
        if (flags & emulator) != 0 { return "emulator" }
        if (flags & developerOptions) != 0 { return "developer_options" }
        if (flags & usbDebugging) != 0 { return "usb_debugging" }
        if flags != 0 { return "unknown_integrity_flag" }
        return "ok"
    }
}

public struct AttendanceIntegrityAssessment {
    public let flags: Int32
    public let trust: Double
    public let label: String
}

public enum AttendanceIntegrityChecker {
    /// Evaluates device/location integrity for an attendance punch.
    /// `ATTENDANCE_FORCE_INTEGRITY_FLAGS` is a test hook (decimal bitmask) used by host smoke tests.
    public static func assess(location: CLLocation?) -> AttendanceIntegrityAssessment {
        if let forced = ProcessInfo.processInfo.environment["ATTENDANCE_FORCE_INTEGRITY_FLAGS"],
           let value = Int32(forced) {
            return assessment(flags: value)
        }

        var flags: Int32 = 0
        #if os(iOS)
        if #available(iOS 15.0, *), let info = location?.sourceInformation {
            if info.isSimulatedBySoftware || info.isProducedByAccessory {
                flags |= AttendanceIntegrityFlag.mockLocation
            }
        }
        if isJailbroken() {
            flags |= AttendanceIntegrityFlag.rootedOrJailbroken
        }
        #endif
        return assessment(flags: flags)
    }

    private static func assessment(flags: Int32) -> AttendanceIntegrityAssessment {
        let blocked = (flags & AttendanceIntegrityFlag.blockingMask) != 0
        return AttendanceIntegrityAssessment(
            flags: flags,
            trust: blocked ? 0.2 : 1.0,
            label: AttendanceIntegrityFlag.name(for: flags)
        )
    }

    #if os(iOS)
    private static func isJailbroken() -> Bool {
        #if targetEnvironment(simulator)
        return false
        #else
        if getenv("DYLD_INSERT_LIBRARIES") != nil {
            return true
        }
        let suspiciousPaths = [
            "/Applications/Cydia.app",
            "/Applications/Sileo.app",
            "/Library/MobileSubstrate/MobileSubstrate.dylib",
            "/bin/bash",
            "/usr/sbin/sshd",
            "/etc/apt",
            "/private/var/lib/apt",
            "/private/var/lib/cydia",
            "/var/jb"
        ]
        for path in suspiciousPaths where FileManager.default.fileExists(atPath: path) {
            return true
        }
        return false
        #endif
    }
    #endif
}

// MARK: - P0 reverse geocoding (iOS 26 MKReverseGeocodingRequest + cache/merge/token bucket)

/// Shared reverse-geocoding pipeline:
/// - 55 m grid cache, 30 min TTL
/// - in-flight request merging per grid cell
/// - 1 request / 1.1 s token bucket (MapKit geocoding is locally throttled)
/// - 30 s failure suppression per grid cell
/// - 1.5 s timeout, completion always on the main queue
/// - iOS 26+ uses `MKReverseGeocodingRequest`; older systems fall back to `CLGeocoder`.
public final class AttendanceAddressResolver {
    public static let shared = AttendanceAddressResolver()

    private struct CacheEntry {
        let address: String
        let timestamp: TimeInterval
    }

    private final class OnceGate: @unchecked Sendable {
        private let lock = NSLock()
        private var finished = false

        func tryFinish() -> Bool {
            lock.lock()
            defer { lock.unlock() }
            if finished { return false }
            finished = true
            return true
        }
    }

    private let lock = NSLock()
    private var cache: [String: CacheEntry] = [:]
    private var pending: [String: [(String?) -> Void]] = [:]
    private var failedAt: [String: TimeInterval] = [:]
    private var lastRequestAt: TimeInterval = -.infinity

    private let cacheTTL: TimeInterval = 30 * 60
    private let failedRetryInterval: TimeInterval = 30
    private let minimumRequestInterval: TimeInterval = 1.1
    private let requestTimeout: TimeInterval = 1.5
    private let gridMeters = 55.0

    public init() {}

    public func clearCache() {
        lock.lock()
        cache.removeAll()
        failedAt.removeAll()
        pending.removeAll()
        lastRequestAt = -.infinity
        lock.unlock()
    }

    public static func gridKey(latitude: Double, longitude: Double) -> String {
        let metersPerDegLat = 111319.49
        let latStep = 55.0 / metersPerDegLat
        let lonMetersPerDeg = max(1.0, metersPerDegLat * abs(cos(latitude * .pi / 180.0)))
        let lonStep = 55.0 / lonMetersPerDeg
        let latCell = Int64(floor(latitude / latStep))
        let lonCell = Int64(floor(longitude / lonStep))
        return "\(latCell),\(lonCell)"
    }

    public static func placeholder(for location: CLLocation) -> String {
        String(format: "暂未解析到街道地址（坐标 %.6f,%.6f）",
               location.coordinate.latitude, location.coordinate.longitude)
    }

    public func resolve(_ location: CLLocation, completion: @escaping (String?) -> Void) {
        let key = Self.gridKey(latitude: location.coordinate.latitude,
                               longitude: location.coordinate.longitude)
        let now = Date().timeIntervalSince1970

        var cachedAddress: String?
        var shouldStart = false

        lock.lock()
        if let entry = cache[key], now - entry.timestamp < cacheTTL {
            cachedAddress = entry.address
        } else if pending[key] != nil {
            pending[key]?.append(completion)
            lock.unlock()
            return
        } else if let failed = failedAt[key], now - failed < failedRetryInterval {
            // Recently failed: suppress retry and fail fast.
        } else if now - lastRequestAt < minimumRequestInterval {
            // Token bucket empty: fail fast rather than queueing stale lookups.
        } else {
            lastRequestAt = now
            pending[key] = [completion]
            shouldStart = true
        }
        lock.unlock()

        if let cachedAddress = cachedAddress {
            DispatchQueue.main.async { completion(cachedAddress) }
            return
        }
        guard shouldStart else {
            DispatchQueue.main.async { completion(nil) }
            return
        }
        DispatchQueue.main.async { [weak self] in
            self?.startRequest(location: location, key: key)
        }
    }

    private func startRequest(location: CLLocation, key: String) {
        let gate = OnceGate()
        let finish: (String?) -> Void = { [weak self] raw in
            guard gate.tryFinish() else { return }
            let trimmed = raw?.trimmingCharacters(in: .whitespacesAndNewlines)
            let address = (trimmed?.isEmpty == false) ? trimmed : nil
            self?.complete(key: key, address: address)
        }

        DispatchQueue.global(qos: .utility).asyncAfter(deadline: .now() + requestTimeout) {
            finish(nil)
        }

        #if canImport(MapKit)
        if #available(iOS 26.0, macOS 26.0, *) {
            #if compiler(>=6.2)
            guard let request = MKReverseGeocodingRequest(location: location) else {
                finish(nil)
                return
            }
            request.preferredLocale = Locale(identifier: "zh_CN")
            request.getMapItems { mapItems, _ in
                let item = mapItems?.first
                let text = item?.address?.fullAddress ?? item?.address?.shortAddress
                finish(text)
            }
            return
            #endif
        }
        #endif

        legacyReverseGeocode(location: location, finish: finish)
    }

    private func legacyReverseGeocode(location: CLLocation, finish: @escaping (String?) -> Void) {
        let geocoder = CLGeocoder()
        geocoder.reverseGeocodeLocation(location, preferredLocale: Locale(identifier: "zh_CN")) { placemarks, _ in
            guard let mark = placemarks?.first else {
                finish(nil)
                return
            }
            let parts = [mark.administrativeArea, mark.locality, mark.subLocality, mark.name]
            var unique: [String] = []
            for part in parts.compactMap({ $0 }) where !part.isEmpty && !unique.contains(part) {
                unique.append(part)
            }
            finish(unique.isEmpty ? nil : unique.joined())
        }
    }

    private func complete(key: String, address: String?) {
        let callbacks: [(String?) -> Void]
        let now = Date().timeIntervalSince1970
        lock.lock()
        callbacks = pending.removeValue(forKey: key) ?? []
        if let address = address {
            cache[key] = CacheEntry(address: address, timestamp: now)
            failedAt.removeValue(forKey: key)
        } else {
            failedAt[key] = now
        }
        lock.unlock()

        DispatchQueue.main.async {
            for callback in callbacks {
                callback(address)
            }
        }
    }
}
