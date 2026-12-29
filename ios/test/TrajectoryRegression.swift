import Foundation
import Darwin

struct TruthPoint {
    let t: Double
    let east: Double
    let north: Double
}

struct MeasurementRecord {
    let t: Double
    let lat: Double
    let lon: Double
    let accuracy: Double
    let trust: Double
    let source: String
    let east: Double
    let north: Double
}

struct PositionStats: Codable {
    let count: Int
    let rmse2d: Double
    let meanError: Double
    let cep50: Double
    let cep95: Double
    let maxError: Double
    let biasEast: Double
    let biasNorth: Double
}

struct EventRecord: Codable {
    let geofenceId: String
    let type: Int
    let typeName: String
    let timestampS: Double
    let signedDistanceM: Double
    let insideProbability: Double
}

struct RegressionCounts: Codable {
    let measurements: Int
    let estimates: Int
    let accepted: Int
    let rejectedByReason: [String: Int]
    let events: Int
}

struct RegressionLimits: Codable {
    let rmse2d: Double
    let meanError: Double
    let cep50: Double
    let cep95: Double
    let maxError: Double
    let minImprovementRmsePercent: Double
    let maxEventTimeErrorS: Double
    let minAccepted: Int
    let maxHampelRejected: Int
}

struct RegressionReport: Codable {
    let module: String
    let dataset: String
    let counts: RegressionCounts
    let filtered: PositionStats
    let rawGnss: PositionStats
    let improvementRmsePercent: Double
    let geofenceEvents: [EventRecord]
    let limits: RegressionLimits
}

@main
struct TrajectoryRegression {
    static let limits = RegressionLimits(
        rmse2d: 5.0,
        meanError: 4.2,
        cep50: 4.2,
        cep95: 8.5,
        maxError: 11.0,
        minImprovementRmsePercent: 70.0,
        maxEventTimeErrorS: 1.5,
        minAccepted: 75,
        maxHampelRejected: 5
    )

    static func number(_ value: Any?) -> Double {
        if let n = value as? NSNumber { return n.doubleValue }
        if let d = value as? Double { return d }
        return 0.0
    }

    static func percentile(_ values: [Double], _ p: Double) -> Double {
        if values.isEmpty { return Double.nan }
        let ordered = values.sorted()
        if p <= 0 { return ordered[0] }
        if p >= 100 { return ordered[ordered.count - 1] }
        let rank = Double(ordered.count - 1) * p / 100.0
        let lo = Int(floor(rank))
        let hi = Int(ceil(rank))
        if lo == hi { return ordered[lo] }
        let frac = rank - Double(lo)
        return ordered[lo] * (1.0 - frac) + ordered[hi] * frac
    }

    static func evaluate(_ truth: [(Double, Double)], _ estimates: [(Double, Double)]) -> PositionStats {
        precondition(truth.count == estimates.count, "truth/estimate count mismatch")
        let n = truth.count
        if n == 0 {
            return PositionStats(count: 0, rmse2d: 0, meanError: 0, cep50: 0, cep95: 0,
                                 maxError: 0, biasEast: 0, biasNorth: 0)
        }
        var errors: [Double] = []
        errors.reserveCapacity(n)
        var sq = 0.0
        var sumError = 0.0
        var biasEast = 0.0
        var biasNorth = 0.0
        for i in 0..<n {
            let de = estimates[i].0 - truth[i].0
            let dn = estimates[i].1 - truth[i].1
            let err = hypot(de, dn)
            errors.append(err)
            sq += err * err
            sumError += err
            biasEast += de
            biasNorth += dn
        }
        return PositionStats(
            count: n,
            rmse2d: sqrt(sq / Double(n)),
            meanError: sumError / Double(n),
            cep50: percentile(errors, 50.0),
            cep95: percentile(errors, 95.0),
            maxError: errors.max() ?? 0.0,
            biasEast: biasEast / Double(n),
            biasNorth: biasNorth / Double(n)
        )
    }

    static func interpTruth(_ truth: [TruthPoint], _ t: Double) -> (Double, Double) {
        if truth.isEmpty { return (0.0, 0.0) }
        if t <= truth[0].t { return (truth[0].east, truth[0].north) }
        if t >= truth[truth.count - 1].t {
            let last = truth[truth.count - 1]
            return (last.east, last.north)
        }
        var lo = 0
        var hi = truth.count - 1
        while hi - lo > 1 {
            let mid = (lo + hi) / 2
            if truth[mid].t <= t { lo = mid } else { hi = mid }
        }
        let a = truth[lo]
        let b = truth[hi]
        let span = b.t - a.t
        let frac = span <= 0 ? 0.0 : (t - a.t) / span
        return (a.east + frac * (b.east - a.east), a.north + frac * (b.north - a.north))
    }

