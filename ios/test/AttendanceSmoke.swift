import Foundation
import CoreLocation

struct AttendanceCase: Codable {
    let name: String
    let passed: Bool
    let status: String
    let address: String
    let distanceM: Double
    let radiusM: Double
    let integrity: String
}

struct AttendanceReport: Codable {
    let module: String
    let cases: [AttendanceCase]
    let passed: Bool
    let failures: [String]
}

@main
struct AttendanceSmoke {
    static func main() {
        let args = CommandLine.arguments
        let reportPath = args.count > 1 ? args[1] : "benchmark_results/ios_attendance_report.json"
        let office = GeoOrigin(latitude: 31.8206, longitude: 117.2272, altitude: 30.0)
        let service = AttendanceService(config: AttendanceConfig(office: office, radiusM: 50.0,
                                                               officeName: "Hefei HQ"))
        var cases: [AttendanceCase] = []
        var failures: [String] = []

        func expect(_ condition: Bool, _ message: String) {
            if !condition { failures.append(message) }
        }

        // Inside radius with a reverse-geocoded street address.
        let inside = service.checkIn(AttendancePunch(
            userId: "U1001",
            position: GeoOrigin(latitude: 31.8206 + 10.0 / 111319.49, longitude: 117.2272, altitude: 30.0),
            timestampS: 1_700_000_000.0,
            accuracyM: 5.0,
            addressText: "安徽省合肥市蜀山区黄山路1号"))
        expect(inside != nil, "inside check-in returned nil")
        if let r = inside {
            expect(r.success, "inside should succeed")
            expect(r.status == "SUCCESS", "inside status \(r.status)")
            expect(r.address == "安徽省合肥市蜀山区黄山路1号", "inside address \(r.address)")
            expect(abs(r.distanceM - 10.0) < 0.5, "inside distance \(r.distanceM)")
            expect(r.plainText.contains("address=安徽省合肥市蜀山区黄山路1号"), "plain text address missing")
            expect(r.integrity == "ok", "inside integrity \(r.integrity)")
            expect(r.plainText.contains("integrity=ok"), "plain text integrity missing")
            cases.append(AttendanceCase(name: "inside_success_street_address", passed: failures.isEmpty,
                                        status: r.status, address: r.address, distanceM: r.distanceM,
                                        radiusM: r.radiusM, integrity: r.integrity))
        }

        // Outside radius without address text: coordinate fallback.
        let outside = service.checkIn(AttendancePunch(
            userId: "U1001",
            position: GeoOrigin(latitude: 31.851771, longitude: 117.366381, altitude: 30.0),
            timestampS: 1_700_000_001.0,
            accuracyM: 30.0))
        expect(outside != nil, "outside check-in returned nil")
        if let r = outside {
            expect(!r.success, "outside should fail range check")
            expect(r.status == "OUTSIDE", "outside status \(r.status)")
            expect(r.address == "31.851771,117.366381", "outside address fallback \(r.address)")
            cases.append(AttendanceCase(name: "outside_radius_coordinate_fallback", passed: failures.isEmpty,
                                        status: r.status, address: r.address, distanceM: r.distanceM,
                                        radiusM: r.radiusM, integrity: r.integrity))
        }

        // Configurable radius x: same 10 m point is outside when x = 5 m.
        let tight = AttendanceService(config: AttendanceConfig(office: office, radiusM: 5.0,
                                                               officeName: "Hefei HQ"))
        let boundary = tight.checkIn(AttendancePunch(
            userId: "U1001",
            position: GeoOrigin(latitude: 31.8206 + 10.0 / 111319.49, longitude: 117.2272, altitude: 30.0),
            timestampS: 1_700_000_002.0,
            accuracyM: 5.0,
            addressText: "安徽省合肥市蜀山区黄山路1号"))
        expect(boundary != nil && boundary?.status == "OUTSIDE", "configurable radius not applied")
        if let r = boundary {
            cases.append(AttendanceCase(name: "configurable_radius_x", passed: failures.isEmpty,
                                        status: r.status, address: r.address, distanceM: r.distanceM,
                                        radiusM: r.radiusM, integrity: r.integrity))
        }

        // P0 integrity: mock-location flag is rejected and audited.
        let mocked = service.checkIn(AttendancePunch(
            userId: "U1001",
            position: GeoOrigin(latitude: 31.8206 + 10.0 / 111319.49, longitude: 117.2272, altitude: 30.0),
            timestampS: 1_700_000_003.0,
            accuracyM: 5.0,
            addressText: "安徽省合肥市蜀山区黄山路1号",
            integrityFlags: AttendanceIntegrityFlag.mockLocation))
        expect(mocked != nil, "mock integrity check-in returned nil")
        if let r = mocked {
            expect(!r.success, "mock integrity should fail")
            expect(r.status == "REJECTED_INTEGRITY", "mock integrity status \(r.status)")
            expect(r.integrity == "mock_location", "mock integrity label \(r.integrity)")
            expect(r.plainText.contains("integrity=mock_location"), "plain text integrity flag missing")
            cases.append(AttendanceCase(name: "mock_location_rejected_and_audited", passed: failures.isEmpty,
                                        status: r.status, address: r.address, distanceM: r.distanceM,
                                        radiusM: r.radiusM, integrity: r.integrity))
        }

        // P0 support helpers: default assessment + 55 m grid cache key + failure copy.
        let assessment = AttendanceIntegrityChecker.assess(location: nil)
        expect(assessment.flags == AttendanceIntegrityFlag.ok && assessment.trust == 1.0
               && assessment.label == "ok", "default integrity assessment wrong")
        let latStep = 55.0 / 111319.49
        let centerLat = (floor(31.8206 / latStep) + 0.5) * latStep
        let keyNear = AttendanceAddressResolver.gridKey(latitude: centerLat, longitude: 117.2272)
        let keyNear2 = AttendanceAddressResolver.gridKey(latitude: centerLat + 20.0 / 111319.49, longitude: 117.2272)
        let keyFar = AttendanceAddressResolver.gridKey(latitude: centerLat + 200.0 / 111319.49, longitude: 117.2272)
        expect(keyNear == keyNear2, "55 m grid should merge nearby points")
        expect(keyNear != keyFar, "55 m grid should separate far points")
        let placeholder = AttendanceAddressResolver.placeholder(
            for: CLLocation(latitude: 31.8206, longitude: 117.2272))
        expect(placeholder.contains("暂未解析到街道地址") && placeholder.contains("31.820600,117.227200"),
               "placeholder copy wrong: \(placeholder)")
        cases.append(AttendanceCase(name: "integrity_and_address_support_helpers",
                                    passed: failures.isEmpty, status: "SUPPORT", address: placeholder,
                                    distanceM: 0, radiusM: 0, integrity: assessment.label))

        // Pluggable algorithm registry and runtime selection.
        let algorithms = LocationEngine.availableAlgorithms()
        expect(algorithms.contains { $0.category == .filter && $0.name == "kalman_cv" && $0.isDefault },
               "catalog missing default filter kalman_cv")
        expect(algorithms.contains { $0.category == .geofence && $0.name == "instant_geofence" && !$0.isDefault },
               "catalog missing instant_geofence")
        let pluginConfig = EnginePlugins(outlier: "speed_gate",
                                        fusion: "weighted_mean",
                                        filter: "kalman_cv_fixed_q",
                                        pdr: "fixed_stride_pdr",
                                        geofence: "instant_geofence")
        let pluginEngine = LocationEngine(origin: office, plugins: pluginConfig)
        expect(pluginEngine.isValid, "plugin engine should be valid")
        if let active = pluginEngine.activePlugins() {
            expect(active.outlier == "speed_gate" && active.fusion == "weighted_mean"
                   && active.filter == "kalman_cv_fixed_q" && active.pdr == "fixed_stride_pdr"
                   && active.geofence == "instant_geofence",
                   "active plugins mismatch: \(active)")
        } else {
            expect(false, "pluginEngine activePlugins returned nil")
        }
        expect(pluginEngine.addCircleFence(id: "office", centerEast: 0, centerNorth: 0, radius: 20.0),
               "plugin engine addCircleFence failed")
        let pluginEstimate = pluginEngine.ingest(
            timestamp: 0.0,
            latitude: office.latitude + 10.0 / 111319.49,
            longitude: office.longitude,
            altitude: office.altitude,
            accuracy: 100.0)
        expect(pluginEstimate?.accepted == true, "plugin engine ingest failed")
        let badEngine = LocationEngine(origin: office, plugins: EnginePlugins(outlier: "no_such_plugin"))
        expect(!badEngine.isValid && badEngine.activePlugins() == nil,
               "unknown plugin should produce invalid engine")
        cases.append(AttendanceCase(name: "pluggable_algorithm_registry", passed: failures.isEmpty,
                                    status: "PLUGINS", address: "plugins", distanceM: 0,
                                    radiusM: 0, integrity: "ok"))

        // Unified cross-platform facade: LocationSdk + LocationClient.
        expect(LocationSdk.version == "0.3.0", "unexpected SDK version \(LocationSdk.version)")
        expect(LocationSdk.defaultPlugins().filter == "kalman_cv", "default plugins mismatch")
        expect(LocationSdk.availableAlgorithms().contains { $0.name == "kalman_cv_fixed_q" },
               "unified catalog missing alternative filter")
        let unifiedConfig = ClientConfig(origin: office, plugins: pluginConfig,
                                         enablePdr: true, fusionWindowS: 0.5,
                                         gnssGapPdrAfterS: 2.0)
        guard let client = LocationSdk.createClient(unifiedConfig) else {
            expect(false, "unified createClient returned nil")
            finishReport(cases: cases, failures: failures, reportPath: reportPath)
            return
        }
        expect(client.isValid, "unified client should be valid")
        expect(client.activePlugins?.filter == "kalman_cv_fixed_q",
               "unified active plugins mismatch")
        expect(client.addCircleFence(id: "u_office", center: Vec2(eastM: 0, northM: 0),
                                     radiusM: 20.0,
                                     options: FenceOptions(enterMarginM: 2.0, exitMarginM: 2.0)),
               "unified addCircleFence failed")
        expect(client.addPolygonFence(id: "u_poly", vertices: [
            Vec2(eastM: -10, northM: -10), Vec2(eastM: 10, northM: -10),
            Vec2(eastM: 10, northM: 10), Vec2(eastM: -10, northM: 10)
        ]), "unified addPolygonFence failed")
        let firstSample = LocationSample(timestampS: 0,
                                         latitudeDeg: office.latitudeDeg,
                                         longitudeDeg: office.longitudeDeg,
                                         altitudeM: office.altitudeM,
                                         accuracyM: 5.0)
        let firstEstimate = client.ingest(firstSample)
        expect(firstEstimate?.accepted == true, "unified ingest failed")
        let firstEvents = client.pollEvents(maxEvents: 8)
        expect(firstEvents.contains { $0.geofenceId == "u_office" && $0.type == 1 },
               "unified pollEvents missing u_office ENTER")
        expect(client.geofenceState(id: "u_poly") == .inside,
               "unified polygon state should be inside")
        expect(client.removeFence(id: "u_poly"), "unified removeFence failed")
        expect(!client.removeFence(id: "u_poly"), "second unified removeFence should fail")
        client.reset()
        expect(client.geofenceState(id: "u_office") == .unknown,
               "unified reset should clear fence state")
        let nmeaBody = "GNGGA,120000.00,3149.23600,N,11713.63200,E,1,12,0.9,30.0,M,-5.0,M,,"
        var checksum: UInt8 = 0
        for byte in nmeaBody.utf8 { checksum = checksum ^ byte }
        let nmeaLine = "$" + nmeaBody + "*" + String(format: "%02X", Int(checksum))
        expect(client.ingestNmea(nmeaLine, timestampS: 10.0)?.valid == true,
               "unified ingestNmea failed")
        expect(client.ingestImu(ImuSample(timestampS: 10.0, ax: 0, ay: 0, az: 9.80665,
                                          gx: 0, gy: 0, gz: 0)) != nil,
               "unified ingestImu failed")
        let badClient = LocationSdk.createClient(
            ClientConfig(origin: office, plugins: EnginePlugins(outlier: "no_such_plugin")))
        expect(badClient == nil, "unified createClient should reject unknown plugin")
        expect(LocationSdk.lastError().contains("no_such_plugin"),
               "unified lastError missing plugin name: \(LocationSdk.lastError())")
        client.close()
        expect(!client.isValid, "closed unified client should be invalid")
        cases.append(AttendanceCase(name: "unified_client_api", passed: failures.isEmpty,
                                    status: "UNIFIED", address: "client", distanceM: 0,
                                    radiusM: 0, integrity: "ok"))

        finishReport(cases: cases, failures: failures, reportPath: reportPath)
    }

    private static func finishReport(cases: [AttendanceCase], failures: [String],
                                     reportPath: String) {
        let report = AttendanceReport(module: "ios-swift", cases: cases, passed: failures.isEmpty,
                                      failures: failures)
        let encoder = JSONEncoder()
        encoder.outputFormatting = [.prettyPrinted, .sortedKeys]
        if let data = try? encoder.encode(report) {
            let url = URL(fileURLWithPath: reportPath)
            try? FileManager.default.createDirectory(at: url.deletingLastPathComponent(),
                                                     withIntermediateDirectories: true)
            try? data.write(to: url)
        }
        if failures.isEmpty {
            print("Attendance Swift smoke test PASSED (\(cases.count) cases)")
        } else {
            for failure in failures { fputs("FAIL: \(failure)\n", stderr) }
            exit(1)
        }
    }
}