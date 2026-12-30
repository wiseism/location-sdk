# Objective-C 考勤打卡示例（纯 OC）

这个目录是一个不依赖 Swift 的纯 Objective-C UIKit 示例，用来学习：

- Objective-C 类、属性、指定初始化器（`NS_DESIGNATED_INITIALIZER` / `NS_UNAVAILABLE`）、ARC；
- UIKit 纯代码布局（`UIScrollView` + Auto Layout + `UIStackView`），不依赖 Storyboard；
- `CAGradientLayer` 渐变头部、`UIBezierPath` / `CoreGraphics` 自绘定位示意图与圆形打卡按钮；
- 纯 Objective-C 调用 C API（`AttendanceService.m` → `ls_attendance_check_in`），把 C 结构体转换成 OC 对象；
- `CoreLocation`（`CLLocationManager` + `CLGeocoder` 中文逆地理编码）与权限回调；
- 纯文本日志 `Documents/attendance.log` 的追加、读取与最近记录展示；
- 键盘/表单设置（办公地点、半径 x 米、用户编号）和 `NSUserDefaults` 持久化。

## 文件说明

| 文件 | 作用 |
|---|---|
| `main.m` | `UIApplicationMain` 入口 |
| `AppDelegate.h/m` | 创建 `UIWindow` 并设置根控制器 |
| `AttendanceViewController.h/m` | 主页面：头部、办公卡片、定位示意图、进度条、地址、记录、日志、设置面板、定位与打卡逻辑 |
| `AttendancePunchButton.h/m` | 212pt 圆形时钟打卡按钮（`UIControl` 子类 + `drawRect:`） |
| `AttendanceMiniMapView.h/m` | 自绘地图（街区、道路、范围圆、办公点、用户点/虚线） |
| `AttendanceService.h/m` | OC 封装 `ls_attendance_check_in`：配置、请求、结果对象 |
| `AttendanceLogStore.h/m` | 纯文本 `attendance.log` 存储 |
| `AttendanceTheme.h` | 颜色常量与十六进制转 `UIColor` 辅助函数 |
| `Info.plist` | Bundle 配置与 `NSLocationWhenInUseUsageDescription` 定位权限文案 |

## 在 Xcode 中运行

1. 新建 iOS App 工程，Language 选 **Objective-C**，Interface 选 **Storyboard** 或 **None** 均可；把本目录 `.h/.m` 加入 target，删除模板生成的 `ViewController` / `Main.storyboard` 引用，保留 `main.m` 与 `AppDelegate`。
2. 把 `Info.plist` 的 `NSLocationWhenInUseUsageDescription` 加进工程 Info（或直接用本目录 `Info.plist`）。
3. 将仓库根目录 `core/` 源码加入 target（C++17），Header Search Paths 加入 `$(SRCROOT)/core/include`（按实际路径调整），Other Linker Flags 保留 `-lc++`；或在 `Build Phases` 链接 `core` 静态库。
4. 真机/模拟器运行后，点「设置」可配置办公地点经纬度、范围 x 米、用户编号。

## CI 验证

`.github/workflows/ios.yml` 中：

- `Objective-C attendance demo typecheck (iOS)`：用 iPhoneOS SDK 对全部 UIKit 源码做 `clang -fsyntax-only`；
- `Objective-C and mixed attendance smoke tests on macOS host`：在 macOS host 编译
  `AttendanceService.m` + `AttendanceLogStore.m` + `ios/test/ObjCAttendanceSmoke.m`
  链接 `liblocation_sdk.a` 运行，校验范围内成功（中文街道地址）、范围外（坐标回退）、
  可配置半径 x 与日志存储，并输出 `ios_objc_attendance_report.json`。