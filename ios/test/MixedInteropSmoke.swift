import Foundation

// Host-side mixed-language smoke test:
// Swift -> Objective-C: LXMObjCAttendanceService (compiled by clang from ObjCAttendanceService.m)
// Objective-C -> C++ core: ls_attendance_check_in.
// Swift formatter is also exercised to guard its @objc-compatible API.

func runCase(name: String, service: LXMObjCAttendanceService, punch: LXMObjCAttendancePunch,
             expectedStatus: String, expectedAddress: String,
             failures: inout [String]) -> [String: Any] {
    var problems: [String] = []
    let result = service.checkIn(punch)
    if let result = result {
        if result.status != expectedStatus {
            problems.append("status \(result.status) != \(expectedStatus)")
        }
        if result.address != expectedAddress {
            problems.append("address \(result.address) != \(expectedAddress)")
        }
        if !result.plainText.contains("address=\(expectedAddress)") {
            problems.append("plainText missing address")
        }
        if !result.plainText.contains("integrity=") || result.integrity.isEmpty {
            problems.append("plainText/result missing integrity")
        }
    } else {
        problems.append("checkIn returned nil")
    }
    let passed = problems.isEmpty
    if !passed { failures.append(contentsOf: problems.map { "\(name): \($0)" }) }
    return [
        "name": name,
        "passed": passed,
        "status": result?.status ?? "",
        "address": result?.address ?? "",
        "distanceM": result?.distanceMeters ?? 0.0,
        "radiusM": result?.radiusMeters ?? 0.0,
        "integrity": result?.integrity ?? ""
    ]
}

@main
struct MixedInteropSmoke {
    static func main() {
        let args = CommandLine.arguments
        let reportPath = args.count > 1 ? args[1] : "benchmark_results/ios_mixed_attendance_report.json"
        var failures: [String] = []
        var cases: [[String: Any]] = []

        let config = LXMObjCAttendanceConfig(officeLatitude: 31.8206, longitude: 117.2272,
                                             radiusMeters: 50.0, officeName: "Hefei HQ")
        let service = LXMObjCAttendanceService(config: config)
        if LXMObjCAttendanceService.implementationLanguage() != "Objective-C" {
            failures.append("implementationLanguage != Objective-C")
        }

        let inside = LXMObjCAttendancePunch(userId: "U1001",
                                            latitude: 31.8206 + 10.0 / 111319.49,
                                            longitude: 117.2272,
                                            timestamp: 1_700_000_000.0,
                                            timestampText: "",
                                            accuracyMeters: 5.0,
                                            addressText: "安徽省合肥市蜀山区黄山路1号")
        cases.append(runCase(name: "swift_calls_objc_inside_success", service: service, punch: inside,
                             expectedStatus: "SUCCESS", expectedAddress: "安徽省合肥市蜀山区黄山路1号",
                             failures: &failures))

        let outside = LXMObjCAttendancePunch(userId: "U1001",
                                             latitude: 31.851771, longitude: 117.366381,
                                             timestamp: 1_700_000_001.0,
                                             timestampText: "",
                                             accuracyMeters: 30.0,
                                             addressText: "")
        cases.append(runCase(name: "swift_calls_objc_outside_fallback", service: service, punch: outside,
                             expectedStatus: "OUTSIDE", expectedAddress: "31.851771,117.366381",
                             failures: &failures))

        let tightConfig = LXMObjCAttendanceConfig(officeLatitude: 31.8206, longitude: 117.2272,
                                                  radiusMeters: 5.0, officeName: "Hefei HQ")
        let tightService = LXMObjCAttendanceService(config: tightConfig)
        cases.append(runCase(name: "swift_calls_objc_configurable_radius", service: tightService,
                             punch: inside, expectedStatus: "OUTSIDE",
                             expectedAddress: "安徽省合肥市蜀山区黄山路1号", failures: &failures))

        let mockConfig = LXMObjCAttendanceConfig(officeLatitude: 31.8206, longitude: 117.2272,
                                                 radiusMeters: 50.0, officeName: "Hefei HQ")
        let mockService = LXMObjCAttendanceService(config: mockConfig)
        let mockPunch = LXMObjCAttendancePunch(userId: "U1001",
                                               latitude: 31.8206 + 10.0 / 111319.49,
                                               longitude: 117.2272,
                                               timestamp: 1_700_000_003.0,
                                               timestampText: "",
                                               accuracyMeters: 5.0,
                                               addressText: "安徽省合肥市蜀山区黄山路1号",
                                               integrityFlags: 1,
                                               trust: 0.2)
        cases.append(runCase(name: "swift_calls_objc_mock_location_rejected", service: mockService,
                             punch: mockPunch, expectedStatus: "REJECTED_INTEGRITY",
                             expectedAddress: "安徽省合肥市蜀山区黄山路1号", failures: &failures))

        let formatter = MixedAttendanceFormatter()
        let summary = formatter.summary(status: "SUCCESS", distanceMeters: 10.0)
        let formatterOK = summary.contains("打卡成功") && summary.contains("10.0m")
            && MixedAttendanceFormatter.statusTitle("OUTSIDE") == "不在范围"
            && MixedAttendanceFormatter.statusTitle("REJECTED_INTEGRITY") == "环境异常"
        if !formatterOK { failures.append("Swift formatter summary/title wrong: \(summary)") }
        cases.append(["name": "swift_formatter_api", "passed": formatterOK])

        let report: [String: Any] = [
            "module": "ios-oc-swift-mixed",
            "cases": cases,
            "passed": failures.isEmpty,
            "failures": failures
        ]
        if let data = try? JSONSerialization.data(withJSONObject: report,
                                                  options: [.prettyPrinted, .sortedKeys]) {
            let url = URL(fileURLWithPath: reportPath)
            try? FileManager.default.createDirectory(at: url.deletingLastPathComponent(),
                                                     withIntermediateDirectories: true)
            try? data.write(to: url)
        }
        if failures.isEmpty {
            print("Mixed OC+Swift smoke test PASSED (\(cases.count) cases)")
        } else {
            for failure in failures { fputs("FAIL: \(failure)\n", stderr) }
            exit(1)
        }
    }
}