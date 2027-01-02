# Location SDK 必补能力设计文档（v0.4.0）

## 1. 背景与目标

对照 2027 年国内外定位 SDK 竞品（高德/腾讯/百度/华为定位、Mapbox/Radar/NextNav/Point One 等）
在上一轮分析中归纳出六项“必须先补的能力”：

1. 防作弊证据链：mock/虚拟定位、开发者选项、USB 调试、模拟器、Root/Hook、VPN/代理、设备时钟异常，GNSS/Wi‑Fi/IMU 多源一致性，服务端签名审计。
2. 室内与楼层：在 PDR 之外补气压计楼层、地磁/Wi‑Fi/BLE 指纹插件接口、室内地图/POI 接入协议。
3. 网络定位兜底插件：Wi‑Fi/基站数据可接系统定位、第三方网络定位或客户自有数据，作为可替换插件而非写死。
4. 高精度插件接口：RTK/NRTK/PPP‑RTK 差分服务抽象为 `correction` 插件，兼容千寻/六分/Point One 等服务。
5. 云端可选能力：服务端多边形围栏评估、地点访问检测、行程/ETA、事件签名、审计日志等可选产品化能力。
6. 合规与产品化：隐私权限流程、数据最小化、PIPL/GDPR、Maven/CocoaPods/SPM/npm 分发、版本兼容、真机/真轨迹回归、SLA 和文档 Demo。

本文档是这六项能力的总体设计；`docs/must-have-capabilities-tasks.md` 记录拆分后的
任务与状态，`docs/must-have-capabilities-runbook.md` 给出接入、验证、排障与发布操作。
v0.4.0 先落地“核心插件契约 + 5 个新类别 + 内置可运行实现 + C ABI 扩展 + 核心测试”；
P1 已继续补齐运行时重配置、气压校准、指纹插件、室内地图/POI 协议、多源一致性检查、RTK
质量映射、证据链签名回执、可信服务器时间票据、云端围栏/地点访问/ETA/审计服务，并把新
能力暴露到 C ABI、H5、Android 与 Swift 统一 API。真实设备系统检测器/厂商差分协议/生产
分发与合规材料仍按任务清单中的 `[~]`/`[ ]` 项由宿主或产品化流程完成。

## 2. 设计原则

- **核心只写一次**：算法与策略仍在 `core/` 用 C++17 实现，Android/iOS/H5 通过 C ABI 复用。
- **一切可插拔**：新能力同样注册到 `AlgorithmRegistry`，按名称选择，支持运行时发现、
  默认降级、C++ 自定义插件注册。
- **默认兼容**：新类别默认插件均为 pass-through/严格兼容语义，不改变 v0.3.0 既有数值结果。
- **核心不绑死外部服务**：RTK/NRTK 服务、Wi‑Fi/基站数据源、指纹库、云端围栏都通过契约接入，
  核心不内置厂商 SDK、不直接发起网络请求。
- **证据可审计**：反作弊输出同时包含观测标志、阻断标志、原因与启发式风险分；云端签名审计可选。
- **隐私最小化**：核心默认本地计算；云端能力默认关闭；只上传评估所需最小字段。

## 3. 架构总览

```
                     ┌──────────────────────────────────────────────┐
 原始位置测量 ──────▶│ CorrectionAlgorithm (高精度/差分修正)         │
                     └──────────────────┬───────────────────────────┘
                                        ▼
                     ┌──────────────────────────────────────────────┐
 环境/气压计采样 ───▶│ SourcePolicyAlgorithm (网络兜底/来源策略)      │
                     └──────────────────┬───────────────────────────┘
                                        ▼
   Outlier ──▶ Fusion ──▶ Kalman Filter ──▶ Estimate + Geofence (+PDR)
                                        │
 气压/室内采样 ─────▶ IndoorAlgorithm ──┴──▶ IndoorState (楼层/室内置信度)
                                        │
 设备/一致性信号 ───▶ IntegrityAlgorithm ──▶ IntegrityDecision ──▶ AttendanceResult
                                        │
 围栏/位置/完整性 ──▶ CloudFenceVerifier (可选) ──▶ 云端评估/签名审计
```

数据流顺序说明：

1. `LocationEngine::ingest` 先调用 `correction_` 对测量做 ENU 偏移/精度缩放（默认直通）。
2. 再调用 `source_policy_` 判断来源是否接纳、是否按 GNSS 失锁时长缩放 trust/accuracy
   （默认 `strict_source_policy` 全部接纳且不缩放，保持旧行为）。
