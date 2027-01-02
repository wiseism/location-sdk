import SwiftUI
import CoreLocation
import UIKit

// MARK: - Settings & records (mirrors Android/H5 attendance demo)

struct AttendanceSettings: Codable, Equatable {
    var officeName: String = "Hefei HQ"
    var officeLat: Double = 31.8206
    var officeLon: Double = 117.2272
    var radiusM: Double = 50.0
    var userId: String = "U1001"
    var useCurrentAsOffice: Bool = false

    var officeOrigin: GeoOrigin {
        GeoOrigin(latitude: officeLat, longitude: officeLon, altitude: 0)
    }
}

struct AttendanceRecord: Identifiable {
    let id = UUID()
    let timeText: String
    let userId: String
    let address: String
    let coordinateText: String
    let status: String
    let distanceM: Double
    let radiusM: Double
    let officeName: String
}

// MARK: - CoreLocation provider with reverse geocoding

final class LocationProvider: NSObject, ObservableObject, CLLocationManagerDelegate {
    @Published var authorizationStatus: CLAuthorizationStatus = .notDetermined
    @Published var currentAddress: String?

    private let manager = CLLocationManager()
    private var pendingCompletion: ((CLLocation?, String?) -> Void)?
    private let addressResolver = AttendanceAddressResolver.shared

    override init() {
        super.init()
        manager.delegate = self
        manager.desiredAccuracy = kCLLocationAccuracyBest
        manager.requestWhenInUseAuthorization()
    }

    func requestLocation(completion: @escaping (CLLocation?, String?) -> Void) {
        pendingCompletion = completion
        if manager.authorizationStatus == .notDetermined {
            manager.requestWhenInUseAuthorization()
        }
        #if targetEnvironment(simulator)
        // Simulator can use a simulated location; still request once.
        #endif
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
        resolveAddress(for: location) { [weak self] address in
            self?.currentAddress = address
            self?.finish(location, address)
        }
    }

    func locationManager(_ manager: CLLocationManager, didFailWithError error: Error) {
        finish(nil, nil)
    }

    private func resolveAddress(for location: CLLocation, completion: @escaping (String?) -> Void) {
        addressResolver.resolve(location) { address in
            completion(address)
        }
    }

    private func finish(_ location: CLLocation?, _ address: String?) {
        let completion = pendingCompletion
        pendingCompletion = nil
        DispatchQueue.main.async {
            completion?(location, address)
        }
    }
}

// MARK: - View model

final class AttendanceViewModel: ObservableObject {
    @Published var settings: AttendanceSettings
    @Published var records: [AttendanceRecord] = []
    @Published var rawLog: String = "(暂无记录)"
    @Published var isPunching = false
    @Published var punchState: String = "idle" // idle / locating / success / outside / error
    @Published var statusMessage: String = "点击按钮开始定位打卡"
    @Published var currentAddressLine: String = "定位地址：等待定位"
    @Published var lastPosition: GeoOrigin?
    @Published var lastDistanceM: Double?
    @Published var currentTime = Date()
    @Published var toastMessage: String?
    @Published var showSettings = false
    @Published var showRawLog = true

    let locationProvider = LocationProvider()
    private var timer: Timer?
    private let settingsKey = "location_sdk_attendance_settings_v1"
    private let defaults = UserDefaults.standard

    init() {
        if let data = defaults.data(forKey: settingsKey),
           let saved = try? JSONDecoder().decode(AttendanceSettings.self, from: data) {
            settings = saved
        } else {
            settings = AttendanceSettings()
        }
        reloadLog()
        timer = Timer.scheduledTimer(withTimeInterval: 1.0, repeats: true) { [weak self] _ in
            self?.currentTime = Date()
        }
    }

    deinit {
        timer?.invalidate()
    }

    var clockText: String {
        Self.clockFormatter.string(from: currentTime)
    }

    var dateTitle: String {
        Self.dateFormatter.string(from: currentTime)
    }

    var punchHint: String {
        switch punchState {
        case "locating": return "定位中..."
        case "success": return "打卡成功"
        case "outside": return "重新打卡"
        case "error": return "重新打卡"
        default: return "点击打卡"
        }
    }

    var officeBadgeText: String {
        if let distance = lastDistanceM, distance <= settings.radiusM { return "范围内" }
        if lastDistanceM != nil { return "超出范围" }
        return "待定位"
    }

