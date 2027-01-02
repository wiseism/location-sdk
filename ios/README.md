# iOS 绑定层

Swift 包装直接调用 `core/include/location_sdk/c_api.h`（纯 C ABI），不重复实现算法。

集成方式：宿主 Xcode 工程把 `core/` 源码与 `ios/LocationSDK` 加入 target，
在 Bridging Header 中 `#include <location_sdk/c_api.h>`，并把 `core/include`
加入 Header Search Paths；或通过 Swift Package 的 C target 暴露 `CLocationSDK`。

调用示例：

```swift
let engine = LocationEngine(origin: GeoOrigin(latitude: 31.8206, longitude: 117.2272, altitude: 30))
engine.addCircleFence(id: "office", centerEast: 0, centerNorth: 0, radius: 50)
if let est = engine.ingest(timestamp: Date().timeIntervalSince1970,
                           latitude: 31.8206, longitude: 117.2272, altitude: 30,
                           accuracy: 5, source: .gnss) {
    print(est.valid, est.accuracyM)
}
```

## 考勤打卡封装与 SwiftUI UI（对齐 Android / H5）

`LocationSDK.swift` 新增：

- `AttendanceConfig(office:radiusM:officeName:)`、`AttendancePunch(...)`（含
  `integrityFlags` / `trust`）、`AttendanceResult`（含 `integrity`）。
- `AttendanceService(config:).checkIn(punch)`，底层调用核心 C API
  `ls_attendance_check_in_ex(...)`（`core/include/location_sdk/c_api.h`），由 C++
  `AttendanceService` 完成围栏判定、异常点门控、设备完整性门控与纯文本记录生成。
- `AttendanceSupport.swift`：iOS 设备完整性检测（`sourceInformation` 模拟/外接定位源 +
  越狱路径）与共享逆地理管线（55 m 网格缓存、请求合并、1100 ms 令牌桶、30 s 失败抑制、
  1.5 s 超时；iOS 26+ 使用 MapKit `MKReverseGeocodingRequest`，低版本回退 `CLGeocoder`）。

`ios/AttendanceDemo/` 提供与 Android 端同布局同配色的 SwiftUI 考勤页：
蓝色渐变头部、212pt 大圆形时钟打卡按钮、办公地点卡片 + 自绘定位示意图、
距离进度条、当前定位地址、打卡记录卡片、纯文本记录 `attendance.log` 与可折叠
考勤设置（范围 x 可配置）。定位使用 `CoreLocation`，地址解析走共享
`AttendanceAddressResolver`（iOS 26+ MapKit `MKReverseGeocodingRequest`，低版本
`CLGeocoder` 回退），失败文案为 `暂未解析到街道地址（坐标 lat,lon）`；每次打卡追加一行
到沙盒 Documents 下的 `attendance.log`，末尾包含 `integrity=<flag>` 审计字段。

`ios/test/AttendanceSmoke.swift` 在 macOS host 上检查范围内成功（街道地址）、
范围外（坐标回退）与可配置半径 x 三种情况；`ios.yml` 同时用 iPhoneOS SDK
对 SwiftUI 页面做 typecheck 并上传 `ios_attendance_report.json`。

## 学习示例工程

- `ios/ObjectiveCDemo/`：**纯 Objective-C + UIKit** 考勤打卡示例（无 Swift），
  包含程序化 Auto Layout、`CAGradientLayer`、CoreGraphics 自绘地图/圆形按钮、
  OC 封装 C API（`ls_attendance_check_in_ex`）、`LSIntegrityChecker` 设备完整性检测、
  `LSAddressResolver` 逆地理管线（iOS 26+ `MKReverseGeocodingRequest`）、纯文本 `attendance.log`。
  详见 `ios/ObjectiveCDemo/README.md`。
- `ios/MixedDemo/`：**Objective-C + Swift 混编**考勤示例，演示两个方向：
  - Swift → Objective-C：通过 Bridging Header 在 SwiftUI 页面调用 OC 服务
    `LXMObjCAttendanceService`；
  - Objective-C → Swift：OC 的 `AppDelegate.m` 通过生成的 `MixedDemo-Swift.h`
    调用 Swift 的 `MixedAttendanceFormatter` 与 `MixedAttendanceBridge`（承载 SwiftUI 页面）。
  详见 `ios/MixedDemo/README.md`。

两者都在 `.github/workflows/ios.yml` 中做 iOS SDK 级类型检查，并在 macOS host
运行打卡 smoke tests（`ios_objc_attendance_report.json`、`ios_mixed_attendance_report.json`）。

## 统一对外 API（v0.3.0，Mars 风格）

- Swift：`LocationSdk.createClient(ClientConfig)` → `LocationClient`，统一
  `ingest` / `ingestNmea` / `ingestImu` / `addCircleFence` / `addPolygonFence` /
  `removeFence` / `geofenceState` / `pollEvents` / `reset` / `close`；
  `GeoPoint`（`GeoOrigin` 兼容别名）、`Vec2`、`LocationSample`、`ImuSample`、
  `FenceOptions`、`LocationEstimate` 为统一数据模型。
- Objective-C：`LSLocationSdk`、`LSLocationClient`、`LSLocationClientConfig`、
  `LSLocationSample`、`LSImuSample`、`LSVec2`、`LSFenceOptions`、
  `LSLocationEstimate`、`LSGeofenceEvent`，与 Swift/C++/Android/H5 语义一一对应。
- `AttendanceService` 接受 `AttendanceRequest`（旧 `AttendancePunch` 保留为类型别名）。
- 旧的 `LocationEngine` / `LSLocationEngine` 插件与低层 API 保持兼容。

详见 [../docs/unified_api.md](../docs/unified_api.md)。

## 可插拔算法（v0.3.0）

- Swift：`LocationEngine(origin:plugins:)` + `EnginePlugins`，`engine.activePlugins()`、
  `engine.isValid`、`LocationEngine.availableAlgorithms()`；未知插件返回无效引擎而非崩溃。
- Objective-C：`ios/ObjectiveCDemo/LSLocationEngine.h` 提供 `LSLocationEnginePlugins`、
  `LSLocationEngine`、`LSAlgorithmInfo`，支持 `availableAlgorithms`、`activePlugins`、
  `isValid` 与 `creationError`。
- `ios.yml` 在 Swift/ObjC smoke 中验证算法目录、五类插件切换、当前插件查询与未知插件拒绝。

详见 [../docs/plugins.md](../docs/plugins.md)。