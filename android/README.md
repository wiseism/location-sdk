# Android 绑定层

- `src/main/cpp/location_sdk_jni.cpp`：JNI 桥接，直接调用 `core/include/location_sdk/c_api.h`
- `src/main/cpp/CMakeLists.txt`：通过 `add_subdirectory` 复用 `core/` 静态库
- `src/main/java/com/locationsdk/LocationSdk.kt`：Kotlin API 包装

## 集成方式

宿主 Android 工程把 `core/` 与 `android/src/main/cpp` 一起交给 CMake（NDK），
并在宿主工程的 Gradle 版本目录中声明 AGP/Kotlin 版本；本仓库不固定工具链版本，
避免不同宿主工程冲突。

```kotlin
val engine = LocationEngine(originLat = 31.8206, originLon = 117.2272, originAlt = 30.0)
engine.addCircleFence("office", 0.0, 0.0, 50.0)
val est = engine.ingest(
    timestampS = System.currentTimeMillis() / 1000.0,
    lat = 31.8206, lon = 117.2272, alt = 30.0,
    accuracyM = 5.0, source = PositionSource.GNSS
)
engine.close()
```

权限、后台保活、厂商定位策略适配属于宿主 App 职责，不在核心库内处理。

## 可插拔算法（v0.2.0）

```kotlin
val engine = LocationEngine(
    originLat = 31.8206, originLon = 117.2272, originAlt = 30.0,
    plugins = EnginePlugins(
        outlier = "speed_gate",
        fusion = "weighted_mean",
        filter = "kalman_cv_fixed_q",
        pdr = "fixed_stride_pdr",
        geofence = "instant_geofence"
    )
)
val active = engine.activePlugins
val catalog = LocationEngine.availableAlgorithms()
```

旧的三参数/两参数构造仍使用 `EnginePlugins.default`（`hampel_speed_gate` /
`weighted_irls` / `kalman_cv` / `weinberg_pdr` / `hysteresis_sdf`）。未知插件名会在
构造时抛出 `IllegalArgumentException`，消息带原生 `ls_last_error()` 细节。
详见 [../docs/plugins.md](../docs/plugins.md)。