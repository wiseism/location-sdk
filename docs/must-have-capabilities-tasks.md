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

## P1：下一阶段（按能力拆解，未开始）

### 1. 防作弊证据链

- [ ] P1-1 端侧采集器：Android/iOS/H5 补齐 VPN/代理、MockTime、Root/Hook、开发者选项、模拟器、虚拟定位 App 的实际检测并映射到 8 个标志位。
- [ ] P1-2 多源一致性：实现 GNSS/Wi‑Fi/IMU 轨迹一致性评估算法并输出 `gnss_wifi_imu_consistent`（当前字段由调用方传入）。
- [ ] P1-3 服务端时间：接入可信时间接口/服务器时间戳票据，驱动 `server_time_verified`。
- [ ] P1-4 证据链签名：服务端对打卡证据包（时间、坐标、精度、integrity、risk_score、标志）做 HMAC/非对称签名并支持验签；C ABI/各端暴露验签结果。
- [ ] P1-5 C ABI/统一 API 扩展：`ls_attendance_check_in_ex2`（传入一致性、时间、integrity 插件名），Kotlin/Swift/ObjC/H5 对齐 AttendanceConfig/Punch/Result 新字段与 `integrity_risk_score`。

### 2. 室内与楼层

- [ ] P1-6 气压计接入：Android `SensorManager.TYPE_PRESSURE`、iOS `CMAltimeter`、H5 传感器/手动注入统一调用 `ingest_environment`；各端统一 API 增加 `ingestBarometer`/`indoorState`。
- [ ] P1-7 指纹插件：定义并实现 Wi‑Fi/BLE/地磁指纹 `IndoorAlgorithm` 插件示例与离线指纹库格式；支持按站点配置。
- [ ] P1-8 室内地图/POI 协议：定义室内地图与 POI 查询输入/输出契约（楼层 ID、区域 ID、POI 列表），提供最小示例与测试。
- [ ] P1-9 气压基准校准：支持启动时校准 `reference_pressure_hpa`、天气气压更新接口与楼层回差调参。

### 3. 网络定位兜底插件

- [ ] P1-10 端侧 Provider 适配：Android/iOS/H5 把系统/第三方 WiFi、基站定位结果转为 `PositionMeasurement`，统一走 `SourcePolicyAlgorithm`。
- [ ] P1-11 客户自有数据适配：文档化 Wi‑Fi/基站/蓝牙观测输入 schema 与适配示例。
- [ ] P1-12 策略参数化：在统一配置与 C ABI 暴露 `fallback_after_s`、`network_trust_scale`、`network_accuracy_scale`、`allow_network_sources`。

### 4. 高精度插件接口

- [ ] P1-13 差分服务适配层：为千寻/六分/Point One 提供 `CorrectionAlgorithm` 适配示例（读取服务端偏移/固定解状态）。
- [ ] P1-14 修正参数接口：C ABI/各端暴露 correction 插件选择与 ENU 偏移/精度缩放配置（当前 v2 仅支持选择插件名，偏移仅 C++ 配置可设）。
- [ ] P1-15 RTK 质量联动：根据 RTK fixed/float 状态自动设置 `accuracy_scale`，并与 outlier/Kalman 门限回归验证。

### 5. 云端可选能力

- [ ] P1-16 服务端 SDK：实现多边形围栏评估、地点访问检测、行程/ETA、事件签名与审计日志 API（独立服务/示例，核心默认离线）。
- [ ] P1-17 异步与重试：云端请求队列、超时、重试、幂等键与离线降级；为各端提供非阻塞调用。
- [ ] P1-18 安全：HTTPS/证书校验、最小字段上传、开关与用户授权、审计日志保留策略。

### 6. 合规与产品化

- [ ] P1-19 隐私流程：Android/iOS/H5 权限申请、后台定位说明、PIPL/GDPR 数据最小化清单与开关 Demo。
- [ ] P1-20 分发：Maven（Android AAR）、CocoaPods/SPM（iOS）、npm（H5）、C++ 安装导出与版本兼容矩阵。
- [ ] P1-21 真机/真轨迹回归：在 GitHub Actions 能力范围内补 H5 PC/移动浏览器与 Android 模拟器回归；真机轨迹与楼层/网络切换场景补采样数据脚本与离线回放报告。
- [ ] P1-22 SLA 与文档：性能基线、发布说明、兼容性策略、故障排查手册与示例 Demo。

## 本轮验收命令（GitHub Actions）

```bash
gh run list -R wiseism/location-sdk --branch sdk/unified-api --limit 10
gh workflow run 472447787 -R wiseism/location-sdk --ref sdk/unified-api   # CI
gh workflow run 472475992 -R wiseism/location-sdk --ref sdk/unified-api   # Android Binding CI
gh workflow run 472475993 -R wiseism/location-sdk --ref sdk/unified-api   # H5 Binding CI
gh workflow run 472475994 -R wiseism/location-sdk --ref sdk/unified-api   # iOS Binding CI
```

详细排障与日志查看见 `docs/must-have-capabilities-runbook.md`。