3. 修正后的测量进入原有 outlier → fusion → Kalman → geofence/PDR 主链路。
4. `LocationEngine::ingest_environment` 把气压计/环境采样交给 `indoor_`，返回
   `IndoorState`（楼层、相对高度、室内提示置信度），与位置主链路解耦。
5. `AttendanceService::check_in` 创建 `integrity_` 插件评估 `IntegritySignals`，
   得到是否允许、阻断原因、观测/阻断标志与风险分，再进入原有围栏内判定。
6. `LocationClient` 可持有可选 `CloudFenceVerifier`；未配置时 `verify_fence_cloud` 返回
   `kDisabled`，不影响本地定位与围栏。

## 4. 插件契约（9 类）

`AlgorithmCategory` 在原有 5 类后追加 4 类，C 枚举对应 `LS_ALGORITHM_*`：

| 类别 | 枚举值 | 接口 | 配置 | 内置实现（默认加粗） | 状态 |
|---|---|---|---|---|---|
| outlier | 0 | `OutlierAlgorithm` | `OutlierConfig` | **hampel_speed_gate** / speed_gate | 已有 |
| fusion | 1 | `FusionAlgorithm` | `FusionConfig` | **weighted_irls** / weighted_mean | 已有 |
| filter | 2 | `FilterAlgorithm` | `KalmanConfig` | **kalman_cv** / kalman_cv_fixed_q | 已有 |
| pdr | 3 | `PdrAlgorithm` | `PdrConfig` | **weinberg_pdr** / fixed_stride_pdr | 已有 |
| geofence | 4 | `GeofenceAlgorithm` | `GeofenceConfig` | **hysteresis_sdf** / instant_geofence | 已有 |
| correction | 5 | `CorrectionAlgorithm` | `CorrectionConfig` | **pass_through_correction** / enu_bias_correction | v0.4.0 |
| source_policy | 6 | `SourcePolicyAlgorithm` | `SourcePolicyConfig` | **strict_source_policy** / network_fallback_policy | v0.4.0 |
| indoor | 7 | `IndoorAlgorithm` | `IndoorConfig` | **pass_through_indoor** / barometric_floor_indoor / fingerprint_indoor | v0.4.0 |
| integrity | 8 | `IntegrityAlgorithm` | `IntegrityConfig` | **rule_based_integrity** / strict_integrity | v0.4.0 |

### 4.1 correction（高精度差分插件）

- 头文件：`core/include/location_sdk/correction.hpp`。
- 契约：`CorrectionAlgorithm::correct(const PositionMeasurement& input, const GeoPoint& origin,
  PositionMeasurement* output, CorrectionOutcome* outcome) const`。
- `CorrectionConfig`：`east_offset_m`、`north_offset_m`、`up_offset_m`、`accuracy_scale`。
  偏移在本地 ENU 切平面应用；`accuracy_scale` 乘到 `horizontal_accuracy_m`（如 RTK fixed 取 0.2）。
- `PassThroughCorrection`：原样输出，默认。
- `EnuBiasCorrection`：把配置偏移加到本地坐标再反算 WGS‑84，配置非法时 fail-open 保留原测量。
- 真实千寻/六分/Point One 接入方式：实现 `CorrectionAlgorithm`，在 `correct` 内读取外部差分
  服务当前 fix 对应的 ENU/测站偏移并填充 `CorrectionOutcome`，在创建引擎前通过
  `AlgorithmRegistry::register_correction` 注册，再用 `EngineConfig::correction_algorithm` 选择。
  核心不依赖任何厂商网络 SDK，也不需要为每个厂商改引擎链路。
- P1 扩展：`CorrectionAlgorithm::update_config` 支持运行时更新偏移与 `accuracy_scale`
  （`LocationEngine::update_correction_config`、C ABI `ls_engine_set_correction`、各端
  `setCorrection`）。新增 `RtkFixQuality` 与 `rtk_accuracy_scale`（fixed=0.5、
  float/differential=0.8、single/none=1.0），适配层可据差分服务质量动态设置
  `CorrectionConfig::accuracy_scale`；C ABI 对应 `ls_rtk_accuracy_scale`。

### 4.2 source_policy（网络定位兜底插件）

- 头文件：`core/include/location_sdk/source_policy.hpp`。
- 契约：`evaluate(const SourcePolicyInput&) const -> SourcePolicyDecision`。
- 输入包含：时间戳、来源（GNSS/Wi‑Fi/Cell/BLE/PDR/Fused/Unknown）、精度、trust、
  是否已有 GNSS 定位、GNSS 失锁时长。
