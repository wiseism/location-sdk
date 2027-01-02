# 接口文档

## 1. 稳定 C ABI（`core/include/location_sdk/c_api.h`）

所有跨语言绑定只依赖此头文件（纯 C99 结构体 + 不透明句柄）。

### 生命周期与插件

| 函数 | 说明 |
|---|---|
| `const char* ls_version(void)` | 返回版本字符串，如 `"0.3.0"` |
| `const char* ls_last_error(void)` | 返回线程局部最近一次失败原因，成功创建后清空 |
| `int ls_algorithm_count(void)` | 已注册算法总数（五类合计） |
| `int ls_algorithm_list(ls_algorithm_info* out, int max_count)` | 写入算法描述符，返回写入条数 |
| `int ls_algorithm_exists(int category, const char* name)` | 类别（`LS_ALGORITHM_*` 0~4）下是否存在该名称 |
| `const char* ls_algorithm_default_name(int category)` | 该类别默认算法名（线程局部缓冲，无效类别返回 `NULL`） |
| `ls_engine* ls_engine_create(const ls_geo_point* origin)` | 以 `origin` 为局部 ENU 原点创建引擎（默认插件）；失败返回 `NULL` |
| `ls_engine* ls_engine_create_with_config(const ls_geo_point* origin, const ls_engine_config* config)` | 带配置创建；`fusion_window_s<=0` 取默认 0.75、`gnss_gap_pdr_after_s<=0` 取默认 3.0 |
| `ls_engine* ls_engine_create_with_plugin_names(origin, config, outlier, fusion, filter, pdr, geofence)` | 按名称选择五类插件；`NULL`/空字符串用默认，未知名称返回 `NULL` 并设置 `ls_last_error()` |
| `int ls_engine_plugin_name(const ls_engine* engine, int category, char* out, int out_size)` | 查询引擎当前生效的插件名；成功 1，失败 0 |
| `void ls_engine_destroy(ls_engine*)` | 销毁，允许传 `NULL` |
| `void ls_engine_reset(ls_engine*)` | 调用当前插件的 `reset()`，清空滤波/融合/PDR/围栏状态 |

`ls_algorithm_info`：`int category; char name[48]; char description[160]; int is_default;`。
`category` 取值：`LS_ALGORITHM_OUTLIER=0, FUSION=1, FILTER=2, PDR=3, GEOFENCE=4`。
内置算法名与扩展方式详见 [plugins.md](plugins.md)。

### 电子围栏

| 函数 | 返回值 |
|---|---|
| `ls_engine_add_circle_geofence(engine, id, center_m, radius_m, min_dwell_ms, exit_grace_ms, enter_margin_m, exit_margin_m)` | 成功 1，失败 0 |
| `ls_engine_add_polygon_geofence(engine, id, vertices_m, vertex_count, min_dwell_ms, exit_grace_ms, enter_margin_m, exit_margin_m)` | 成功 1，失败 0（至少 3 个顶点） |
| `ls_engine_remove_geofence(engine, id)` | 成功 1，不存在 0 |
| `ls_engine_geofence_state(const ls_engine*, id)` | `UNKNOWN=0` / `OUTSIDE=1` / `INSIDE=2` / `NOT_FOUND=-1` |
| `ls_engine_poll_geofence_events(engine, out_events, max_events)` | 写入的事件条数；事件 `type`: 1=ENTERED, 2=EXITED |

### 数据输入

```c
int ls_engine_ingest(ls_engine* e, double timestamp_s,
                     double latitude_deg, double longitude_deg, double altitude_m,
                     double horizontal_accuracy_m, int source, double trust,
                     ls_estimate* out);
int ls_engine_ingest_nmea(ls_engine* e, const char* nmea_line, double timestamp_s, ls_estimate* out);
int ls_engine_ingest_imu(ls_engine* e, double timestamp_s,
                         double ax, double ay, double az,
                         double gx, double gy, double gz, ls_estimate* out);
```

- `source`：`LS_SOURCE_UNKNOWN=0, GNSS=1, WIFI=2, CELL=3, BLUETOOTH=4, PDR=5, FUSED=6`。
- `trust`：来源可信度 $[0,1]$，GNSS 默认 1.0。
- `out` 可为 `NULL`；返回值 1 表示调用完成（即使样本被判为异常点，查看 `out->outlier_rejected`），
  0 表示参数非法。

### 输出结构

`ls_estimate`：`valid, timestamp_s, geo{latitude_deg,longitude_deg,altitude_m}, east_m, north_m,
velocity_east_mps, velocity_north_mps, accuracy_m, nis, measurement_accepted,
outlier_rejected, outlier_reason, kalman_gated, pdr_only, source`。

`outlier_reason`：`NONE=0, NON_FINITE=1, INVALID_ACCURACY=2, IMPLIED_SPEED=3, JUMP=4, HAMPEL=5`。

`ls_geofence_event`：`geofence_id[64], type, timestamp_ms, east_m, north_m,
signed_distance_m, inside_probability, inside_duration_ms`。

## 2. C++ API

除旧版 `location_engine.hpp` 外，`location_client.hpp` 提供统一对外门面：

- `LocationSdk::version()` / `available_algorithms()` / `default_algorithm_name()` / `default_config()`
- `LocationClientConfig { origin, engine }`
- `LocationClient(config)`：`reset()`、`ingest`、`ingest_nmea`、`ingest_imu`、
  `add_circle_fence`、`add_polygon_fence`、`remove_fence`、`has_fence`、`geofence_state`、
  `poll_events(max_events)`
- `FenceOptions { min_dwell_ms, exit_grace_ms, enter_margin_m, exit_margin_m }`