    static func sourceEnum(_ name: String) -> PositionSource {
        switch name {
        case "gnss": return .gnss
        case "wifi": return .wifi
        case "cell": return .cell
        case "bluetooth": return .bluetooth
        case "pdr": return .pdr
        case "fused": return .fused
        default: return .unknown
        }
    }

    static func eventTypeName(_ type: Int32) -> String {
        if type == 1 { return "entered" }
        if type == 2 { return "exited" }
        return "none"
    }

    static func main() throws {
        let args = CommandLine.arguments
        guard args.count >= 3 else {
            FileHandle.standardError.write(Data("usage: trajectory_regression <dataset.jsonl> <report.json>\n".utf8))
            exit(2)
        }
        let datasetPath = args[1]
        let reportPath = args[2]

        let raw = try String(contentsOfFile: datasetPath, encoding: .utf8)
        var truth: [TruthPoint] = []
        var measurements: [MeasurementRecord] = []
        var originLat = 0.0
        var originLon = 0.0
        var originAlt = 0.0
        var haveOrigin = false

        for rawLine in raw.components(separatedBy: .newlines) {
            let line = rawLine.trimmingCharacters(in: .whitespacesAndNewlines)
            if line.isEmpty { continue }
            guard let data = line.data(using: .utf8),
                  let obj = try JSONSerialization.jsonObject(with: data) as? [String: Any] else {
                throw NSError(domain: "TrajectoryRegression", code: 1,
                              userInfo: [NSLocalizedDescriptionKey: "invalid JSONL line: \(line)"])
            }
            let type = obj["type"] as? String ?? ""
            if type == "meta" {
                if let origin = obj["origin"] as? [String: Any] {
                    originLat = number(origin["lat"])
                    originLon = number(origin["lon"])
                    originAlt = number(origin["alt"])
                    haveOrigin = true
                }
            } else if type == "truth" {
                truth.append(TruthPoint(t: number(obj["t"]), east: number(obj["east_m"]),
                                        north: number(obj["north_m"])))
            } else if type == "measurement" {
                measurements.append(MeasurementRecord(
                    t: number(obj["t"]),
                    lat: number(obj["lat"]),
                    lon: number(obj["lon"]),
                    accuracy: number(obj["accuracy_m"]),
                    trust: number(obj["trust"]),
                    source: obj["source"] as? String ?? "unknown",
                    east: number(obj["east_m"]),
                    north: number(obj["north_m"])
                ))
            }
        }
        guard haveOrigin, !truth.isEmpty, !measurements.isEmpty else {
            throw NSError(domain: "TrajectoryRegression", code: 2,
                          userInfo: [NSLocalizedDescriptionKey: "dataset missing origin, truth or measurements"])
        }
        truth.sort { $0.t < $1.t }
        measurements.sort { $0.t < $1.t }

        let engine = LocationEngine(origin: GeoOrigin(latitude: originLat, longitude: originLon, altitude: originAlt))
        guard engine.addCircleFence(id: "circle", centerEast: 0.0, centerNorth: 0.0, radius: 20.0,
                                    minDwellMs: 0, exitGraceMs: 0, enterMarginM: 2.0, exitMarginM: 2.0) else {
            throw NSError(domain: "TrajectoryRegression", code: 3,
                          userInfo: [NSLocalizedDescriptionKey: "failed to add circle geofence"])
        }

        var acceptedTruth: [(Double, Double)] = []
        var acceptedEst: [(Double, Double)] = []
        var rejectedByReason: [String: Int] = [:]
        var events: [EventRecord] = []
        var failures: [String] = []
        var estimates = 0

        for m in measurements {
            estimates += 1
            guard let est = engine.ingest(timestamp: m.t, latitude: m.lat, longitude: m.lon,
                                          altitude: originAlt, accuracy: m.accuracy,
                                          source: sourceEnum(m.source), trust: m.trust) else {
                failures.append(String(format: "ingest returned nil at t=%.2f", m.t))
                continue
            }
            if est.accepted {
                acceptedTruth.append(interpTruth(truth, m.t))
                acceptedEst.append((est.eastM, est.northM))
            } else {
                let key = String(est.outlierReason)
                rejectedByReason[key, default: 0] += 1
            }
            for ev in engine.pollEvents(maxEvents: 16) {
                events.append(EventRecord(
                    geofenceId: ev.geofenceId,
                    type: Int(ev.type),
                    typeName: eventTypeName(ev.type),
                    timestampS: Double(ev.timestampMs) / 1000.0,
                    signedDistanceM: ev.signedDistanceM,
                    insideProbability: ev.insideProbability
                ))
            }
        }

        let filtered = evaluate(acceptedTruth, acceptedEst)
        var gnssTruth: [(Double, Double)] = []
        var gnssEst: [(Double, Double)] = []
        for m in measurements where m.source == "gnss" {
            gnssTruth.append(interpTruth(truth, m.t))
            gnssEst.append((m.east, m.north))
        }
        let rawGnss = evaluate(gnssTruth, gnssEst)
        let improvement = rawGnss.rmse2d > 0 ? (1.0 - filtered.rmse2d / rawGnss.rmse2d) * 100.0 : 0.0

        let report = RegressionReport(
            module: "ios/LocationSDK/LocationSDK.swift",
            dataset: datasetPath,
            counts: RegressionCounts(
                measurements: measurements.count,
                estimates: estimates,
                accepted: acceptedEst.count,
                rejectedByReason: rejectedByReason,
                events: events.count
            ),
            filtered: filtered,
            rawGnss: rawGnss,
            improvementRmsePercent: improvement,
            geofenceEvents: events,
            limits: limits
        )
        let encoder = JSONEncoder()
        encoder.outputFormatting = [.prettyPrinted, .sortedKeys]
        let reportData = try encoder.encode(report)
        let reportURL = URL(fileURLWithPath: reportPath)
        try FileManager.default.createDirectory(at: reportURL.deletingLastPathComponent(),
                                                withIntermediateDirectories: true)
        try reportData.write(to: reportURL)
        if let text = String(data: reportData, encoding: .utf8) {
            print(text)
        }

        func check(_ condition: Bool, _ message: @autoclosure () -> String) {
            if !condition { failures.append(message()) }
        }

        check(filtered.count >= limits.minAccepted,
              "too few accepted estimates: \(filtered.count)/\(measurements.count) (min \(limits.minAccepted))")
        check((rejectedByReason["2"] ?? 0) == 6,
              "expected 6 invalid_accuracy rejections, got \(rejectedByReason["2"] ?? 0)")
        check((rejectedByReason["3"] ?? 0) == 1,
              "expected 1 implied_speed rejection, got \(rejectedByReason["3"] ?? 0)")
        check((rejectedByReason["5"] ?? 0) <= limits.maxHampelRejected,
              "too many Hampel rejections: \(rejectedByReason["5"] ?? 0) (max \(limits.maxHampelRejected))")
        check(filtered.rmse2d <= limits.rmse2d,
              String(format: "RMSE %.3f m > %.1f m", filtered.rmse2d, limits.rmse2d))
        check(filtered.meanError <= limits.meanError,
              String(format: "mean error %.3f m > %.1f m", filtered.meanError, limits.meanError))
        check(filtered.cep50 <= limits.cep50,
              String(format: "CEP50 %.3f m > %.1f m", filtered.cep50, limits.cep50))
        check(filtered.cep95 <= limits.cep95,
              String(format: "CEP95 %.3f m > %.1f m", filtered.cep95, limits.cep95))
        check(filtered.maxError <= limits.maxError,
              String(format: "max error %.3f m > %.1f m", filtered.maxError, limits.maxError))
        check(improvement >= limits.minImprovementRmsePercent,
              String(format: "RMSE improvement %.1f%% < %.1f%%", improvement, limits.minImprovementRmsePercent))

        let expectedEvents: [(id: String, type: Int, timestampS: Double)] = [
            ("circle", 1, 22.0),
            ("circle", 2, 32.1),
        ]
        check(events.count == expectedEvents.count,
              "expected \(expectedEvents.count) geofence events, got \(events.count)")
        for i in 0..<min(events.count, expectedEvents.count) {
            let actual = events[i]
            let expected = expectedEvents[i]
            check(actual.geofenceId == expected.id,
                  "event[\(i)] id \(actual.geofenceId) != \(expected.id)")
            check(actual.type == expected.type,
                  "event[\(i)] type \(actual.type) != \(expected.type)")
            let dt = abs(actual.timestampS - expected.timestampS)
            check(dt <= limits.maxEventTimeErrorS,
                  String(format: "event[%d] (%@) timestamp %.3fs differs from %.1fs by %.3fs",
                         i, actual.typeName, actual.timestampS, expected.timestampS, dt))
        }

        if !failures.isEmpty {
            for message in failures {
                FileHandle.standardError.write(Data("REGRESSION FAIL: \(message)\n".utf8))
            }
            exit(1)
        }
        print("iOS Swift trajectory regression PASSED")
    }
}