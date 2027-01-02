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
v0.4.0 先落地“核心插件契约 + 5 个新类别 + 内置可运行实现 + C ABI 扩展 + 核心测试”，
保持旧五类插件与旧调用路径完全兼容；平台端完整新方法绑定、真实差分/网络定位/
指纹/云端服务适配在任务清单中按阶段推进。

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
| indoor | 7 | `IndoorAlgorithm` | `IndoorConfig` | **pass_through_indoor** / barometric_floor_indoor | v0.4.0 |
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
- 扩展方向：地磁/Wi‑Fi/BLE 指纹、室内地图/POI 协议作为新的 `IndoorAlgorithm` 或输入扩展；
  当前版本不内置指纹库和地图数据，避免核心膨胀。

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
- 服务端签名审计：Phase 2 由云端 `CloudFenceVerifier`/服务端 SDK 实现，核心只透传
  `integrity` 文本与风险分，不内置密钥。

### 4.5 cloud（云端可选能力契约）

- 头文件：`core/include/location_sdk/cloud.hpp`。
- `CloudFenceVerifier::verify(const CloudGeofenceRequest&) const -> CloudGeofenceResponse`；
  请求含围栏 ID、WGS‑84 位置、时间、精度、完整性文本；响应含状态（Disabled/Verified/
  Rejected/Unavailable）、是否在内、置信度、原因、可选签名回执。
- `DisabledCloudFenceVerifier` 默认关闭；`LocationClientConfig::cloud_verifier` 为空时
  `LocationClient::verify_fence_cloud` 直接返回 `kDisabled`（reason `no_cloud_verifier`）。
- 该契约覆盖服务端多边形围栏、地点访问、行程/ETA、事件签名与审计日志的接入点；
  具体 HTTP/队列/重试和服务端实现放在 Phase 2，不进入定位核心的同步路径。

## 5. C ABI 与跨平台兼容

新增/扩展 C ABI（`c_api.h`，版本 0.4.0）：

- `ls_algorithm_category` 追加 `LS_ALGORITHM_CORRECTION=5`、`SOURCE_POLICY=6`、`INDOOR=7`、`INTEGRITY=8`。
- `ls_engine_create_with_plugin_names_v2(origin, config, outlier, fusion, filter, pdr, geofence,
  correction, source_policy, indoor)`；旧 `ls_engine_create_with_plugin_names` 保留并委托给 v2。
- `ls_indoor_state`、`ls_engine_ingest_barometer`、`ls_engine_indoor_state`。
- `ls_integrity_evaluate(flags, trust, consistent, server_time_verified, algorithm_name, out)`。
- `ls_attendance_result` 末尾追加 `integrity_risk_score`；`ls_attendance_integrity_flag`
  追加 `LS_INTEGRITY_VPN_OR_PROXY`、`LS_INTEGRITY_MOCK_TIME`。
- `ls_algorithm_count/list/default_name` 自动覆盖 9 类共 18 个内置插件。

跨平台状态：

- Kotlin `AlgorithmCategory`、Swift `AlgorithmCategory`、ObjC `LSAlgorithmCategory`、H5
  `AlgorithmCategory` 已补充新枚举值，算法目录能识别新类别。
- Android/iOS/H5 的新方法完整包装（barometer、integrity evaluate、v2 创建）在任务清单
  Phase 1 继续补齐；旧统一 API 调用路径不变，WASM/NDK/Xcode 构建保持兼容。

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
  Wi‑Fi/BLE/地磁指纹或宿主提示；当前 `NetworkFallbackPolicy` 不主动发起网络定位请求，
  只做策略决策；RTK 适配器与服务端签名审计尚未落地。
