# 全平台统一对外 API（Mars 风格）

本仓库借鉴微信 Mars（`Tencent/mars`）的跨平台 SDK 组织方式：**核心能力只实现一次，
各端只保留薄封装，对外暴露语义、命名、生命周期和错误模型一致的模块化 API**。
Mars 用 `Mars` / `Stn` / `Xlog` 等模块做顶层入口、C++ 核心通过 JNI/Objective-C++/C ABI
被各端复用；本 SDK 对应拆成三个模块：

| Mars 模式 | 本 SDK 对应 | 职责 |
|---|---|---|
| `Mars` 顶层入口（统一的初始化/能力获取） | `LocationSdk` | 版本、最近错误、算法目录、默认插件、创建客户端与考勤服务 |
| 业务模块门面（如 `StnLogic` 的长短连接任务入口） | `LocationClient` | 定位输入、NMEA/IMU、电子围栏、事件队列、reset/close |
| 独立能力模块（如 `Xlog`） | `AttendanceService` | 基于办公地点和可配置半径的打卡判定与纯文本记录 |
| C++ 核心 + 各端薄封装 | `core/` + `android/` + `ios/` + `h5/` | 核心算法/C ABI 只写一次，绑定层不重复实现业务逻辑 |

与上一版相比，各端不再各自命名入口（`LocationEngine` / `LocationClient` / WASM `Engine`），
而是统一通过 `LocationSdk.createClient(config)` 创建客户端；原有 `LocationEngine` 与
C ABI 保留为底层/兼容接口。

## 1. 统一能力清单

### 1.1 `LocationSdk`（模块级静态入口）

| 语义 | C++ | C ABI | Android/Kotlin | iOS/Swift | iOS/ObjC | H5/TS |
|---|---|---|---|---|---|---|
| 版本 | `LocationSdk::version()` | `ls_version()` | `LocationSdk.version()` | `LocationSdk.version` | `+[LSLocationSdk version]` | `sdk.version()` |
| 最近错误 | C++ 抛异常 | `ls_last_error()` | `LocationSdk.lastError()` | `LocationSdk.lastError()` | `+[LSLocationSdk lastError]` | `sdk.lastError()` |
| 算法目录 | `LocationSdk::available_algorithms()` | `ls_algorithm_count/list` | `LocationSdk.availableAlgorithms()` | `LocationSdk.availableAlgorithms()` | `+[LSLocationSdk availableAlgorithms]` | `sdk.availableAlgorithms()` |
| 默认插件 | `LocationSdk::default_config()` | `ls_algorithm_default_name` | `LocationSdk.defaultPlugins()` | `LocationSdk.defaultPlugins()` | `+[LSLocationSdk defaultPlugins]` | `sdk.defaultPlugins()` |
| 创建定位客户端 | `LocationClient(config)` | `ls_engine_create_with_plugin_names` | `LocationSdk.createClient(config)` | `LocationSdk.createClient(config)` | `+[LSLocationSdk createClientWithConfig:]` | `sdk.createClient(config)` |
| 创建考勤服务 | `AttendanceService(config)` | `ls_attendance_check_in_ex` | `LocationSdk.createAttendanceService(config)` | `LocationSdk.createAttendanceService(config)` | `LSAttendanceService` | `sdk.createAttendanceService(config)` |

### 1.2 `LocationClient`

| 语义 | C++ | Android/Kotlin | iOS/Swift | iOS/ObjC | H5/TS |
|---|---|---|---|---|---|
| 有效性 | 构造成功即有效 | `isValid` | `isValid` | `isValid` | `isValid` |
| 当前插件 | `config()` | `activePlugins` | `activePlugins` | `activePlugins` | `activePlugins` |
| 重置 | `reset()` | `reset()` | `reset()` | `reset` | `reset()` |
| 关闭 | 析构 | `close()` | `close()` | `close` | `close()` |
| GNSS 输入 | `ingest(PositionMeasurement)` | `ingest(LocationSample)` | `ingest(LocationSample)` | `ingestSample:` | `ingest(LocationSample)` |
| NMEA 输入 | `ingest_nmea(line, t)` | `ingestNmea(line, t)` | `ingestNmea(line, timestampS:)` | `ingestNmea:timestampS:` | `ingestNmea(line, t)` |
| IMU 输入 | `ingest_imu(ImuSample)` | `ingestImu(ImuSample)` | `ingestImu(ImuSample)` | `ingestImu:` | `ingestImu(ImuSample)` |
| 圆形围栏 | `add_circle_fence(id, center, r, opts)` | `addCircleFence(id, center, r, opts)` | `addCircleFence(id:center:radiusM:options:)` | `addCircleFence:centerEast:centerNorth:radius:options:` | `addCircleFence(id, center, r, opts)` |
| 多边形围栏 | `add_polygon_fence(id, vertices, opts)` | `addPolygonFence(id, vertices, opts)` | `addPolygonFence(id:vertices:options:)` | `addPolygonFence:vertices:options:` | `addPolygonFence(id, vertices, opts)` |
| 删除围栏 | `remove_fence(id)` | `removeFence(id)` | `removeFence(id:)` | `removeFence:` | `removeFence(id)` |
| 围栏状态 | `geofence_state(id)` | `geofenceState(id)` | `geofenceState(id:)` | `geofenceState:` | `geofenceState(id)` |
| 拉取事件 | `poll_events(max)` | `pollEvents(maxEvents)` | `pollEvents(maxEvents:)` | `pollEvents:` | `pollEvents(maxEvents)` |

