import SwiftUI
import UIKit
import CoreLocation

private extension Color {
    init(lsHex hex: UInt, alpha: Double = 1) {
        self.init(.sRGB,
                  red: Double((hex >> 16) & 0xFF) / 255.0,
                  green: Double((hex >> 8) & 0xFF) / 255.0,
                  blue: Double(hex & 0xFF) / 255.0,
                  opacity: alpha)
    }
}

/// 混编示例：SwiftUI 考勤页，由 Objective-C 的 MixedAppDelegate 通过
/// `MixedAttendanceBridge.makeRootViewController()` 创建并承载。
struct MixedAttendanceView: View {
    @StateObject private var model = MixedAttendanceModel()

    private let primary = Color(lsHex: 0x1677FF)
    private let bg = Color(lsHex: 0xF2F5F9)
    private let card = Color(lsHex: 0xF7F8FA)
    private let textStrong = Color(lsHex: 0x1D2129)
    private let textSecondary = Color(lsHex: 0x6B7785)
    private let textTertiary = Color(lsHex: 0xC9CDD4)
    private let divider = Color(lsHex: 0xE5E6EB)
    private let success = Color(lsHex: 0x00B42A)
    private let warning = Color(lsHex: 0xFF7D00)

    var body: some View {
        ZStack(alignment: .top) {
            bg.ignoresSafeArea()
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
            }
        }
        .preferredColorScheme(.light)
    }

    private var punchColor: Color {
        switch model.punchState {
        case "success": return success
        case "outside", "error": return warning
        default: return primary
        }
    }

    private var header: some View {
        VStack(alignment: .leading, spacing: 0) {
            HStack {
                Text("考勤打卡（OC+Swift 混编）")
                    .font(.system(size: 20, weight: .semibold))
                    .foregroundColor(.white)
                Spacer()
                Button(action: { model.showSettings.toggle() }) {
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

            Text("\(model.dateTitle) · \(model.settings.userId) · \(model.settings.officeName) · ObjC 服务")
                .font(.system(size: 12))
                .foregroundColor(.white.opacity(0.88))
                .padding(.horizontal, 20)
                .padding(.top, 6)

            Button(action: { model.punch() }) {
                ZStack {
                    Circle().fill(Color.white.opacity(0.18)).frame(width: 212, height: 212)
                    Circle().stroke(Color.white.opacity(0.55), lineWidth: 2).frame(width: 196, height: 196)
                    Circle().fill(Color.white).frame(width: 164, height: 164)
                        .shadow(color: Color.black.opacity(0.16), radius: 14, x: 0, y: 8)
                    VStack(spacing: 4) {
                        Text(model.clockText)
                            .font(.system(size: 40, weight: .bold, design: .rounded))
                            .foregroundColor(punchColor)
                        Text(model.punchHint)
                            .font(.system(size: 14, weight: .medium))
                            .foregroundColor(punchColor.opacity(0.86))
                    }
                }
            }
            .buttonStyle(.plain)
            .disabled(model.isPunching)
            .frame(maxWidth: .infinity)
            .padding(.top, 22)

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
            LinearGradient(colors: [Color(lsHex: 0x0B5FFF), Color(lsHex: 0x5AB6FF)],
                           startPoint: .topLeading, endPoint: .bottomTrailing)
                .ignoresSafeArea(edges: .top)
        )
    }

    private var sheet: some View {
        VStack(spacing: 18) {
            officeCard
            recordsSection
            rawLogSection
            if model.showSettings { settingsCard }
            Text("ObjC 服务 + SwiftUI 页面 · 纯文本记录 attendance.log")
                .font(.system(size: 11))
                .foregroundColor(textTertiary)
                .padding(.top, 6)
        }
        .padding(.horizontal, 16)
        .padding(.top, 18)
        .padding(.bottom, 30)
        .background(bg.clipShape(RoundedRectangle(cornerRadius: 26, style: .continuous)).ignoresSafeArea(edges: .bottom))
        .padding(.top, -28)
    }

    private var badgeText: String {
        if model.lastDistanceM == nil { return "待定位" }
        return model.inside ? "范围内" : "超出范围"
    }

    private var officeCard: some View {
        VStack(alignment: .leading, spacing: 12) {
            HStack {
                Text("办公地点").font(.system(size: 13)).foregroundColor(textSecondary)
                Spacer()
                Text(badgeText)
                    .font(.system(size: 12, weight: .medium))
                    .foregroundColor(model.inside ? success : (model.lastDistanceM == nil ? primary : warning))
                    .padding(.horizontal, 10)
                    .padding(.vertical, 4)
                    .background(Color(lsHex: 0xE8F3FF))
                    .clipShape(Capsule())
            }
            Text(model.settings.officeName)
                .font(.system(size: 18, weight: .semibold)).foregroundColor(textStrong)
            Text(String(format: "%.6f, %.6f", model.settings.officeLat, model.settings.officeLon))
                .font(.system(size: 12, design: .monospaced)).foregroundColor(textSecondary)

            ZStack {
                MixedMiniMapView(officeLat: model.settings.officeLat,
                                 officeLon: model.settings.officeLon,
                                 radiusM: model.settings.radiusM,
                                 user: model.lastPosition)
                    .frame(height: 170)
                    .clipShape(RoundedRectangle(cornerRadius: 14, style: .continuous))
                VStack {
                    HStack {
                        chip("定位示意")
                        Spacer()
                        chip(String(format: "范围 %.0f m", model.settings.radiusM))
                    }
                    Spacer()
                    HStack {
                        Spacer()
                        chip(model.lastDistanceM == nil ? "距办公点 --" : "当前距办公点 \(model.distanceText)")
                    }
                }
                .padding(10)
            }
            .frame(height: 170)

            HStack(alignment: .bottom) {
                VStack(alignment: .leading, spacing: 2) {
                    Text("当前距办公点").font(.system(size: 13)).foregroundColor(textSecondary)
                    Text(model.distanceText)
                        .font(.system(size: 30, weight: .bold, design: .rounded))
                        .foregroundColor(model.inside ? success : warning)
                }
                Spacer()
                Text(model.lastDistanceM == nil ? "等待定位" : (model.inside ? "范围内" : "超出范围"))
                    .font(.system(size: 12, weight: .medium)).foregroundColor(textSecondary)
                    .padding(.horizontal, 10).padding(.vertical, 5)
                    .background(card).clipShape(Capsule())
            }

            GeometryReader { geo in
                ZStack(alignment: .leading) {
                    Capsule().fill(divider)
                    Capsule().fill(model.inside ? success : warning)
                        .frame(width: max(8, geo.size.width * model.distanceFraction))
                }
            }
            .frame(height: 6)

            Text(model.addressLine).font(.system(size: 13)).foregroundColor(textSecondary).lineLimit(2)

            HStack {
                Button(action: { model.useLastAsOffice() }) {
                    Text("将上次定位设为办公地点").font(.system(size: 13, weight: .medium)).foregroundColor(primary)
                }
                Spacer()
                Button(action: { model.showSettings = true }) {
                    Text("修改范围 x").font(.system(size: 13, weight: .medium)).foregroundColor(primary)
                }
            }
        }
        .padding(16)
        .background(Color.white)
        .clipShape(RoundedRectangle(cornerRadius: 18, style: .continuous))
    }

    private func chip(_ text: String) -> some View {
        Text(text)
            .font(.system(size: 11, weight: .medium))
            .foregroundColor(textStrong)
            .padding(.horizontal, 9).padding(.vertical, 5)
            .background(Color.white.opacity(0.86))
            .clipShape(Capsule())
    }

    private var recordsSection: some View {
        VStack(alignment: .leading, spacing: 10) {
            HStack {
                Text("打卡记录").font(.system(size: 17, weight: .semibold)).foregroundColor(textStrong)
                Spacer()
                Text("\(model.records.count) 条").font(.system(size: 13)).foregroundColor(textSecondary)
            }
            if model.records.isEmpty {
                Text("暂无打卡记录")
                    .font(.system(size: 13)).foregroundColor(textTertiary)
                    .frame(maxWidth: .infinity).padding(.vertical, 22)
                    .background(Color.white).clipShape(RoundedRectangle(cornerRadius: 16, style: .continuous))
            } else {
                ForEach(Array(model.records.prefix(5))) { record in
                    recordCard(record)
                }
            }
        }
    }

    private func recordCard(_ record: MixedAttendanceRecord) -> some View {
        let ok = record.status == "SUCCESS"
        let color = ok ? success : warning
        return HStack(alignment: .top, spacing: 12) {
            Text(ok ? "✓" : "!")
                .font(.system(size: 18, weight: .bold)).foregroundColor(.white)
                .frame(width: 34, height: 34).background(color).clipShape(Circle())
            VStack(alignment: .leading, spacing: 4) {
                Text(record.timeText).font(.system(size: 13, weight: .medium)).foregroundColor(textStrong)
                Text("\(record.userId) · \(record.officeName)")
                    .font(.system(size: 12)).foregroundColor(textSecondary)
                Text("地址 " + record.address)
                    .font(.system(size: 12)).foregroundColor(textSecondary).lineLimit(2)
            }
            Spacer(minLength: 4)
            VStack(alignment: .trailing, spacing: 4) {
                Text(record.statusTitle).font(.system(size: 13, weight: .semibold)).foregroundColor(color)
                Text(String(format: "距办公点 %.3fm", record.distanceM))
                    .font(.system(size: 11)).foregroundColor(textSecondary)
                Text(String(format: "范围 %.3fm", record.radiusM))
                    .font(.system(size: 11)).foregroundColor(textSecondary)
            }
        }
        .padding(14)
        .background(Color.white)
        .clipShape(RoundedRectangle(cornerRadius: 16, style: .continuous))
    }

    private var rawLogSection: some View {
        VStack(alignment: .leading, spacing: 8) {
            Text("纯文本记录 · attendance.log")
                .font(.system(size: 13, weight: .medium)).foregroundColor(textSecondary)
            Text(model.rawLog)
                .font(.system(size: 11, design: .monospaced))
                .foregroundColor(textSecondary)
                .frame(maxWidth: .infinity, alignment: .leading)
                .padding(12)
                .background(card)
                .clipShape(RoundedRectangle(cornerRadius: 14, style: .continuous))
        }
    }

    private var settingsCard: some View {
        VStack(alignment: .leading, spacing: 12) {
            HStack {
                Text("考勤设置").font(.system(size: 15, weight: .semibold)).foregroundColor(textStrong)
                Spacer()
                Button(action: { model.showSettings = false }) {
                    Text("收起").font(.system(size: 13)).foregroundColor(primary)
                }
            }
            Text("办公地点 x 米范围内打卡成功；半径 x 为配置项，修改后点击保存生效。")
                .font(.system(size: 12)).foregroundColor(textSecondary)
            field("办公名称", text: $model.settings.officeName)
            numberField("办公纬度", value: $model.settings.officeLat)
            numberField("办公经度", value: $model.settings.officeLon)
            numberField("范围 x(米)", value: $model.settings.radiusM)
            field("用户编号", text: $model.settings.userId)
            Toggle("以本次定位作为办公地点（测试范围内成功）", isOn: $model.settings.useCurrentAsOffice)
                .font(.system(size: 13))
                .toggleStyle(SwitchToggleStyle(tint: primary))
            Button(action: {
                if model.settings.radiusM > 0 && !model.settings.officeName.isEmpty {
                    model.settings.officeLat = min(90, max(-90, model.settings.officeLat))
                    model.settings.officeLon = min(180, max(-180, model.settings.officeLon))
                    model.saveSettings()
                    model.showSettings = false
                }
            }) {
                Text("保存设置")
                    .font(.system(size: 15, weight: .semibold)).foregroundColor(.white)
                    .frame(maxWidth: .infinity).padding(.vertical, 12)
                    .background(primary)
                    .clipShape(RoundedRectangle(cornerRadius: 12, style: .continuous))
            }
        }
        .padding(16)
        .background(Color.white)
        .clipShape(RoundedRectangle(cornerRadius: 18, style: .continuous))
        .overlay(RoundedRectangle(cornerRadius: 18, style: .continuous).stroke(divider, lineWidth: 1))
    }

    private func field(_ title: String, text: Binding<String>) -> some View {
        HStack {
            Text(title).font(.system(size: 13)).foregroundColor(textSecondary)
            Spacer()
            TextField("", text: text)
                .multilineTextAlignment(.trailing)
                .font(.system(size: 13))
                .foregroundColor(textStrong)
                .textInputAutocapitalization(.never)
                .autocorrectionDisabled()
        }
    }

    private func numberField(_ title: String, value: Binding<Double>) -> some View {
        HStack {
            Text(title).font(.system(size: 13)).foregroundColor(textSecondary)
            Spacer()
            TextField("", value: value, formatter: Self.numberFormatter)
                .keyboardType(.decimalPad)
                .multilineTextAlignment(.trailing)
                .font(.system(size: 13))
                .foregroundColor(textStrong)
        }
    }

    private static let numberFormatter: NumberFormatter = {
        let formatter = NumberFormatter()
        formatter.numberStyle = .decimal
        formatter.maximumFractionDigits = 6
        formatter.minimumFractionDigits = 0
        return formatter
    }()
}

/// 自绘定位示意图（SwiftUI Canvas）。
struct MixedMiniMapView: View {
    let officeLat: Double
    let officeLon: Double
    let radiusM: Double
    let user: CLLocationCoordinate2D?

    var body: some View {
        Canvas { context, size in
            let w = size.width
            let h = size.height
            context.fill(Path(CGRect(x: 0, y: 0, width: w, height: h)), with: .color(Color(lsHex: 0xDCE9FB)))

            let blocks: [(CGFloat, CGFloat, CGFloat, CGFloat, UInt)] = [
                (0.05, 0.08, 0.24, 0.26, 0xCDE5FF), (0.36, 0.06, 0.28, 0.22, 0xD9E7FF),
                (0.72, 0.10, 0.22, 0.24, 0xD6F1E0), (0.10, 0.66, 0.28, 0.24, 0xD6F1E0),
                (0.44, 0.70, 0.24, 0.20, 0xD9E7FF), (0.74, 0.62, 0.22, 0.26, 0xCDE5FF)
            ]
            for block in blocks {
                let rect = CGRect(x: block.0 * w, y: block.1 * h, width: block.2 * w, height: block.3 * h)
                context.fill(RoundedRectangle(cornerRadius: 6).path(in: rect), with: .color(Color(lsHex: block.4)))
            }

            func road(_ points: [CGPoint], width: CGFloat, color: Color) {
                var path = Path()
                guard let first = points.first else { return }
                path.move(to: first)
                for point in points.dropFirst() { path.addLine(to: point) }
                context.stroke(path, with: .color(color), style: StrokeStyle(lineWidth: width, lineCap: .round))
            }
            road([CGPoint(x: 0, y: h * 0.46), CGPoint(x: w, y: h * 0.40)], width: 16, color: Color(lsHex: 0xD5E2F4))
            road([CGPoint(x: 0, y: h * 0.46), CGPoint(x: w, y: h * 0.40)], width: 10, color: .white)
            road([CGPoint(x: w * 0.30, y: 0), CGPoint(x: w * 0.34, y: h)], width: 14, color: Color(lsHex: 0xD5E2F4))
            road([CGPoint(x: w * 0.30, y: 0), CGPoint(x: w * 0.34, y: h)], width: 9, color: .white)
            road([CGPoint(x: w * 0.64, y: 0), CGPoint(x: w * 0.60, y: h)], width: 12, color: Color(lsHex: 0xF7FAFF))
            road([CGPoint(x: 0, y: h * 0.76), CGPoint(x: w, y: h * 0.72)], width: 12, color: Color(lsHex: 0xF7FAFF))

            let center = CGPoint(x: w * 0.42, y: h * 0.50)
            let radius = min(w, h) * 0.25
            let circleRect = CGRect(x: center.x - radius, y: center.y - radius, width: radius * 2, height: radius * 2)
            context.fill(Path(ellipseIn: circleRect), with: .color(Color(lsHex: 0x1677FF, alpha: 0.14)))
            context.stroke(Path(ellipseIn: circleRect), with: .color(Color(lsHex: 0x1677FF, alpha: 0.75)), lineWidth: 1.5)
            context.fill(Path(ellipseIn: CGRect(x: center.x - 6, y: center.y - 6, width: 12, height: 12)),
                         with: .color(Color(lsHex: 0x1677FF)))
            context.stroke(Path(ellipseIn: CGRect(x: center.x - 4, y: center.y - 4, width: 8, height: 8)),
                           with: .color(.white), lineWidth: 2)

            if let user = user {
                let north = (user.latitude - officeLat) * 111319.49
                let east = (user.longitude - officeLon) * 111319.49 * cos(officeLat * .pi / 180.0)
                let metersPerPixel = max(radiusM, 20.0) / Double(radius)
                let px = min(max(center.x + CGFloat(east / metersPerPixel), 14), w - 14)
                let py = min(max(center.y - CGFloat(north / metersPerPixel), 14), h - 14)
                let point = CGPoint(x: px, y: py)
                let color = hypot(east, north) <= radiusM ? Color(lsHex: 0x00B42A) : Color(lsHex: 0xFF7D00)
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
        .background(Color(lsHex: 0xDCE9FB))
    }
}