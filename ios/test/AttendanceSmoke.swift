import Foundation

struct AttendanceCase: Codable {
    let name: String
    let passed: Bool
    let status: String
    let address: String
    let distanceM: Double
    let radiusM: Double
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
            cases.append(AttendanceCase(name: "inside_success_street_address", passed: failures.isEmpty,
                                        status: r.status, address: r.address, distanceM: r.distanceM,
                                        radiusM: r.radiusM))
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
                                        radiusM: r.radiusM))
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
                                        radiusM: r.radiusM))
        }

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