- 输出：`accept`、`trust_scale`、`accuracy_scale`、`reason`。
- `StrictSourcePolicy`：默认，全部接纳且不缩放，保持旧行为。
- `NetworkFallbackPolicy`：对 Wi‑Fi/Cell/BLE，当无 GNSS 或 `gnss_age_s >= fallback_after_s`
  时按 `network_trust_scale`/`network_accuracy_scale` 缩放；`allow_network_sources=false`
  时直接拒绝网络来源（reason `network_source_disabled`）；有新鲜 GNSS 时按原值接纳
  （reason `gnss_available`）。
- 网络定位数据来源（系统定位、第三方 SDK、客户自有 Wi‑Fi/基站库）由端侧或适配层转换为
  `PositionMeasurement{source=kWifi/kCell/kBluetooth}` 后喂给引擎，策略插件负责“什么时候
  信、信多少”，不把数据源写死在 core。

### 4.3 indoor（室内与楼层插件）

- 头文件：`core/include/location_sdk/indoor.hpp`。
- 输入 `EnvironmentSample`：时间戳、可选气压（hPa）、`indoor_hint`（-1 未知/0 室外/1 室内）。
- 输出 `IndoorState`：`valid`、`floor_known`、`floor`（0 地面，正数楼上，负数地下）、
  `indoor`、`indoor_confidence`、`relative_altitude_m`、`pressure_hpa`。
- `PassThroughIndoor`：默认，状态无效。
- `BarometricFloorIndoor`：用国际气压高度公式
  `h = 44330 * (1 - (p/p0)^(1/5.255))` 加 `reference_altitude_m` 得相对高度；
  `floor = round(h / floor_height_m)`；切换楼层时需超过半层高度 + 气压回差（hPa×8 近似为米）。
  `indoor_hint` 决定 `indoor` 与置信度（室内 0.9、室外 0.8、未知 0）。
- 扩展方向：地磁/Wi‑Fi/BLE 指纹、室内地图/POI 协议作为新的 `IndoorAlgorithm` 或输入扩展。
- P1 扩展：
  - `FingerprintIndoor`（插件名 `fingerprint_indoor`）：配置 `IndoorConfig::fingerprint_zones`
    （`FingerprintZone{fingerprint_key, floor_id, floor, building_id, area_id, confidence}`），
    输入 `EnvironmentSample::fingerprint_key` 做精确匹配，输出对应楼层/区域/置信度并把
    `IndoorState::source` 设为 `fingerprint`；未命中时状态无效。
  - `IndoorConfig` 新增 `fingerprint_zones`；`IndoorState` 新增 `floor_id`、`source`。
  - 气压运行时校准：`LocationEngine::calibrate_barometer(reference_pressure_hpa)` /
    C ABI `ls_engine_calibrate_barometer` / 各端 `calibrateBarometer` 更新参考气压；
    `floor_height_m` 与 `pressure_hysteresis_hpa` 在启动配置 `IndoorConfig` 或
    `ls_extended_engine_config` 中设置。
  - 室内地图协议：`IndoorMap` 管理楼层（拒绝重复 floor_id/楼层数字）与 `IndoorPoi`
    （拒绝空/重复 id），提供 `nearest_poi(position, floor, max_radius_m)` 最近 POI 查询；
    当前为 core C++ 协议，宿主可将其数据从自有室内地图系统导入。

### 4.4 integrity（防作弊证据链插件）

- 头文件：`core/include/location_sdk/integrity.hpp`；原 `AttendanceIntegrityFlag` 迁移至此，
  `attendance.hpp` 包含它，旧调用方无需修改。
- 标志位：0 Mock、1 DeveloperOptions、2 UsbDebugging、3 Emulator、4 Root/Jailbreak、
  5 VirtualLocationApp、6 **VpnOrProxy**、7 **MockTime**。
- 信号 `IntegritySignals`：`flags`、`trust`、`gnss_wifi_imu_consistent`（默认 true）、
  `server_time_verified`（默认 true）。
- 决策 `IntegrityDecision`：`allowed`、`observed_flags`、`blocking_flags`、`integrity`、
  `reason`、`risk_score`（启发式 [0,1]：每个观测标志 +0.2、源不一致 +0.4、低 trust +0.3，截断到 1）。
