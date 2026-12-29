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