### 1.3 `AttendanceService`

各平台均采用 **配置 + 请求 → 结果** 的同一模型，不再各端拆出不同的原生函数：

```text
AttendanceConfig { office, radiusM = 50, officeName }
AttendanceRequest { userId, position, timestampS, timestampText,
                    accuracyM = 10, source = GNSS, trust = 1.0,
                    integrityFlags = 0, addressText }
AttendanceResult { success, status, reason, userId, timestamp, address,
                   officeName, distanceM, radiusM, accuracyM,
                   latitudeDeg, longitudeDeg, altitudeM, integrity, plainText }
```

## 2. 统一数据模型

| 类型 | 字段 / 约定 |
|---|---|
| 地理点 | `latitudeDeg`, `longitudeDeg`, `altitudeM`（默认 0） |
| 局部 2D 点 | `eastM`, `northM`（C++/C ABI 为 `Vec2{x,y}`） |
| 客户端配置 | `origin`, `plugins`（默认五类内置插件）, `enablePdr=false`, `fusionWindowS=0.75`, `gnssGapPdrAfterS=3.0` |
| 定位样本 | `timestampS`, `latitudeDeg`, `longitudeDeg`, `altitudeM=0`, `accuracyM`, `source=GNSS`, `trust=1.0` |
| 围栏选项 | `minDwellMs=0`, `exitGraceMs=0`, `enterMarginM=0`, `exitMarginM=0` |
| 定位结果 | `valid`, `timestampS`, `latitudeDeg`, `longitudeDeg`, `altitudeM`, `eastM`, `northM`, `velocityEastMps`, `velocityNorthMps`, `accuracyM`, `nis`, `accepted`, `outlierRejected`, `outlierReason`, `kalmanGated`, `pdrOnly`, `source` |
| 围栏事件 | `geofenceId`, `type`（1=ENTERED, 2=EXITED）, `timestampMs`, `eastM`, `northM`, `signedDistanceM`, `insideProbability`, `insideDurationMs` |
| 围栏状态 | `UNKNOWN=0`, `OUTSIDE=1`, `INSIDE=2`, `NOT_FOUND=-1` |

枚举值与 C ABI 完全一致：

- 算法类别：`OUTLIER=0, FUSION=1, FILTER=2, PDR=3, GEOFENCE=4`
- 定位来源：`UNKNOWN=0, GNSS=1, WIFI=2, CELL=3, BLUETOOTH=4, PDR=5, FUSED=6`
- 异常点原因：`NONE=0, NON_FINITE=1, INVALID_ACCURACY=2, IMPLIED_SPEED=3, JUMP=4, HAMPEL=5`

## 3. 命名约定与薄封装原则

- **C++ / C ABI**：`snake_case`（`ingest_nmea`、`add_circle_fence`、`poll_events`）。
- **Kotlin / Swift / TypeScript**：`camelCase`（`ingestNmea`、`addCircleFence`、`pollEvents`）。
- **Objective-C**：沿用平台习惯的 `LS` 前缀和选择器命名，能力与参数顺序与 Swift 一一对应。
- 各端封装只做三件事：参数校验与数据模型转换、调用 C ABI/核心、把结果映射为本地类型；
  **不在绑定层复制定位/围栏算法**。
- 绑定层只依赖 `core/include/location_sdk/c_api.h`，核心内部 C++ 头文件不进入移动端/Web 依赖。

## 4. 示例

### C++

```cpp
location_sdk::LocationClientConfig cfg;
cfg.origin = location_sdk::GeoPoint{31.8206, 117.2272, 30.0};
cfg.engine.filter_algorithm = "kalman_cv_fixed_q";
cfg.engine.geofence_algorithm = "instant_geofence";
location_sdk::LocationClient client(cfg);
client.add_circle_fence("office", location_sdk::Vec2{0.0, 0.0}, 50.0);
```

### Android / Kotlin

