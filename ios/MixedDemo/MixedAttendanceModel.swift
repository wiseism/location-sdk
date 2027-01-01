import Foundation
import Combine
import CoreLocation

// 混编示例：以下 Swift 代码直接使用 Bridging Header 暴露的 Objective-C 类：
// LXMObjCAttendanceConfig / LXMObjCAttendancePunch / LXMObjCAttendanceService。

struct MixedAttendanceSettings: Codable, Equatable {
    var officeName: String = "Hefei HQ"
    var officeLat: Double = 31.8206
    var officeLon: Double = 117.2272
    var radiusM: Double = 50.0
    var userId: String = "U1001"
    var useCurrentAsOffice: Bool = false
}

struct MixedAttendanceRecord: Identifiable {
    let id = UUID()
    let timeText: String
    let userId: String
    let address: String
    let status: String
    let statusTitle: String
    let distanceM: Double
    let radiusM: Double
    let officeName: String
}

final class MixedLocationProvider: NSObject, ObservableObject, CLLocationManagerDelegate {
    @Published var authorizationStatus: CLAuthorizationStatus = .notDetermined

    private let manager = CLLocationManager()
    private let addressResolver = AttendanceAddressResolver.shared
    private var pending: ((CLLocation?, String?) -> Void)?

    override init() {
        super.init()
        manager.delegate = self
        manager.desiredAccuracy = kCLLocationAccuracyBest
        manager.requestWhenInUseAuthorization()
    }

    func requestLocation(completion: @escaping (CLLocation?, String?) -> Void) {
        pending = completion
        if manager.authorizationStatus == .notDetermined {
            manager.requestWhenInUseAuthorization()
        }
        manager.requestLocation()
    }

    func locationManagerDidChangeAuthorization(_ manager: CLLocationManager) {
        authorizationStatus = manager.authorizationStatus
    }

    func locationManager(_ manager: CLLocationManager, didUpdateLocations locations: [CLLocation]) {
        guard let location = locations.last else {
            finish(nil, nil)
            return
        }
        addressResolver.resolve(location) { [weak self] address in
            self?.finish(location, address)
        }
    }

    func locationManager(_ manager: CLLocationManager, didFailWithError error: Error) {
        finish(nil, nil)
    }

    private func finish(_ location: CLLocation?, _ address: String?) {
        let callback = pending
        pending = nil
        DispatchQueue.main.async { callback?(location, address) }
    }
}

final class MixedAttendanceModel: ObservableObject {
    @Published var settings: MixedAttendanceSettings
    @Published var records: [MixedAttendanceRecord] = []
    @Published var rawLog: String = "(暂无记录)"
    @Published var isPunching = false
    @Published var punchState: String = "idle"
    @Published var statusMessage: String = "点击按钮开始定位打卡"
    @Published var addressLine: String = "定位地址：等待定位"
    @Published var lastPosition: CLLocationCoordinate2D?
    @Published var lastDistanceM: Double?
    @Published var currentTime = Date()
    @Published var showSettings = false
    @Published var toastMessage: String?

    let locationProvider = MixedLocationProvider()
    private var timer: Timer?
    private let defaults = UserDefaults.standard
    private let settingsKey = "ls_mixed_attendance_settings_v1"

    init() {
        if let data = defaults.data(forKey: settingsKey),
           let saved = try? JSONDecoder().decode(MixedAttendanceSettings.self, from: data) {
            settings = saved
        } else {
            settings = MixedAttendanceSettings()
        }
        reloadLog()
        timer = Timer.scheduledTimer(withTimeInterval: 1.0, repeats: true) { [weak self] _ in
            self?.currentTime = Date()
        }
    }

    deinit { timer?.invalidate() }

    var clockText: String { Self.clockFormatter.string(from: currentTime) }
    var dateTitle: String { Self.dateFormatter.string(from: currentTime) }

    var punchHint: String {
        switch punchState {
        case "locating": return "定位中..."
        case "success": return "打卡成功"
        case "outside", "error": return "重新打卡"
        default: return "点击打卡"
        }
    }

    var distanceText: String {
        guard let distance = lastDistanceM else { return "-- m" }
        return distance < 100 ? String(format: "%.1f m", distance) : String(format: "%.0f m", distance)
    }

    var inside: Bool {
        guard let distance = lastDistanceM else { return false }
        return distance <= settings.radiusM
    }

    var distanceFraction: Double {
        guard let distance = lastDistanceM, settings.radiusM > 0 else { return 0 }
        return min(1.0, max(0.0, distance / settings.radiusM))
    }

    func saveSettings() {
        if let data = try? JSONEncoder().encode(settings) {
            defaults.set(data, forKey: settingsKey)
        }
    }

    func useLastAsOffice() {
        guard let position = lastPosition else {
            toast("请先点击打卡按钮获取一次定位")
            return
        }
        settings.officeLat = position.latitude
        settings.officeLon = position.longitude
        settings.useCurrentAsOffice = false
        saveSettings()
        statusMessage = "已更新办公地点，点击按钮打卡"
        toast("已把上次定位设为办公地点")
    }

