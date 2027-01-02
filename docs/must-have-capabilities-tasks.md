# Location SDK 必补能力任务清单（v0.4.0）

状态图例：`[x]` 本轮完成；`[ ]` 待办；优先级 P0 为本轮必做，P1 为下一阶段，P2 为产品化收尾。
验收统一以 GitHub Actions 结果为准，本地不编译、不跑 pytest/benchmark。

## P0：本轮（v0.4.0）已完成

| ID | 能力 | 任务 | 验收标准 | 状态 |
|---|---|---|---|---|
| T0 | 文档 | 新增三份文档：设计文档、任务清单、操作手册 | 三文件位于 `docs/` 并从 `docs/README.md` 可跳转 | [x] |
| T1 | 插件框架 | `AlgorithmCategory` 扩展 correction/source_policy/indoor/integrity；注册表支持注册、创建、默认名、枚举；内置 18 个插件 | `capability_plugins_registered_with_defaults` 通过；C ABI 目录包含新类别 | [x] |
| T2 | 高精度 | 新增 `correction.hpp/.cpp`：`pass_through_correction`、`enu_bias_correction`；引擎 ingest 首步应用修正 | 配置 ENU 偏移(5,3) 后首帧估计落在 (5,3) 附近 | [x] |
| T3 | 网络兜底 | 新增 `source_policy.hpp/.cpp`：`strict_source_policy`、`network_fallback_policy`；根据 GNSS 状态/失锁时长缩放或拒绝网络来源 | 策略单测覆盖 gnss_gap/gnss_available/disabled；引擎拒绝 Wi‑Fi 时 `measurement_accepted=false` | [x] |
| T4 | 室内楼层 | 新增 `indoor.hpp/.cpp`：`pass_through_indoor`、`barometric_floor_indoor`；`LocationEngine::ingest_environment`；C ABI 气压计与状态查询 | 1013.25 hPa→0 层；9 m 对应气压→3 层；室内提示置信度正确 | [x] |
| T5 | 防作弊 | 新增 `integrity.hpp/.cpp`：`rule_based_integrity`、`strict_integrity`；新增 VPN/代理、MockTime 标志；一致性/服务器时间信号；`AttendanceResult.integrity_risk_score` | 默认规则审计 Developer/VPN 并成功；源不一致拒绝；strict 拒绝 Developer 与未校验时间；未知插件 INVALID_CONFIG | [x] |
| T6 | 云端契约 | 新增 `cloud.hpp/.cpp`：`CloudFenceVerifier` 接口与 `DisabledCloudFenceVerifier`；`LocationClientConfig::cloud_verifier`、`verify_fence_cloud` | 未配置返回 Disabled；注入测试 verifier 返回 Verified/签名，且请求字段正确 | [x] |
| T7 | C ABI | 新增 `ls_algorithm_category` 5..8、`ls_engine_create_with_plugin_names_v2`、`ls_engine_ingest_barometer`、`ls_engine_indoor_state`、`ls_integrity_evaluate`；`ls_attendance_result` 末尾追加 `integrity_risk_score` | `c_api_extended_plugins_barometer_and_integrity` 通过；旧 ABI 函数保持可用 | [x] |
| T8 | 版本与枚举 | 版本升至 `0.4.0`（CMake、version.hpp/cpp、pyproject、各端测试断言）；Kotlin/Swift/ObjC/H5 的 AlgorithmCategory 补新类别 | CI、Android Binding CI、H5 Binding CI、iOS Binding CI 全绿 | [x] |
| T9 | 核心测试 | 新增 `core/tests/test_capability_plugins.cpp` 覆盖 6 项能力核心路径 | 四个工作流在分支最新提交均 success | [x] |

## P1：能力补齐（代码/API/服务端已落地，产品化收尾项单列）

状态说明：`[x]` 表示核心/跨端 API/服务端代码、测试已在仓库实现并通过 GitHub Actions；
`[~]` 表示接口与文档/参考实现已落地，真实设备厂商/生产部署适配仍由宿主 App 完成；
`[ ]` 表示尚未开始的独立产品化工作。

### 1. 防作弊证据链

- [~] P1-1 端侧采集器：Android/iOS/H5 统一通过 `integrity_flags` 传入 8 个标志位（含 VPN/代理、MockTime、Root/Hook、开发者选项、模拟器、虚拟定位 App）；核心与服务端已完整评估。真实系统检测器（Android `IntegrityChecker` 基础实现、iOS jailbreak/VPN、H5 只能做 UA/时区/调试启发式）需宿主按平台能力扩展。
- [x] P1-2 多源一致性：新增 `evaluate_source_consistency` 与 C ABI `ls_source_consistency_check`，比较 GNSS 与网络候选的位置差/时间差，输出 `gnss_wifi_imu_consistent`；接入考勤插件与服务端。
- [x] P1-3 服务端时间：考勤网关新增 `GET /v1/time`，返回 `server_time_s` 与 HMAC 签名票据，客户端验签后可设置 `server_time_verified`（`verify_receipt`）。
- [x] P1-4 证据链签名：服务端对打卡证据包做 HMAC-SHA256 签名，返回 `receipt`/`receipt_payload`，`verify_receipt` 可验签；SQLite 新增 `integrity_risk_score`/`receipt` 列并自动迁移；各端可透传服务端回执。
- [x] P1-5 C ABI/统一 API 扩展：`ls_attendance_check_in_ex2` 支持一致性、服务器时间、自定义 integrity 插件；H5/Android/Swift 对齐新字段与风险分；ObjC 旧 wrapper 保持 ABI 兼容。

