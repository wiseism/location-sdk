# Objective-C + Swift 混编考勤示例

这个目录演示一个 target 内 **Objective-C 与 Swift 双向调用**的完整链路，适合对照学习：

```text
Objective-C AppDelegate.m
  ├─ 调用 Swift  MixedAttendanceFormatter（通过生成的 MixedDemo-Swift.h）
  └─ 调用 Swift  MixedAttendanceBridge.makeRootViewController()
         └─ 返回 SwiftUI 页面 MixedAttendanceView
                └─ Swift MixedAttendanceModel
                       └─ 调用 Objective-C LXMObjCAttendanceService（通过 Bridging Header）
                              └─ C API ls_attendance_check_in → C++ core
```

## 两个方向的关键规则

### 1. Swift 调用 Objective-C

- Objective-C 头文件 `ObjCAttendanceService.h` 在 `MixedDemo-Bridging-Header.h` 中 `#import`；
- Xcode 构建设置：`Objective-C Bridging Header = ios/MixedDemo/MixedDemo-Bridging-Header.h`；
- Swift 直接看到 `LXMObjCAttendanceConfig`、`LXMObjCAttendancePunch`、`LXMObjCAttendanceResult`、`LXMObjCAttendanceService`，
  `MixedAttendanceModel.swift` 中直接构造并调用 `service.checkIn(punch)`；
- CI 中用 `swiftc -import-objc-header .../MixedDemo-Bridging-Header.h` 模拟该桥接。

### 2. Objective-C 调用 Swift

- Swift 类加 `@objc(类名)` 并继承 `NSObject`，方法用 `@objc(selector:)` 明确导出选择器：
  - `MixedAttendanceFormatter`：`@objc(summaryWithStatus:distanceMeters:)`、`@objc(statusTitle:)`；
  - `MixedAttendanceBridge`：`@objc(makeRootViewController)` 返回 `UIViewController`（内部 `UIHostingController` 承载 SwiftUI 页面）；
- Swift 编译器生成 `MixedDemo-Swift.h`（Xcode 中 `Target name` 为 `MixedDemo`，Swift 自动生成 `MixedDemo-Swift.h`）；
- Objective-C 文件 `AppDelegate.m` 中 `#import "MixedDemo-Swift.h"`，然后直接创建 Swift 类、设置属性、调用方法；
- 注意 Swift 的 `@objc` 方法参数/返回值必须是 Objective-C 兼容类型（`NSObject` 子类、`String`/`NSString`、数值、`UIViewController` 等）。

## 文件说明

| 文件 | 语言 | 作用 |
|---|---|---|
| `ObjCAttendanceService.h/m` | Objective-C | 混编用 OC 考勤服务封装，调用 C API |
| `MixedDemo-Bridging-Header.h` | Objective-C Header | 把 OC 服务暴露给 Swift |
| `SwiftInterop.swift` | Swift | `MixedAttendanceFormatter` 与 `MixedAttendanceBridge`，导出给 OC |
| `MixedAttendanceModel.swift` | Swift | SwiftUI 状态模型，调用 OC `LXMObjCAttendanceService`，定位/逆地理编码/日志 |
| `MixedAttendanceView.swift` | Swift | 与 Android/H5 对齐的 SwiftUI 考勤页 |
| `AppDelegate.h/m` | Objective-C | 启动入口，调用 Swift formatter 与 bridge |
| `main.m` | Objective-C | `UIApplicationMain` 入口 |
| `Info.plist` | Plist | Bundle 配置与定位权限文案 |

## 在 Xcode 中创建混编 target

1. 新建 iOS App 工程，Language 选 **Objective-C**（或 Swift，均可混编），Product Name / Target 设为 `MixedDemo`，这样生成的头文件名为 `MixedDemo-Swift.h`。
2. 加入本目录全部 `.h/.m/.swift` 及 `core/` 源码（C++17），Header Search Paths 加 `core/include`，Other Linker Flags 加 `-lc++`。
3. `Build Settings` → `Objective-C Bridging Header` 设为 `ios/MixedDemo/MixedDemo-Bridging-Header.h`（按工程路径调整）；
   `Defines Module` = YES；确认 Swift 文件加入 target 的 `Compile Sources`。
4. 删除模板自带的 `SceneDelegate` / Storyboard 配置（或保留 `AppDelegate` 的 `window` 启动方式），使用本目录 `Info.plist` 的定位权限说明。
5. 编译时如提示找不到 `MixedDemo-Swift.h`，检查 Product Module Name 是否为 `MixedDemo`，并让 `AppDelegate.m` 所在目录能搜索到 DerivedSources（通常 `#import "MixedDemo-Swift.h"` 会自动生效）。

## CI 验证

`.github/workflows/ios.yml` 中：

- `Swift + Objective-C mixed demo typecheck (iOS)`：
  1. 用 iPhone 模拟器 SDK 编译全部 Swift 文件为 `libMixedDemo.dylib`，并 `-emit-objc-header-path build-mixed/MixedDemo-Swift.h`；
  2. 用 `clang -fsyntax-only` 检查 Objective-C 的 `AppDelegate.m` 能否正确 `#import "MixedDemo-Swift.h"` 并调用 Swift 类/方法；
- `Objective-C and mixed attendance smoke tests on macOS host`：
  在 macOS host 用 clang 编译 `ObjCAttendanceService.m`，再用 `swiftc -import-objc-header` 编译
  `SwiftInterop.swift` + `ios/test/MixedInteropSmoke.swift` 并链接运行，验证 Swift → OC 服务三组打卡用例与
  Swift formatter API，输出 `ios_mixed_attendance_report.json`。