```kotlin
val sdk = LocationSdk
val client = sdk.createClient(
    ClientConfig(
        origin = GeoPoint(31.8206, 117.2272, 30.0),
        plugins = EnginePlugins(filter = "kalman_cv_fixed_q"),
        enablePdr = true
    )
) ?: error(sdk.lastError())
val estimate = client.ingest(
    LocationSample(timestampS = 0.0, latitudeDeg = 31.8206,
                   longitudeDeg = 117.2272, accuracyM = 5.0)
)
client.addCircleFence("office", Vec2(0.0, 0.0), 50.0)
val events = client.pollEvents(8)
client.close()
```

### iOS / Swift

```swift
let config = ClientConfig(origin: GeoPoint(latitudeDeg: 31.8206,
                                           longitudeDeg: 117.2272,
                                           altitudeM: 30.0),
                          plugins: EnginePlugins(filter: "kalman_cv_fixed_q"),
                          enablePdr: true)
guard let client = LocationSdk.createClient(config) else {
    print(LocationSdk.lastError())
    return
}
let sample = LocationSample(timestampS: 0, latitudeDeg: 31.8206,
                            longitudeDeg: 117.2272, accuracyM: 5.0)
_ = client.ingest(sample)
let events = client.pollEvents()
```

### iOS / Objective-C

```objc
LSLocationClientConfig *config = [[LSLocationClientConfig alloc]
    initWithOrigin:CLLocationCoordinate2DMake(31.8206, 117.2272)
            plugins:plugins
          enablePdr:YES
      fusionWindowS:0.75
    gnssGapPdrAfterS:3.0];
LSLocationClient *client = [LSLocationSdk createClientWithConfig:config];
LSLocationSample *sample = [[LSLocationSample alloc]
    initWithTimestampS:0 latitudeDeg:31.8206 longitudeDeg:117.2272
             altitudeM:30 accuracyM:5 source:1 trust:1];
LSLocationEstimate *estimate = [client ingestSample:sample];
```

### H5 / TypeScript

```ts
const sdk = await LocationSdk.load('/wasm/location_sdk.js');
const client = sdk.createClient({
  origin: { latitudeDeg: 31.8206, longitudeDeg: 117.2272, altitudeM: 30 },
  plugins: { filter: 'kalman_cv_fixed_q' },
  enablePdr: true,
});
if (!client) throw new Error(sdk.lastError());
client.addCircleFence('office', { eastM: 0, northM: 0 }, 50);
const estimate = client.ingest({
  timestampS: 0, latitudeDeg: 31.8206, longitudeDeg: 117.2272,
  accuracyM: 5.0,
});
const events = client.pollEvents();
client.close();
```

## 5. 生命周期与错误语义

| 场景 | 统一语义 |
|---|---|
| 未知插件名/非法配置 | C++ 抛 `std::invalid_argument`；C ABI 返回 `NULL` 并设置 `ls_last_error()`；Android/Swift/ObjC/H5 `createClient` 返回 `null`/`nil`，`lastError()` 包含具体插件名 |
| 创建后 | `isValid == true`；`activePlugins` 返回五类实际生效算法名 |
| `reset()` | 清空滤波/融合/PDR/围栏状态与未消费事件；围栏定义保留 |
| `removeFence()` | 删除指定围栏；重复调用返回 `false`/`NO` |
| `pollEvents(max)` | 最多返回 `max` 条事件并按 FIFO 消费；无事件时返回空 |
| `close()` | 释放原生句柄，之后 `isValid == false`，所有操作安全失败/返回空 |
| 非法输入 | 方法返回失败/空结果，不崩溃；C++ 传入非法 `PositionSource` 时核心返回错误 |

## 6. 兼容性与验证

- 旧的 `LocationEngine`（C++/Android/Swift/ObjC）与全部旧 C ABI 函数保持不变；
  新代码只是构建在其上的统一门面。旧的 `AttendancePunch` 在 Swift 中继续作为
  `AttendanceRequest` 的类型别名可用。
- `docs/plugins.md` 中的可插拔机制与扩展步骤仍然适用：插件选择通过
  `ClientConfig.plugins` / `EnginePlugins` 传入即可。
- 自动化覆盖：
  - `core/tests/test_unified_client.cpp`：C++ 门面完整流程与非法插件；
  - `android/src/test/java/com/locationsdk/NativeEngine.java` 与 `UnifiedApi.kt`：JNI 新原语与 Kotlin 统一 API 编译检查；
  - `ios/test/AttendanceSmoke.swift`、`ios/test/ObjCAttendanceSmoke.m`：Swift/ObjC 统一客户端；
  - `h5/test/smoke.cjs`：WASM 配置构造、事件批量拉取、NMEA/IMU 与结构化考勤结果。