### 2. 室内与楼层

- [x] P1-6 气压计接入：C ABI/H5/Android/Swift 统一 API 提供 `ingestBarometer`/`calibrateBarometer`/`indoorState`；真实传感器源（Android `TYPE_PRESSURE`、iOS `CMAltimeter`、H5 传感器/手动注入）由 Demo/宿主定期采样后调用。
- [x] P1-7 指纹插件：新增 `fingerprint_indoor` 内置插件（内置插件总数 18→19），基于 `FingerprintZone` + `EnvironmentSample::fingerprint_key` 精确匹配输出楼层/区域；支持站点配置与自定义插件注册。
- [x] P1-8 室内地图/POI 协议：新增 `IndoorMap`/`IndoorPoi`（楼层 ID、区域 ID、POI 坐标/标签、最近 POI 查询 `nearest_poi`），核心测试覆盖。
- [x] P1-9 气压基准校准：新增 `calibrate_barometer` / `ls_engine_calibrate_barometer` 运行时更新参考气压；楼层高度与回差在启动/扩展配置中调整（`IndoorConfig`/`ls_extended_engine_config`）。
- [x] P1-12 策略参数化（提前在室内小节列出）：`source_policy` 支持运行时 `update_config`；C ABI/统一配置暴露 `fallback_after_s`、`network_trust_scale`、`network_accuracy_scale`、`allow_network_sources`。

### 3. 网络定位与高精度

- [~] P1-10 端侧 Provider 适配：统一 API 已接受 `source=wifi/cell/bluetooth` 的 `PositionMeasurement` 并走 `SourcePolicyAlgorithm`；系统/第三方网络定位结果转换由宿主/示例按统一 schema 接入。
- [~] P1-11 客户自有数据适配：设计文档与操作手册已给出 Wi‑Fi/基站/Bluetooth 观测 schema 与 `PositionMeasurement` 映射；未内置任何客户私有库。
- [x] P1-12 策略参数化：C ABI `ls_extended_engine_config`/`ls_engine_create_ex`、`ls_engine_set_source_policy` 与 H5/Android/Swift 配置全部暴露策略参数。
- [~] P1-13 差分服务适配层：`correction` 插件契约支持 ENU 偏移/scale 运行时 `update_config`；千寻/六分/Point One 等具体账号协议与网络客户端需按厂商 SDK 在宿主/自定义插件内实现。
- [x] P1-14 修正参数接口：C ABI `ls_extended_engine_config`/`ls_engine_set_correction`、H5/Android/Swift 配置暴露插件选择与 ENU 偏移/scale。
- [x] P1-15 RTK 质量联动：新增 `RtkFixQuality` 与 `rtk_accuracy_scale`/`ls_rtk_accuracy_scale`（fixed=0.5、float/differential=0.8、single/none=1.0），可把差分质量映射到 `CorrectionConfig.accuracy_scale`。

### 4. 云端可选能力

- [x] P1-16 服务端 SDK：新增 `server/cloud_location_service.py` 与测试，提供圆/多边形围栏评估、地点访问 dwell 状态机、行程距离/ETA、HMAC 响应签名、SQLite 审计/事件日志与 HTTP 路由。
- [ ] P1-17 异步与重试：云端请求队列、超时、重试、幂等键与离线降级；为各端提供非阻塞调用（需生产网关/客户端 SDK 工程化，当前核心离线可用、服务端同步 HTTP 参考实现已通过测试）。
- [~] P1-18 安全基线：服务端 HMAC 请求/响应签名、时间窗+nonce 防重放、strict 策略、字段白名单与 SQLite 审计日志已实现；生产上线仍需配置 HTTPS 证书校验、密钥托管与日志保留策略。

### 5. 合规与产品化

- [~] P1-19 隐私流程：设计文档已给出最小字段清单（位置/时间/精度/完整性/围栏 ID）与默认本地/云端关闭原则；宿主 App 的权限申请、后台定位说明、隐私政策 Demo 由集成方完成。
- [ ] P1-20 分发：Maven（Android AAR）、CocoaPods/SPM（iOS）、npm（H5）、C++ 安装导出与版本兼容矩阵（仓库已有各端源码与构建脚本，发布包制品流水线待建）。
- [~] P1-21 回归：CI 核心单测 + 服务端 unittest（含 HTTP/云服务）、Android Java/Kotlin 宿主 smoke、H5 WASM/Node smoke + PC/移动浏览器回归、iOS Swift/ObjC/smoke 均已接入 GitHub Actions；真机与真实轨迹回放脚本待补。
- [~] P1-22 SLA 与文档：三份能力文档、操作手册、服务端 README、示例与版本兼容说明已更新；性能基线、发布说明与正式 SLA 待产品化补全。

## 本轮验收命令（GitHub Actions）

```bash
gh run list -R wiseism/location-sdk --branch sdk/unified-api --limit 10
gh workflow run 472447787 -R wiseism/location-sdk --ref sdk/unified-api   # CI
gh workflow run 472475992 -R wiseism/location-sdk --ref sdk/unified-api   # Android Binding CI
gh workflow run 472475993 -R wiseism/location-sdk --ref sdk/unified-api   # H5 Binding CI
gh workflow run 472475994 -R wiseism/location-sdk --ref sdk/unified-api   # iOS Binding CI
```

详细排障与日志查看见 `docs/must-have-capabilities-runbook.md`。
