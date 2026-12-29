# 接口文档

## 1. 稳定 C ABI（`core/include/location_sdk/c_api.h`）

所有跨语言绑定只依赖此头文件（纯 C99 结构体 + 不透明句柄）。

### 生命周期

| 函数 | 说明 |
|---|---|
| `const char* ls_version(void)` | 返回版本字符串，如 `"0.1.0"` |
| `ls_engine* ls_engine_create(const ls_geo_point* origin)` | 以 `origin` 为局部 ENU 原点创建引擎；失败返回 `NULL` |
| `ls_engine* ls_engine_create_with_config(const ls_geo_point* origin, const ls_engine_config* config)` | 带配置创建；`fusion_window_s<=0` 取默认 0.75、`gnss_gap_pdr_after_s<=0` 取默认 3.0 |
| `void ls_engine_destroy(ls_engine*)` | 销毁，允许传 `NULL` |
| `void ls_engine_reset(ls_engine*)` | 清空滤波/融合/PDR/围栏状态 |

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

`location_sdk::LocationEngine`（`location_engine.hpp`）提供与 C ABI 等价但更完整的
C++ 接口（含 `ingest(NmeaSentence)`、`ingestImu`、RTS 平滑、直接访问各算法模块）。
C++ 类不跨 ABI 边界，仅限 C++ 宿主直接链接 `location_sdk::location_sdk` 使用。

## 3. Android（Kotlin）

`com.locationsdk.LocationEngine(originLat, originLon, originAlt)`：

- `addCircleFence(id, centerEastM, centerNorthM, radiusM, minDwellMs=0, exitGraceMs=0, enterMarginM=0.0, exitMarginM=0.0): Boolean`
- `addPolygonFence(id, coordinates: DoubleArray, ...): Boolean`（`[x0,y0,x1,y1,...]`）
- `geofenceState(id): Int`
- `ingest(timestampS, lat, lon, alt=0.0, accuracyM, source=PositionSource.GNSS, trust=1.0): LocationEstimate?`
- `pollEvent(): GeofenceEvent?`
- `close()` / `AutoCloseable`

JNI 符号位于 `NativeEngine`，库名 `location_sdk_jni`；不保留全局引用，线程安全由调用方保证。

## 4. iOS（Swift）

`LocationEngine(origin: GeoOrigin)`（`ios/LocationSDK/LocationSDK.swift`），方法
`addCircleFence`、`ingest(...) -> LocationEstimate?`、`pollEvents(maxEvents:) -> [GeofenceEvent]`；
模块通过 `CLocationSDK` modulemap 暴露 `c_api.h`。

## 5. H5 / Web

`h5/src/index.ts`：

```ts
const mod = await loadLocationSdk('/wasm/location_sdk.js');
const client = new LocationClient(mod, 31.8206, 117.2272, 30);
client.addCircleFence('office', 0, 0, 50);
const est = client.ingest(ts, lat, lon, alt, 5.0, 1);
const events = client.pollEvents();
client.close();
```

WASM 模块由 `emcmake cmake -S h5 -B build-h5 && cmake --build build-h5` 生成，导出
`createLocationSdkModule`，embind 类 `Engine` 与 `sdkVersion()`。

## 6. Python 参考实现

`python/location_sdk_ref/` 提供 `coordinates / kalman / fusion / geofence / metrics /
simulator / engine`，用于算法验证与离线回放（`tools/replay.py`），不通过 ctypes 绑定 C++，
以便对同一数学模型做独立交叉验证。