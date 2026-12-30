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

- `AttendanceConfig(office:radiusM:officeName:)`、`AttendancePunch(...)`、
  `AttendanceResult`。
- `AttendanceService(config:).checkIn(punch)`，底层调用核心 C API
  `ls_attendance_check_in(...)`（`core/include/location_sdk/c_api.h`），由 C++
  `AttendanceService` 完成围栏判定、异常点门控与纯文本记录生成。

`ios/AttendanceDemo/` 提供与 Android 端同布局同配色的 SwiftUI 考勤页：
蓝色渐变头部、212pt 大圆形时钟打卡按钮、办公地点卡片 + 自绘定位示意图、
距离进度条、当前定位地址、打卡记录卡片、纯文本记录 `attendance.log` 与可折叠
考勤设置（范围 x 可配置）。定位使用 `CoreLocation`，地址解析使用 `CLGeocoder`
（反向地理编码），失败回退为坐标文本；每次打卡追加一行到沙盒 Documents 下的
`attendance.log`。

`ios/test/AttendanceSmoke.swift` 在 macOS host 上检查范围内成功（街道地址）、
范围外（坐标回退）与可配置半径 x 三种情况；`ios.yml` 同时用 iPhoneOS SDK
对 SwiftUI 页面做 typecheck 并上传 `ios_attendance_report.json`。