- `RuleBasedIntegrity`：默认阻断 Mock/Virtual/Root/Emulator、源不一致、trust < 0.5；
  Developer/USB/VPN/MockTime 仅审计（记录到 `integrity` 与风险分）。
- `StrictIntegrity`：在默认阻断集合上 OR 全部已知标志，并阻断 `server_time_verified=false`
  （reason `unverified_server_time`）。
- `AttendanceConfig` 新增 `integrity` 配置与 `integrity_algorithm` 名称；`AttendancePunch`
  新增一致性与服务器时间字段；`AttendanceResult` 新增 `integrity_risk_score`，C ABI
  `ls_attendance_result` 末尾追加同名字段，旧字段布局不变。
- 服务端证据链与签名审计（`server/attendance_server.py`）：
  - 标志位扩展 VPN/代理（1<<6）、MockTime（1<<7）；可选字段 `gnss_wifi_imu_consistent`、
    `server_time_verified`、`integrity_policy`（`default`/`strict`）纳入 HMAC 签名载荷。
  - `strict` 策略阻断所有已知标志及 `server_time_verified=false`；默认策略审计 VPN/MockTime/
    Developer/USB 并生成 `integrity_risk_score`（标志数*0.2 + 不一致*0.4 + 低 trust*0.3 +
    未校验时间*0.2，截断 [0,1]）。
  - 打卡响应返回 `receipt`/`receipt_payload`（HMAC-SHA256 签名证据包），`verify_receipt`
    可验签；SQLite 自动迁移 `integrity_risk_score`、`receipt` 列。
  - `GET /v1/time` 返回可信服务器时间票据（`server_time_s` + 签名载荷），客户端验签后用于
    设置 `server_time_verified`。
- 多源一致性检查（`integrity.hpp/.cpp`）：`evaluate_source_consistency` 比较 GNSS 与网络/IMU
  候选在本地 ENU 的位置差（默认阈值 150 m）和时间差（默认 30 s）；缺少任一来源时返回
  `consistent=true, reason=insufficient_sources`，超时返回 `stale_sources`，超距返回
  `position_gap`。C ABI `ls_source_consistency_check` 输出一致性标志与位置差。

### 4.5 cloud（云端可选能力契约）

- 头文件：`core/include/location_sdk/cloud.hpp`。
- `CloudFenceVerifier::verify(const CloudGeofenceRequest&) const -> CloudGeofenceResponse`；
  请求含围栏 ID、WGS‑84 位置、时间、精度、完整性文本；响应含状态（Disabled/Verified/
  Rejected/Unavailable）、是否在内、置信度、原因、可选签名回执。
- `DisabledCloudFenceVerifier` 默认关闭；`LocationClientConfig::cloud_verifier` 为空时
  `LocationClient::verify_fence_cloud` 直接返回 `kDisabled`（reason `no_cloud_verifier`）。
- 该契约覆盖服务端多边形围栏、地点访问、行程/ETA、事件签名与审计日志的接入点；
  核心保持离线，服务端参考实现位于 `server/cloud_location_service.py`：
  - `CloudLocationService`：`register_fence`（圆/多边形围栏）、`evaluate_geofence`、
    `register_place`/`observe_place`（地点访问 dwell 状态机：OUTSIDE/ENTERED/DWELLING/
    VISIT_CONFIRMED/EXITED）、`estimate_trip`（距离/ETA，默认速度 12 m/s）、
    `list_events`/`list_audit`、`sign_payload`/`verify_payload`（排除 `signature` 后 canonical
    JSON 的 HMAC 签名）。
  - HTTP 路由：`POST /v1/cloud/geofence/evaluate`、`/v1/cloud/places/observe`、
    `/v1/cloud/trips/eta`，`GET /v1/cloud/events`、`/v1/cloud/audit`、`/healthz`。
  - 默认 SQLite 存储事件与审计日志；响应字段中含 `signature`，调用方用共享密钥验签。
  - 异步队列/重试、幂等键与各端非阻塞客户端仍未实现（任务清单 P1-17）。

## 5. C ABI 与跨平台兼容

新增/扩展 C ABI（`c_api.h`，版本 0.4.0）：

- `ls_algorithm_category` 追加 `LS_ALGORITHM_CORRECTION=5`、`SOURCE_POLICY=6`、`INDOOR=7`、`INTEGRITY=8`。
- `ls_engine_create_with_plugin_names_v2(origin, config, outlier, fusion, filter, pdr, geofence,
  correction, source_policy, indoor)`；旧 `ls_engine_create_with_plugin_names` 保留并委托给 v2。