    func punch() {
        guard !isPunching else { return }
        let env = ProcessInfo.processInfo.environment
        if let latText = env["ATTENDANCE_MOCK_LAT"], let lonText = env["ATTENDANCE_MOCK_LON"],
           let lat = Double(latText), let lon = Double(lonText) {
            let accuracy = Double(env["ATTENDANCE_MOCK_ACCURACY"] ?? "5") ?? 5
            let location = CLLocation(coordinate: CLLocationCoordinate2D(latitude: lat, longitude: lon),
                                      altitude: 0, horizontalAccuracy: accuracy, verticalAccuracy: accuracy,
                                      timestamp: Date())
            handleLocation(location, env["ATTENDANCE_MOCK_ADDRESS"])
            return
        }
        isPunching = true
        punchState = "locating"
        statusMessage = "正在获取定位..."
        locationProvider.requestLocation { [weak self] location, address in
            guard let self = self else { return }
            guard let location = location else {
                self.finishError("定位失败，请检查定位权限或到开阔处重试")
                return
            }
            self.handleLocation(location, address)
        }
    }

    private func handleLocation(_ location: CLLocation, _ address: String?) {
        let position = location.coordinate
        lastPosition = position
        if settings.useCurrentAsOffice {
            settings.officeLat = position.latitude
            settings.officeLon = position.longitude
            settings.useCurrentAsOffice = false
            saveSettings()
        }

        // Swift -> Objective-C：调用 OC 的 LXMObjCAttendanceService，
        // 它内部再调用 C API ls_attendance_check_in。
        let config = LXMObjCAttendanceConfig(officeLatitude: settings.officeLat,
                                             longitude: settings.officeLon,
                                             radiusMeters: settings.radiusM,
                                             officeName: settings.officeName)
        let service = LXMObjCAttendanceService(config: config)
        let integrity = AttendanceIntegrityChecker.assess(location: location)
        let displayAddress = (address?.isEmpty == false) ? address! : AttendanceAddressResolver.placeholder(for: location)
        let now = Date()
        let punch = LXMObjCAttendancePunch(userId: settings.userId,
                                           latitude: position.latitude,
                                           longitude: position.longitude,
                                           timestamp: now.timeIntervalSince1970,
                                           timestampText: Self.isoFormatter.string(from: now),
                                           accuracyMeters: max(1.0, location.horizontalAccuracy),
                                           addressText: displayAddress,
                                           integrityFlags: integrity.flags,
                                           trust: integrity.trust)
        guard let result = service.checkIn(punch) else {
            finishError("打卡失败，请重试")
            return
        }
        addressLine = "定位地址：" + (result.address.isEmpty ? AttendanceAddressResolver.placeholder(for: location) : result.address)
        lastDistanceM = result.distanceMeters
        let title = MixedAttendanceFormatter.statusTitle(result.status)
        records.insert(MixedAttendanceRecord(timeText: result.timestamp,
                                             userId: result.userId,
                                             address: result.address,
                                             status: result.status,
                                             statusTitle: title,
                                             distanceM: result.distanceMeters,
                                             radiusM: result.radiusMeters,
                                             officeName: result.officeName), at: 0)
        appendLog(result.plainText)
        isPunching = false
        if result.success {
            punchState = "success"
            statusMessage = "✓ 打卡成功 · " + Self.clockFormatter.string(from: now)
            toast("打卡成功")
        } else if result.status == "OUTSIDE" {
            punchState = "outside"
            statusMessage = "不在考勤范围，请靠近办公地点"
            toast("不在范围，打卡未成功")
        } else if result.status == "REJECTED_INTEGRITY" {
            punchState = "error"
            statusMessage = "检测到模拟位置或风险环境，无法打卡（\(result.integrity)）"
            toast("环境异常，打卡被拒绝")
        } else {
            punchState = "error"
            statusMessage = result.status == "INVALID_MEASUREMENT" ? "定位质量不足，未打卡成功" : "打卡失败：" + result.status
            toast("打卡未成功")
        }
    }

    private func finishError(_ message: String) {
        isPunching = false
        punchState = "error"
        statusMessage = message
        toast(message)
    }

    private func toast(_ message: String) {
        toastMessage = message
        DispatchQueue.main.asyncAfter(deadline: .now() + 2.0) { [weak self] in
            if self?.toastMessage == message { self?.toastMessage = nil }
        }
    }

    private var logURL: URL {
        let dir = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0]
        return dir.appendingPathComponent("attendance.log")
    }

    private func appendLog(_ line: String) {
        let url = logURL
        if !FileManager.default.fileExists(atPath: url.path) {
            FileManager.default.createFile(atPath: url.path, contents: nil)
        }
        if let handle = try? FileHandle(forWritingTo: url) {
            handle.seekToEndOfFile()
            if let data = (line + "\n").data(using: .utf8) { handle.write(data) }
            try? handle.close()
        }
        reloadLog()
    }

    private func reloadLog() {
        guard let text = try? String(contentsOf: logURL, encoding: .utf8) else {
            rawLog = "(暂无记录)"
            return
        }
        let lines = text.split(separator: "\n").map(String.init).filter { !$0.isEmpty }
        rawLog = lines.suffix(4).isEmpty ? "(暂无记录)" : lines.suffix(4).joined(separator: "\n")
    }

    private static let clockFormatter: DateFormatter = {
        let formatter = DateFormatter()
        formatter.locale = Locale(identifier: "zh_CN")
        formatter.dateFormat = "HH:mm"
        return formatter
    }()

    private static let dateFormatter: DateFormatter = {
        let formatter = DateFormatter()
        formatter.locale = Locale(identifier: "zh_CN")
        formatter.dateFormat = "M月d日 EEEE"
        return formatter
    }()

    private static let isoFormatter: ISO8601DateFormatter = {
        let formatter = ISO8601DateFormatter()
        formatter.formatOptions = [.withInternetDateTime, .withTimeZone]
        formatter.timeZone = TimeZone.current
        return formatter
    }()
}