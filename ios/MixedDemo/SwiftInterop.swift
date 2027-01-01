import Foundation
#if canImport(UIKit)
import UIKit
import SwiftUI
#endif

/// 混编方向 Swift -> Objective-C：
/// 这里定义的 `@objc` 类会被 Swift 编译器写入 `MixedDemo-Swift.h`，
/// Objective-C 代码（如 MixedAppDelegate.m）可以直接 import 后调用。
@objc(MixedAttendanceFormatter)
public final class MixedAttendanceFormatter: NSObject {
    @objc public var prefix: String = "考勤"

    @objc public override init() {
        super.init()
    }

    @objc(summaryWithStatus:distanceMeters:)
    public func summary(status: String, distanceMeters: Double) -> String {
        let title = Self.statusTitle(status)
        return String(format: "%@ · %@ · 距办公点 %.1fm", prefix, title, distanceMeters)
    }

    @objc(statusTitle:)
    public static func statusTitle(_ status: String) -> String {
        switch status {
        case "SUCCESS": return "打卡成功"
        case "OUTSIDE": return "不在范围"
        case "REJECTED_INTEGRITY": return "环境异常"
        case "INVALID_MEASUREMENT": return "定位质量不足"
        case "INVALID_REQUEST": return "请求无效"
        case "INVALID_CONFIG": return "配置无效"
        default: return status
        }
    }
}

#if canImport(UIKit)
/// 混编方向 Objective-C -> Swift：
/// Objective-C 侧（MixedAppDelegate.m）创建本类并调用 `makeRootViewController`，
/// 拿到承载 SwiftUI 考勤页的 UIHostingController。
@objc(MixedAttendanceBridge)
public final class MixedAttendanceBridge: NSObject {
    @objc public override init() {
        super.init()
    }

    @objc(makeRootViewController)
    public func makeRootViewController() -> UIViewController {
        UIHostingController(rootView: MixedAttendanceView())
    }

    @objc(demoSummary)
    public static func demoSummary() -> String {
        let formatter = MixedAttendanceFormatter()
        return formatter.summary(status: "SUCCESS", distanceMeters: 10.0)
    }
}
#endif