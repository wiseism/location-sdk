# Android 绑定层

- `src/main/cpp/location_sdk_jni.cpp`：JNI 桥接，直接调用 `core/include/location_sdk/c_api.h`
- `src/main/cpp/CMakeLists.txt`：通过 `add_subdirectory` 复用 `core/` 静态库
- `src/main/java/com/locationsdk/LocationSdk.kt`：Kotlin 低层 API 包装
- `src/main/java/com/locationsdk/UnifiedApi.kt`：全平台统一对外 API（`LocationSdk` / `LocationClient` / `AttendanceService`）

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

## 统一对外 API（v0.3.0，Mars 风格）

```kotlin
val client = LocationSdk.createClient(
    ClientConfig(
        origin = GeoPoint(31.8206, 117.2272, 30.0),
        plugins = EnginePlugins(filter = "kalman_cv_fixed_q", geofence = "instant_geofence"),
        enablePdr = true
    )
) ?: error(LocationSdk.lastError())
client.addCircleFence("office", Vec2(0.0, 0.0), 50.0)
val est = client.ingest(
    LocationSample(timestampS = 0.0, latitudeDeg = 31.8206,
                   longitudeDeg = 117.2272, accuracyM = 5.0)
)
val events = client.pollEvents(8)
val attendance = LocationSdk.createAttendanceService(
    AttendanceConfig(GeoPoint(31.8206, 117.2272, 30.0), 50.0, "Hefei HQ")
).checkIn(
    AttendanceRequest("U1001", GeoPoint(31.8206, 117.2272, 30.0), 1700000000.0)
)
client.close()
```

详见 [../docs/unified_api.md](../docs/unified_api.md)。

## 可插拔算法（v0.3.0）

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