- `ls_indoor_state`、`ls_engine_ingest_barometer`、`ls_engine_indoor_state`。
- `ls_integrity_evaluate(flags, trust, consistent, server_time_verified, algorithm_name, out)`。
- `ls_attendance_result` 末尾追加 `integrity_risk_score`；`ls_attendance_integrity_flag`
  追加 `LS_INTEGRITY_VPN_OR_PROXY`、`LS_INTEGRITY_MOCK_TIME`。
- `ls_algorithm_count/list/default_name` 自动覆盖 9 类共 19 个内置插件。

P1 C ABI 追加（旧函数与结构体前缀保持兼容）：

- `ls_extended_engine_config` + `ls_engine_create_ex`：一次配置 8 个插件名、correction
  ENU/scale、source_policy 参数（`fallback_after_s`/`network_trust_scale`/
  `network_accuracy_scale`/`allow_network_sources`）、室内参考气压/层高/回差。
- `ls_engine_set_correction`、`ls_engine_set_source_policy`、`ls_engine_calibrate_barometer`、
  `ls_engine_ingest_barometer`、`ls_engine_ingest_fingerprint`。
- `ls_indoor_state` 末尾追加 `floor_id[32]`、`source[32]`。
- `ls_integrity_evaluate_ex`、`ls_attendance_check_in_ex2`（一致性、服务器时间、integrity 插件名）。
- `ls_source_consistency_check`、`ls_rtk_accuracy_scale`。

跨平台状态：

- Kotlin `EnginePlugins`/`UnifiedApi` 新增 Correction/SourcePolicy/Indoor 配置、IndoorState、
  IntegrityDecision，统一 API 提供 `setCorrection`/`setSourcePolicy`/`calibrateBarometer`/
  `ingestBarometer`/`ingestFingerprint`/`indoorState`/`integrityEvaluate`/Ex2 考勤；JNI 旧函数
  输出格式不变，新能力通过独立 V2/Ex2 导出函数提供。
- Swift `LocationSDK.swift` 已对齐同类新结构与方法（含 extended create、Ex2 考勤）；
  ObjC 旧 wrapper 保留 5 插件属性并依赖 C ABI 向后兼容，新能力可通过 C ABI 或 Swift 使用。
- H5 WASM/TS 已暴露同名扩展构造器与方法，`smoke.cjs` 覆盖新能力断言。
- Android/iOS 真实气压传感器与系统完整性检测器接入由宿主/Demo 周期采样后调用上述 API。

## 6. 安全、隐私与合规要点

- 完整性判断默认本地执行；`flags` 由端侧检测器采集，核心不采集设备隐私数据。
- 低 trust、源不一致、阻断标志会进入 `AttendanceResult` 审计字段；`plain_text` 保持兼容。
- 云端能力默认关闭，启用前需在宿主应用完成隐私授权与数据最小化说明（仅位置/时间/精度/
  完整性/围栏 ID）；PIPL/GDPR 合规清单在任务清单 Phase 2 验收。
- 风险分是启发式证据权重，不等同于法律意义上的作弊认定；生产环境应结合服务端审计与申诉流程。

## 7. 验证策略与边界

- 本地不编译/不跑测试；全部由 GitHub Actions 验证（CI、Android/H5/iOS Binding CI）。
- `core/tests/test_capability_plugins.cpp` 覆盖：注册表与默认名、correction 偏移、source
  policy 兜底/拒绝、气压楼层与回差、integrity 默认/严格/一致性/未知插件、cloud 可选契约、
  C ABI v2/气压计/integrity evaluate/risk score。
- 已知边界：当前 `BarometricFloorIndoor` 只依据气压与可选 indoor_hint；真实室内外判定需
  Wi‑Fi/BLE/地磁指纹或宿主提示；`FingerprintIndoor` 使用精确指纹键匹配，未内置
  Wi‑Fi/BLE/地磁扫描器与指纹相似度检索；`NetworkFallbackPolicy` 不主动发起网络定位请求，
  只做策略决策；千寻/六分/Point One 等差分服务网络客户端与账号协议需由宿主或自定义
  `CorrectionAlgorithm` 实现；云端服务为同步 HTTP + SQLite 参考实现，未含生产级异步队列、
  TLS 终止、密钥托管、限流与日志轮转；Maven/CocoaPods/SPM/npm 分发与真机回归未完成。