`location_sdk::LocationEngine`（`location_engine.hpp`）继续提供与 C ABI 等价但更完整的
C++ 接口（含 `ingest(NmeaSentence)`、`ingestImu`、RTS 平滑、直接访问各算法插件接口）。
`EngineConfig` 新增五个插件名字段（`outlier_algorithm` / `fusion_algorithm` /
`filter_algorithm` / `pdr_algorithm` / `geofence_algorithm`），空字符串取默认，
未知名称构造函数抛 `std::invalid_argument`。C++ 宿主可用
`AlgorithmRegistry::instance().register_*()` 注册自定义插件。
C++ 类不跨 ABI 边界，仅限 C++ 宿主直接链接 `location_sdk::location_sdk` 使用。
统一 API 与各端对照见 [unified_api.md](unified_api.md)。

## 3. Android（Kotlin）

统一入口（`UnifiedApi.kt`）：

- `LocationSdk.version()` / `lastError()` / `availableAlgorithms()` / `defaultPlugins()`
- `LocationSdk.createClient(ClientConfig): LocationClient?`：未知插件返回 `null`，通过 `LocationSdk.lastError()` 获取原因
- `LocationClient`：`isValid`、`activePlugins`、`reset()`、`ingest(LocationSample)`、`ingestNmea`、
  `ingestImu`、`addCircleFence(id, center: Vec2, radiusM, options)`、`addPolygonFence`、`removeFence`、
  `geofenceState`、`pollEvents(maxEvents)`、`close()`
- `LocationSdk.createAttendanceService(AttendanceConfig).checkIn(AttendanceRequest): AttendanceResult?`

低层 `com.locationsdk.LocationEngine(originLat, originLon, originAlt=0.0, plugins=EnginePlugins.default)`：
`activePlugins`、`LocationEngine.availableAlgorithms()`、`addCircleFence`、`addPolygonFence`、
`geofenceState`、`ingest`、`pollEvent()`、`reset()`、`close()`。旧构造
`LocationEngine(lat, lon)` 仍使用默认插件；未知插件名抛 `IllegalArgumentException`，
消息含 `ls_last_error()`。

JNI 符号位于 `NativeEngine`，库名 `location_sdk_jni`；不保留全局引用，线程安全由调用方保证。

## 4. iOS（Swift / Objective-C）

Swift 统一入口：`LocationSdk.createClient(ClientConfig)` → `LocationClient`（`isValid`、
`activePlugins`、`ingest`、`ingestNmea`、`ingestImu`、`addCircleFence(id:center:radiusM:options:)`、
`addPolygonFence(id:vertices:options:)`、`removeFence`、`geofenceState`、`pollEvents(maxEvents:)`、
`reset`、`close`）；数据结构 `GeoPoint`（`GeoOrigin` 兼容别名）、`Vec2`、`LocationSample`、
`ImuSample`、`FenceOptions`、`LocationEstimate`、`GeofenceState`。`AttendanceService`
接受 `AttendanceRequest`（旧名 `AttendancePunch` 仍可用）。

旧版 `LocationEngine` 继续可用，并新增与统一 API 对应的 `reset`、`addPolygonFence`、
`removeFence`、`geofenceState`、`ingestNmea`、`ingestImu`、`close`。
模块通过 `CLocationSDK` modulemap 暴露 `c_api.h`。

纯 Objective-C 见 `ios/ObjectiveCDemo/LSLocationEngine.h`：新增
`LSLocationSdk`、`LSLocationClient`、`LSLocationClientConfig`、`LSLocationSample`、
`LSImuSample`、`LSVec2`、`LSFenceOptions`、`LSLocationEstimate`、`LSGeofenceEvent`，
并在 `LSLocationEngine` 上补齐 ingest/围栏/reset/close 操作；未知插件创建失败时
`isValid == NO`，`creationError` 包含具体插件名。

## 5. H5 / Web

`h5/src/index.ts` 提供统一入口：

```ts
import { LocationSdk } from './index';

const sdk = await LocationSdk.load('/wasm/location_sdk.js');
const client = sdk.createClient({
  origin: { latitudeDeg: 31.8206, longitudeDeg: 117.2272, altitudeM: 30 },
  plugins: { filter: 'kalman_cv_fixed_q', geofence: 'instant_geofence' },
  enablePdr: true,
});
if (!client) throw new Error(sdk.lastError());
client.addCircleFence('office', { eastM: 0, northM: 0 }, 50);
const est = client.ingest({
  timestampS: 0, latitudeDeg: 31.8206, longitudeDeg: 117.2272, accuracyM: 5.0,
});
const events = client.pollEvents();
const attendance = sdk.createAttendanceService({
  office: { latitudeDeg: 31.8206, longitudeDeg: 117.2272, altitudeM: 30 },
  radiusM: 50,
  officeName: 'Hefei HQ',
}).checkIn({
  userId: 'U1001',
  position: { latitudeDeg: 31.8206, longitudeDeg: 117.2272, altitudeM: 30 },
  timestampS: 1700000000,
  addressText: '安徽省合肥市蜀山区黄山路1号',
});
client.close();
```

WASM 模块由 `emcmake cmake -S h5 -B build-h5 && cmake --build build-h5` 生成，
embind 类 `Engine`（3 参数默认插件 / 8 参数插件选择 / 11 参数完整配置），以及
`valid()`、`reset()`、`removeFence()`、`ingestNmea()`、`ingestImu()`、
`sdkVersion()`、`lastError()`、`algorithmCatalog()`、`defaultPlugins()`、
`attendanceCheckIn()`、`attendanceCheckInResult()`。

## 6. Python 参考实现

`python/location_sdk_ref/` 提供 `coordinates / kalman / fusion / geofence / metrics /
simulator / engine`，用于算法验证与离线回放（`tools/replay.py`），不通过 ctypes 绑定 C++，
以便对同一数学模型做独立交叉验证。