    var distanceText: String {
        guard let distance = lastDistanceM else { return "-- m" }
        if distance < 100 { return String(format: "%.1f m", distance) }
        return String(format: "%.0f m", distance)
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

    func useLastPositionAsOffice() {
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

    func toggleSettings() {
        showSettings.toggle()
    }

    func punch() {
        guard !isPunching else { return }
        if let mock = Self.mockLocation() {
            handleLocation(mock.location, mock.address)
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
        let position = GeoOrigin(latitude: location.coordinate.latitude,
                                 longitude: location.coordinate.longitude,
                                 altitude: location.altitude)
        lastPosition = position
        let office = settings.useCurrentAsOffice ? position : settings.officeOrigin
        if settings.useCurrentAsOffice {
            settings.officeLat = position.latitude
            settings.officeLon = position.longitude
            settings.useCurrentAsOffice = false
            saveSettings()
        }
        let service = AttendanceService(config: AttendanceConfig(
            office: office, radiusM: settings.radiusM, officeName: settings.officeName))
        let integrity = AttendanceIntegrityChecker.assess(location: location)
        let displayAddress = (address?.isEmpty == false) ? address! : AttendanceAddressResolver.placeholder(for: location)
        let now = Date()
        let punch = AttendancePunch(
            userId: settings.userId,
            position: position,
            timestampS: now.timeIntervalSince1970,
            timestampText: Self.iso8601Formatter.string(from: now),
            accuracyM: max(1.0, location.horizontalAccuracy),
            source: Self.resolvePositionSource(),
            trust: integrity.trust,
            addressText: displayAddress,
            integrityFlags: integrity.flags)
        guard let result = service.checkIn(punch) else {
            finishError("打卡失败，请重试")
            return
        }
        let normalizedAddress = result.address.isEmpty
            ? AttendanceAddressResolver.placeholder(for: location)
            : result.address
        currentAddressLine = "定位地址：" + normalizedAddress
        lastDistanceM = result.distanceM
        let record = AttendanceRecord(
            timeText: result.timestamp,
            userId: result.userId,
            address: normalizedAddress,
            coordinateText: String(format: "%.6f,%.6f", result.latitude, result.longitude),
            status: result.status,
            distanceM: result.distanceM,
            radiusM: result.radiusM,
            officeName: result.officeName)
        records.insert(record, at: 0)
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
        } else if result.status == "INVALID_MEASUREMENT" {
            punchState = "error"
            statusMessage = "定位质量不足，未打卡成功"
            toast("定位精度不足，未打卡成功")
        } else {
            punchState = "error"
            statusMessage = "打卡失败：" + result.status
            toast("打卡失败")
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

    // MARK: Plain-text attendance.log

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
        rawLog = lines.suffix(4).joined(separator: "\n")
        if rawLog.isEmpty { rawLog = "(暂无记录)" }
    }

    /// CoreLocation does not expose whether a fix came from GNSS, Wi-Fi or cell;
    /// it returns a fused fix. Default to `.fused` and let hosts that inject an
    /// external GNSS/Wi-Fi/cell source override via `ATTENDANCE_LOCATION_SOURCE`.
    private static func resolvePositionSource() -> PositionSource {
        let override = ProcessInfo.processInfo.environment["ATTENDANCE_LOCATION_SOURCE"]?.lowercased()
        switch override {
        case "gnss": return .gnss
        case "wifi": return .wifi
        case "cell": return .cell
        case "bluetooth": return .bluetooth
        case "pdr": return .pdr
        case "fused": return .fused
        case "unknown": return .unknown
        default: return .fused
        }
    }

    private static func mockLocation() -> (location: CLLocation, address: String?)? {
        let env = ProcessInfo.processInfo.environment
        guard let latText = env["ATTENDANCE_MOCK_LAT"], let lonText = env["ATTENDANCE_MOCK_LON"],
              let lat = Double(latText), let lon = Double(lonText) else { return nil }
        let accuracy = Double(env["ATTENDANCE_MOCK_ACCURACY"] ?? "5") ?? 5
        let location = CLLocation(coordinate: CLLocationCoordinate2D(latitude: lat, longitude: lon),
                                  altitude: 0, horizontalAccuracy: accuracy, verticalAccuracy: accuracy,
                                  timestamp: Date())
        return (location, env["ATTENDANCE_MOCK_ADDRESS"])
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

    private static let iso8601Formatter: ISO8601DateFormatter = {
        let formatter = ISO8601DateFormatter()
        formatter.formatOptions = [.withInternetDateTime, .withTimeZone]
        formatter.timeZone = TimeZone.current
        return formatter
    }()
}

// MARK: - Palette & helpers

extension Color {
    init(hex: UInt, alpha: Double = 1) {
        self.init(.sRGB,
                  red: Double((hex >> 16) & 0xFF) / 255.0,
                  green: Double((hex >> 8) & 0xFF) / 255.0,
                  blue: Double(hex & 0xFF) / 255.0,
                  opacity: alpha)
    }
}

private enum Palette {
    static let primary = Color(hex: 0x1677FF)
    static let primaryDark = Color(hex: 0x0958D9)
    static let bg = Color(hex: 0xF2F5F9)
    static let card = Color(hex: 0xF7F8FA)
    static let text = Color(hex: 0x1D2129)
    static let textSecondary = Color(hex: 0x6B7785)
    static let textTertiary = Color(hex: 0xC9CDD4)
    static let divider = Color(hex: 0xE5E6EB)
    static let success = Color(hex: 0x00B42A)
    static let warning = Color(hex: 0xFF7D00)
    static let danger = Color(hex: 0xF53F3F)
}

// MARK: - Main attendance view

struct AttendanceView: View {
    @StateObject private var model = AttendanceViewModel()

    var body: some View {
        ZStack(alignment: .top) {
            Palette.bg.ignoresSafeArea()
            ScrollView(showsIndicators: false) {
                VStack(spacing: 0) {
                    header
                    sheet
                }
            }
            if let toast = model.toastMessage {
                Text(toast)
                    .font(.system(size: 13, weight: .medium))
                    .foregroundColor(.white)
                    .padding(.horizontal, 16)
                    .padding(.vertical, 10)
                    .background(Color.black.opacity(0.78))
                    .clipShape(Capsule())
                    .padding(.top, 90)
                    .transition(.opacity)
            }
        }
        .preferredColorScheme(.light)
        .onAppear { model.saveSettings() }
    }

    private var header: some View {
        VStack(alignment: .leading, spacing: 0) {
            HStack {
                Text("考勤打卡")
                    .font(.system(size: 20, weight: .semibold))
                    .foregroundColor(.white)
                Spacer()
                Button(action: { model.toggleSettings() }) {
                    Text("设置")
                        .font(.system(size: 14, weight: .medium))
                        .foregroundColor(.white)
                        .padding(.horizontal, 14)
                        .padding(.vertical, 7)
                        .background(Color.white.opacity(0.18))
                        .clipShape(Capsule())
                }
            }
            .padding(.top, 54)
            .padding(.horizontal, 20)

            Text("\(model.dateTitle) · \(model.settings.userId) · \(model.settings.officeName)")
                .font(.system(size: 13))
                .foregroundColor(.white.opacity(0.88))
                .padding(.horizontal, 20)
                .padding(.top, 6)

            Spacer().frame(height: 22)

            punchButton
                .frame(maxWidth: .infinity)

            Text(model.statusMessage)
                .font(.system(size: 13, weight: .medium))
                .foregroundColor(.white.opacity(0.92))
                .padding(.horizontal, 18)
                .padding(.vertical, 8)
                .background(Color.black.opacity(0.14))
                .clipShape(Capsule())
                .frame(maxWidth: .infinity)
                .padding(.top, 18)
                .padding(.bottom, 56)
        }
        .background(
            LinearGradient(colors: [Color(hex: 0x0B5FFF), Color(hex: 0x5AB6FF)],
                           startPoint: .topLeading, endPoint: .bottomTrailing)
                .ignoresSafeArea(edges: .top)
        )
    }

    private var punchButton: some View {
        Button(action: { model.punch() }) {
            ZStack {
                Circle()
                    .fill(Color.white.opacity(0.18))
                    .frame(width: 212, height: 212)
                Circle()
                    .stroke(Color.white.opacity(0.55), lineWidth: 2)
                    .frame(width: 196, height: 196)
                Circle()
                    .fill(Color.white)
                    .frame(width: 164, height: 164)
                    .shadow(color: Color.black.opacity(0.16), radius: 14, x: 0, y: 8)
                VStack(spacing: 4) {
                    Text(model.clockText)
                        .font(.system(size: 40, weight: .bold, design: .rounded))
                        .foregroundColor(punchForeground)
                    Text(model.punchHint)
                        .font(.system(size: 14, weight: .medium))
                        .foregroundColor(punchForeground.opacity(0.86))
                }
            }
        }
        .buttonStyle(.plain)
        .disabled(model.isPunching)
        .accessibilityLabel("打卡按钮")
    }

    private var punchForeground: Color {
        switch model.punchState {
        case "success": return Palette.success
        case "outside", "error": return Palette.warning
        default: return Palette.primary
        }
    }

    private var sheet: some View {
        VStack(spacing: 18) {
            officeCard
            recordsSection
            rawLogSection
            if model.showSettings { settingsCard }
            footer
        }
        .padding(.horizontal, 16)
        .padding(.top, 18)
        .padding(.bottom, 30)
        .background(
            Palette.bg
                .clipShape(RoundedRectangle(cornerRadius: 26, style: .continuous))
                .ignoresSafeArea(edges: .bottom)
        )
        .padding(.top, -28)
    }

    private var officeCard: some View {
        VStack(alignment: .leading, spacing: 12) {
            HStack {
                Text("办公地点")
                    .font(.system(size: 13))
                    .foregroundColor(Palette.textSecondary)
                Spacer()
                Text(model.officeBadgeText)
                    .font(.system(size: 12, weight: .medium))
                    .foregroundColor(model.officeBadgeText == "范围内" ? Palette.success :
                                        (model.officeBadgeText == "超出范围" ? Palette.warning : Palette.primary))
                    .padding(.horizontal, 10)
                    .padding(.vertical, 4)
                    .background(Color(hex: 0xE8F3FF))
                    .clipShape(Capsule())
            }
            Text(model.settings.officeName)
                .font(.system(size: 18, weight: .semibold))
                .foregroundColor(Palette.text)
            Text(String(format: "%.6f, %.6f", model.settings.officeLat, model.settings.officeLon))
                .font(.system(size: 12, design: .monospaced))
                .foregroundColor(Palette.textSecondary)

            ZStack {
                AttendanceMiniMapView(office: model.settings.officeOrigin,
                                      radiusM: model.settings.radiusM,
                                      user: model.lastPosition)
                    .frame(height: 170)
                    .clipShape(RoundedRectangle(cornerRadius: 14, style: .continuous))
                VStack {
                    HStack {
                        mapChip("定位示意")
                        Spacer()
                        mapChip(String(format: "范围 %.0f m", model.settings.radiusM))
                    }
                    Spacer()
                    HStack {
                        Spacer()
                        mapChip(model.lastDistanceM == nil ? "距办公点 --" : "当前距办公点 \(model.distanceText)")
                    }
                }
                .padding(10)
            }
            .frame(height: 170)

            HStack(alignment: .bottom) {
                VStack(alignment: .leading, spacing: 2) {
                    Text("当前距办公点")
                        .font(.system(size: 13))
                        .foregroundColor(Palette.textSecondary)
                    Text(model.distanceText)
                        .font(.system(size: 30, weight: .bold, design: .rounded))
                        .foregroundColor(model.officeBadgeText == "范围内" ? Palette.success : Palette.warning)
                }
                Spacer()
                Text(model.officeBadgeText == "待定位" ? "等待定位" :
                        (model.officeBadgeText == "范围内" ? "范围内" : "超出范围"))
                    .font(.system(size: 12, weight: .medium))
                    .foregroundColor(Palette.textSecondary)
                    .padding(.horizontal, 10)
                    .padding(.vertical, 5)
                    .background(Palette.card)
                    .clipShape(Capsule())
            }

            GeometryReader { geo in
                ZStack(alignment: .leading) {
                    Capsule().fill(Palette.divider)
                    Capsule()
                        .fill(model.officeBadgeText == "范围内" ? Palette.success : Palette.warning)
                        .frame(width: max(8, geo.size.width * model.distanceFraction))
                }
            }
            .frame(height: 6)

            Text(model.currentAddressLine)
                .font(.system(size: 13))
                .foregroundColor(Palette.textSecondary)
                .lineLimit(2)

            HStack {
                Button(action: { model.useLastPositionAsOffice() }) {
                    Text("将上次定位设为办公地点")
                        .font(.system(size: 13, weight: .medium))
                        .foregroundColor(Palette.primary)
                }
                Spacer()
                Button(action: { model.showSettings = true }) {
                    Text("修改范围 x")
                        .font(.system(size: 13, weight: .medium))
                        .foregroundColor(Palette.primary)
                }
            }
        }
        .padding(16)
        .background(Color.white)
        .clipShape(RoundedRectangle(cornerRadius: 18, style: .continuous))
        .shadow(color: Color.black.opacity(0.05), radius: 12, x: 0, y: 4)
    }

    private func mapChip(_ text: String) -> some View {
        Text(text)
            .font(.system(size: 11, weight: .medium))
            .foregroundColor(Palette.text)
            .padding(.horizontal, 9)
            .padding(.vertical, 5)
            .background(Color.white.opacity(0.86))
            .clipShape(Capsule())
    }

    private var recordsSection: some View {
        VStack(alignment: .leading, spacing: 10) {
            HStack {
                Text("打卡记录")
                    .font(.system(size: 17, weight: .semibold))
                    .foregroundColor(Palette.text)
                Spacer()
                Text("\(model.records.count) 条")
                    .font(.system(size: 13))
                    .foregroundColor(Palette.textSecondary)
            }
            if model.records.isEmpty {
                Text("暂无打卡记录")
                    .font(.system(size: 13))
                    .foregroundColor(Palette.textTertiary)
                    .frame(maxWidth: .infinity)
                    .padding(.vertical, 22)
                    .background(Color.white)
                    .clipShape(RoundedRectangle(cornerRadius: 16, style: .continuous))
            } else {
                ForEach(Array(model.records.prefix(5))) { record in
                    recordCard(record)
                }
            }
        }
    }

    private func recordCard(_ record: AttendanceRecord) -> some View {
        let success = record.status == "SUCCESS"
        let statusText = success ? "打卡成功"
            : (record.status == "OUTSIDE" ? "不在范围"
            : (record.status == "REJECTED_INTEGRITY" ? "环境异常"
            : (record.status == "INVALID_MEASUREMENT" ? "定位质量不足" : record.status)))
        let color = success ? Palette.success : Palette.warning
        return HStack(alignment: .top, spacing: 12) {
            Text(success ? "✓" : "!")
                .font(.system(size: 18, weight: .bold))
                .foregroundColor(.white)
                .frame(width: 34, height: 34)
                .background(color)
                .clipShape(Circle())
            VStack(alignment: .leading, spacing: 4) {
                Text(record.timeText)
                    .font(.system(size: 13, weight: .medium))
                    .foregroundColor(Palette.text)
                Text("\(record.userId) · \(record.officeName)")
                    .font(.system(size: 12))
                    .foregroundColor(Palette.textSecondary)
                Text("地址 " + record.address)
                    .font(.system(size: 12))
                    .foregroundColor(Palette.textSecondary)
                    .lineLimit(2)
            }
            Spacer(minLength: 4)
            VStack(alignment: .trailing, spacing: 4) {
                Text(statusText)
                    .font(.system(size: 13, weight: .semibold))
                    .foregroundColor(color)
                Text(String(format: "距办公点 %.3fm", record.distanceM))
                    .font(.system(size: 11))
                    .foregroundColor(Palette.textSecondary)
                Text(String(format: "范围 %.3fm", record.radiusM))
                    .font(.system(size: 11))
                    .foregroundColor(Palette.textSecondary)
            }
        }
        .padding(14)
        .background(Color.white)
        .clipShape(RoundedRectangle(cornerRadius: 16, style: .continuous))
    }

    private var rawLogSection: some View {
        VStack(alignment: .leading, spacing: 8) {
            Text("纯文本记录 · attendance.log")
                .font(.system(size: 13, weight: .medium))
                .foregroundColor(Palette.textSecondary)
            Text(model.rawLog)
                .font(.system(size: 11, design: .monospaced))
                .foregroundColor(Palette.textSecondary)
                .frame(maxWidth: .infinity, alignment: .leading)
                .padding(12)
                .background(Palette.card)
                .clipShape(RoundedRectangle(cornerRadius: 14, style: .continuous))
                .textSelection(.enabled)
        }
    }

    private var settingsCard: some View {
        VStack(alignment: .leading, spacing: 12) {
            HStack {
                Text("考勤设置")
                    .font(.system(size: 15, weight: .semibold))
                    .foregroundColor(Palette.text)
                Spacer()
                Button(action: { model.showSettings = false }) {
                    Text("收起")
                        .font(.system(size: 13))
                        .foregroundColor(Palette.primary)
                }
            }
            Text("办公地点 x 米范围内打卡成功；半径 x 为配置项，修改后点击保存生效。")
                .font(.system(size: 12))
                .foregroundColor(Palette.textSecondary)
            settingField("办公名称", text: $model.settings.officeName)
            settingNumberField("办公纬度", value: $model.settings.officeLat)
            settingNumberField("办公经度", value: $model.settings.officeLon)
            settingNumberField("范围 x(米)", value: $model.settings.radiusM)
            settingField("用户编号", text: $model.settings.userId)
            Toggle("以本次定位作为办公地点（测试范围内成功）", isOn: $model.settings.useCurrentAsOffice)
                .font(.system(size: 13))
                .toggleStyle(SwitchToggleStyle(tint: Palette.primary))
            Button(action: {
                let valid = model.settings.radiusM > 0 && !model.settings.officeName.isEmpty
                if valid {
                    model.settings.officeLat = min(90, max(-90, model.settings.officeLat))
                    model.settings.officeLon = min(180, max(-180, model.settings.officeLon))
                    model.saveSettings()
                    model.showSettings = false
                }
            }) {
                Text("保存设置")
                    .font(.system(size: 15, weight: .semibold))
                    .foregroundColor(.white)
                    .frame(maxWidth: .infinity)
                    .padding(.vertical, 12)
                    .background(Palette.primary)
                    .clipShape(RoundedRectangle(cornerRadius: 12, style: .continuous))
            }
        }
        .padding(16)
        .background(Color.white)
        .clipShape(RoundedRectangle(cornerRadius: 18, style: .continuous))
        .overlay(
            RoundedRectangle(cornerRadius: 18, style: .continuous)
                .stroke(Palette.divider, lineWidth: 1)
        )
    }

    private func settingField(_ title: String, text: Binding<String>) -> some View {
        HStack {
            Text(title).font(.system(size: 13)).foregroundColor(Palette.textSecondary)
            Spacer()
            TextField("", text: text)
                .multilineTextAlignment(.trailing)
                .font(.system(size: 13))
                .foregroundColor(Palette.text)
                .textInputAutocapitalization(.never)
                .autocorrectionDisabled()
        }
    }

    private func settingNumberField(_ title: String, value: Binding<Double>) -> some View {
        HStack {
            Text(title).font(.system(size: 13)).foregroundColor(Palette.textSecondary)
            Spacer()
            TextField("", value: value, formatter: Self.numberFormatter)
                .keyboardType(.decimalPad)
                .multilineTextAlignment(.trailing)
                .font(.system(size: 13))
                .foregroundColor(Palette.text)
        }
    }

    private static let numberFormatter: NumberFormatter = {
        let formatter = NumberFormatter()
        formatter.numberStyle = .decimal
        formatter.maximumFractionDigits = 6
        formatter.minimumFractionDigits = 0
        return formatter
    }()

    private var footer: some View {
        Text("LocationSDK · 考勤打卡 · 纯文本记录 attendance.log")
            .font(.system(size: 11))
            .foregroundColor(Palette.textTertiary)
            .frame(maxWidth: .infinity)
            .padding(.top, 6)
    }
}

// MARK: - Self-drawn mini map (mirrors Android MiniMapView / H5 canvas)

struct AttendanceMiniMapView: View {
    let office: GeoOrigin
    let radiusM: Double
    let user: GeoOrigin?

    var body: some View {
        Canvas { context, size in
            let w = size.width
            let h = size.height
            context.fill(Path(CGRect(x: 0, y: 0, width: w, height: h)),
                         with: .color(Color(hex: 0xDCE9FB)))

            // City blocks.
            let blocks: [(CGFloat, CGFloat, CGFloat, CGFloat, UInt)] = [
                (0.05, 0.08, 0.24, 0.26, 0xCDE5FF), (0.36, 0.06, 0.28, 0.22, 0xD9E7FF),
                (0.72, 0.10, 0.22, 0.24, 0xD6F1E0), (0.10, 0.66, 0.28, 0.24, 0xD6F1E0),
                (0.44, 0.70, 0.24, 0.20, 0xD9E7FF), (0.74, 0.62, 0.22, 0.26, 0xCDE5FF)
            ]
            for block in blocks {
                let rect = CGRect(x: block.0 * w, y: block.1 * h, width: block.2 * w, height: block.3 * h)
                context.fill(RoundedRectangle(cornerRadius: 6).path(in: rect), with: .color(Color(hex: block.4)))
            }

            // Roads.
            func road(_ points: [CGPoint], width: CGFloat, color: Color) {
                var path = Path()
                guard let first = points.first else { return }
                path.move(to: first)
                for point in points.dropFirst() { path.addLine(to: point) }
                context.stroke(path, with: .color(color), style: StrokeStyle(lineWidth: width, lineCap: .round))
            }
            road([CGPoint(x: 0, y: h * 0.46), CGPoint(x: w, y: h * 0.40)], width: 16, color: Color(hex: 0xD5E2F4))
            road([CGPoint(x: 0, y: h * 0.46), CGPoint(x: w, y: h * 0.40)], width: 10, color: .white)
            road([CGPoint(x: w * 0.30, y: 0), CGPoint(x: w * 0.34, y: h)], width: 14, color: Color(hex: 0xD5E2F4))
            road([CGPoint(x: w * 0.30, y: 0), CGPoint(x: w * 0.34, y: h)], width: 9, color: .white)
            road([CGPoint(x: w * 0.64, y: 0), CGPoint(x: w * 0.60, y: h)], width: 12, color: Color(hex: 0xF7FAFF))
            road([CGPoint(x: 0, y: h * 0.76), CGPoint(x: w, y: h * 0.72)], width: 12, color: Color(hex: 0xF7FAFF))

            let center = CGPoint(x: w * 0.42, y: h * 0.50)
            let radius = min(w, h) * 0.25

            // Office range circle.
            let circleRect = CGRect(x: center.x - radius, y: center.y - radius,
                                    width: radius * 2, height: radius * 2)
            context.fill(Path(ellipseIn: circleRect), with: .color(Color(hex: 0x1677FF, alpha: 0.14)))
            context.stroke(Path(ellipseIn: circleRect), with: .color(Color(hex: 0x1677FF, alpha: 0.75)),
                           lineWidth: 1.5)

            // Office marker.
            context.fill(Path(ellipseIn: CGRect(x: center.x - 6, y: center.y - 6, width: 12, height: 12)),
                         with: .color(Color(hex: 0x1677FF)))
            context.stroke(Path(ellipseIn: CGRect(x: center.x - 4, y: center.y - 4, width: 8, height: 8)),
                           with: .color(.white), lineWidth: 2)

            // User marker using local ENU offset relative to office.
            if let user = user {
                let dLat = user.latitude - office.latitude
                let dLon = user.longitude - office.longitude
                let north = dLat * 111319.49
                let east = dLon * 111319.49 * cos(office.latitude * .pi / 180.0)
                let metersPerPixel = max(radiusM, 20.0) / Double(radius)
                let px = center.x + CGFloat(east / metersPerPixel)
                let py = center.y - CGFloat(north / metersPerPixel)
                let clampedX = min(max(px, 14), w - 14)
                let clampedY = min(max(py, 14), h - 14)
                let point = CGPoint(x: clampedX, y: clampedY)
                let inside = hypot(east, north) <= radiusM
                let color = inside ? Color(hex: 0x00B42A) : Color(hex: 0xFF7D00)

                var line = Path()
                line.move(to: center)
                line.addLine(to: point)
                context.stroke(line, with: .color(color.opacity(0.75)),
                               style: StrokeStyle(lineWidth: 1.5, dash: [4, 4]))
                context.fill(Path(ellipseIn: CGRect(x: point.x - 10, y: point.y - 10, width: 20, height: 20)),
                             with: .color(color.opacity(0.22)))
                context.fill(Path(ellipseIn: CGRect(x: point.x - 5, y: point.y - 5, width: 10, height: 10)),
                             with: .color(color))
                context.stroke(Path(ellipseIn: CGRect(x: point.x - 4, y: point.y - 4, width: 8, height: 8)),
                               with: .color(.white), lineWidth: 2)
            }
        }
        .background(Color(hex: 0xDCE9FB))
    }
}

#if DEBUG
struct AttendanceView_Previews: PreviewProvider {
    static var previews: some View {
        AttendanceView()
    }
}
#endif