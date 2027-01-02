# Location SDK 必补能力操作手册（v0.4.0）

## 1. 范围与前提

- 仓库：`wiseism/location-sdk`，本地路径 `D:\develops\git\github\cpp\location-sdk`。
- 当前工作分支：`sdk/unified-api`（所有改动在该分支提交推送）。
- 验证约束：**只在 GitHub Actions 编译与测试**，不在 Win11/WSL 本地运行 C++ 构建、
  pytest 或 benchmark。gh 使用 `wiseism` 账号（`gh auth switch -u wiseism` 或显式 `-u wiseism`）。
- 改 workflow/Dockerfile/manifest 前按 `AGENTS.md` 先用 freshpin 解析精确版本；本次未改工作流。

## 2. 快速使用：C++ 选择新插件

### 2.1 高精度差分 + 网络兜底

```cpp
#include "location_sdk/location_engine.hpp"
#include "location_sdk/correction.hpp"
#include "location_sdk/source_policy.hpp"

location_sdk::EngineConfig cfg;
cfg.correction_algorithm = "enu_bias_correction";
cfg.correction.east_offset_m = 0.35;
cfg.correction.north_offset_m = -0.20;
cfg.correction.accuracy_scale = 0.2;  // RTK fixed 示例

cfg.source_policy_algorithm = "network_fallback_policy";
cfg.source_policy.fallback_after_s = 3.0;
cfg.source_policy.network_trust_scale = 0.85;
cfg.source_policy.network_accuracy_scale = 1.5;
cfg.source_policy.allow_network_sources = true;

location_sdk::LocationEngine engine(origin, cfg);
```

- 不设置这些字段时分别使用 `pass_through_correction` 与 `strict_source_policy`，与 v0.3.0 行为一致。
- 未知插件名在 C++ 构造时抛 `std::invalid_argument`；C ABI 返回 `NULL` 并写 `ls_last_error()`。
- 自定义差分/策略插件：实现接口后用
  `AlgorithmRegistry::instance().register_correction(...)` / `register_source_policy(...)` 注册，
  再用名称选择；注册应在创建引擎前完成。

### 2.2 气压计楼层与室内状态

```cpp
location_sdk::EngineConfig cfg;
cfg.indoor_algorithm = "barometric_floor_indoor";
cfg.indoor.reference_pressure_hpa = 1013.25;  // 建议使用现场校准值
cfg.indoor.floor_height_m = 3.0;
cfg.indoor.pressure_hysteresis_hpa = 0.05;

location_sdk::LocationEngine engine(origin, cfg);

location_sdk::EnvironmentSample sample;
sample.timestamp_s = t;
sample.has_pressure = true;
sample.pressure_hpa = 1012.15;
sample.indoor_hint = 1;  // -1 未知 / 0 室外 / 1 室内
const location_sdk::IndoorState state = engine.ingest_environment(sample);
// state.floor_known / state.floor / state.relative_altitude_m / state.indoor
```

- `pass_through_indoor` 为默认，状态 `valid=false`，不消耗额外资源。
- 气压基准 `reference_pressure_hpa` 应对应参考高度（默认 0 层）的现场气压；气压计波动大时
  增大 `pressure_hysteresis_hpa` 防止楼层抖动。运行时校准参考气压：
  `engine.calibrate_barometer(reference_pressure_hpa)`（C ABI `ls_engine_calibrate_barometer`，
  H5/Android/Swift `calibrateBarometer`）；`floor_height_m`/`pressure_hysteresis_hpa`
  在 `IndoorConfig` 或 `ls_extended_engine_config` 启动配置中设置。
- 指纹楼层插件：`cfg.indoor_algorithm = "fingerprint_indoor"`，在
  `cfg.indoor.fingerprint_zones` 配置 `FingerprintZone{fingerprint_key, floor_id, floor,
  building_id, area_id, confidence}`；调用 `engine.ingest_fingerprint(t, "wifi:...")`
  （C ABI `ls_engine_ingest_fingerprint`），返回的 `IndoorState` 带 `floor_id` 与
  `source="fingerprint"`。
- 室内地图/POI：`location_sdk::IndoorMap` 支持 `add_floor`/`add_poi`/
  `nearest_poi(position, floor, max_radius_m)`；当前为 core C++ 协议，测试见
  `test_capability_plugins.cpp`。
- 多源一致性：调用 `evaluate_source_consistency(ConsistencyInput{...})` 或 C ABI
  `ls_source_consistency_check(...)` 得到 `consistent` 与位置差；把结果填入考勤
  `gnss_wifi_imu_consistent` 字段。
- RTK 质量联动：按差分固定解状态调用 `rtk_accuracy_scale(RtkFixQuality::kFixed)`（C ABI
  `ls_rtk_accuracy_scale(4)`）得到 0.5，float/differential=0.8，single/none=1.0，写入
  `CorrectionConfig::accuracy_scale` 后 `update_correction_config` / `setCorrection`。

### 2.3 考勤防作弊插件

```cpp
location_sdk::AttendanceConfig config;
config.office = office;
config.radius_m = 50.0;
config.integrity_algorithm = "rule_based_integrity";  // 或 "strict_integrity"
config.integrity.min_trust = 0.5;
// 默认阻断 mask：mock|virtual|root|emulator；strict 会自动 OR 其余已知标志

location_sdk::AttendancePunch punch;
punch.user_id = "U1001";
punch.position = pos;
punch.timestamp_s = ts;
punch.horizontal_accuracy_m = 5.0;
punch.trust = 1.0;
punch.integrity_flags = location_sdk::kIntegrityDeveloperOptions;
punch.gnss_wifi_imu_consistent = true;
punch.server_time_verified = true;

location_sdk::AttendanceService service(config);
const location_sdk::AttendanceResult result = service.check_in(punch);
// result.status / result.reason / result.integrity / result.integrity_risk_score
```

- `rule_based_integrity`：阻断 Mock/Virtual/Root/Emulator、多源不一致、低 trust；
  Developer/USB/VPN/MockTime 仅审计并提高风险分。
- `strict_integrity`：阻断全部已知标志以及 `server_time_verified=false`。
- 自定义规则：实现 `IntegrityAlgorithm`，注册到 `register_integrity` 后在 `AttendanceConfig` 选择。

### 2.4 云端可选能力

```cpp
location_sdk::LocationClientConfig config;
config.origin = origin;
// 默认 cloud_verifier 为空：verify_fence_cloud 返回 kDisabled / "no_cloud_verifier"
location_sdk::LocationClient client(config);
auto resp = client.verify_fence_cloud("office", geo, t, 5.0, "ok");
```

接入自有云端：实现 `location_sdk::CloudFenceVerifier::verify`，把实例赋给
`config.cloud_verifier`，在实现内做 HTTP/签名/审计；核心不保存密钥、不主动联网。
服务端参考实现位于 `server/cloud_location_service.py`（同步 HTTP + SQLite；异步队列/重试
仍为待办 P1-17）。

### 2.5 服务端考勤证据链与可信时间

```bash
# 启动考勤网关（HMAC 密钥用环境变量或 --secret）
ATTENDANCE_SHARED_SECRET=change-me python3 server/attendance_server.py --port 8080 \
  --db attendance.sqlite3 --offices offices.json
```

- `GET /v1/time` → `{ok, server_time_s, receipt_payload, signature}`，用
  `verify_receipt(secret, receipt_payload, signature)` 验签后设置 `server_time_verified=true`。
- `POST /v1/attendance/check-in` 可选字段：`gnss_wifi_imu_consistent`、
  `server_time_verified`、`integrity_policy`（`default`/`strict`）；`strict` 会阻断所有已知
  标志及未校验服务器时间。响应含 `integrity_risk_score`、`receipt`、`receipt_payload`、
  `server_time_s`；服务端数据库自动补列 `integrity_risk_score`、`receipt`。
- 端侧 Ex2：`ls_attendance_check_in_ex2(...)`（H5 `attendanceCheckInResultEx`，Android
  `attendanceCheckInEx2`，Swift `AttendanceService.checkInEx2`），传入一致性、服务器时间、
  integrity 插件名（`"rule_based_integrity"` / `"strict_integrity"`）。

### 2.6 云端围栏/地点/ETA 参考服务

```bash
CLOUD_LOCATION_SECRET=change-me python3 server/cloud_location_service.py --port 8090 \
  --db cloud_location.sqlite3
```

- `POST /v1/cloud/geofence/evaluate`（圆或多边形围栏评估）
- `POST /v1/cloud/places/observe`（地点访问 dwell 状态机）
- `POST /v1/cloud/trips/eta`（行程距离/ETA，默认速度 12 m/s）
- `GET /v1/cloud/events`、`GET /v1/cloud/audit`（SQLite 事件/审计日志）
- 响应 `signature` 为排除 `signature` 字段后 canonical JSON 的 HMAC-SHA256，可用
  `CloudLocationService.verify_payload(secret, body_without_signature, signature)` 验签。
  请求/响应字段与错误码见 `server/cloud_location_service.py` 与对应测试。

## 3. C ABI 调用速查

```c
#include "location_sdk/c_api.h"

ls_engine* engine = ls_engine_create_with_plugin_names_v2(
    &origin, NULL,
    NULL, NULL, NULL, NULL, NULL,
    "enu_bias_correction", "network_fallback_policy", "barometric_floor_indoor");

ls_indoor_state indoor;
ls_engine_ingest_barometer(engine, t, 1013.25, 1, &indoor);
// indoor.valid / indoor.floor_known / indoor.floor / indoor.indoor / indoor.floor_id / indoor.source

ls_integrity_decision d;
ls_integrity_evaluate(LS_INTEGRITY_DEVELOPER_OPTIONS, 1.0, 1, 1, "strict_integrity", &d);
// d.allowed == 0, d.reason == "developer_options"

// 扩展构造：一次性传入插件名、correction/source_policy/indoor 参数
ls_extended_engine_config ext = {0};
ext.base = (ls_engine_config){0};
ext.base.correction_algorithm = "enu_bias_correction";
ext.base.source_policy_algorithm = "network_fallback_policy";
ext.base.indoor_algorithm = "barometric_floor_indoor";
ext.correction = "enu_bias_correction";
ext.source_policy = "network_fallback_policy";
ext.indoor = "barometric_floor_indoor";
ext.correction_east_m = 0.35;
ext.correction_accuracy_scale = 0.2;
ext.source_fallback_after_s = 3.0;
ext.allow_network_sources = 1;
ls_engine* engine2 = ls_engine_create_ex(&origin, &ext);

ls_engine_set_correction(engine2, 0.5, -0.2, 0.0, 0.2);
ls_engine_set_source_policy(engine2, 3.0, 0.85, 1.5, 1);
ls_engine_calibrate_barometer(engine2, 1013.25);
ls_engine_ingest_fingerprint(engine2, t, "wifi:corp-hq-f3", &indoor);

int consistent = 0; double gap_m = 0.0;
ls_source_consistency_check(1, 0, 0, t, 1, 20, 0, t, 150.0, 30.0, &consistent, &gap_m);
double rtk_scale = ls_rtk_accuracy_scale(4);  // 0.5 (RTK fixed)

ls_engine_destroy(engine2);
ls_engine_destroy(engine);
```

- 旧 `ls_engine_create_with_plugin_names` 仍可用，等价于 v2 的后三个参数传 `NULL`。
- 查询插件：`ls_algorithm_count/list` 返回 19 个内置插件；`ls_algorithm_default_name(category)`
  支持 0..8；`ls_engine_plugin_name` 支持 0..7（integrity 不属于引擎实例）。
- 旧 `ls_attendance_check_in_ex` 行为不变；`ls_attendance_result` 末尾新增 `integrity_risk_score`。

## 4. 新增插件标准步骤

1. 在 `core/include/location_sdk/<capability>.hpp` 定义配置、结果与继承 `Algorithm` 的接口；
   新类别在 `AlgorithmCategory` 追加枚举（C ABI 同步追加 `LS_ALGORITHM_*`）。
2. 实现插件类，提供 `name()`、`category()`、`reset()` 与能力方法。
3. 在 `core/include/location_sdk/algorithm_registry.hpp` 增加 Factory/register/create，
   在 `algorithm_registry.cpp` 补齐 default/has/list/list_all。
4. 在 `core/src/builtin_algorithms.cpp` 注册内置实现（默认插件 `is_default=true`）。
5. 若接入主链路：在 `EngineConfig`/`LocationEngine` 增加插件成员与配置，默认选默认插件，
   保持旧 API 结果不变；需要 C ABI 时新增 v2/扩展函数，不改旧结构字段顺序。
6. 在 `core/tests/` 新增测试覆盖默认行为、显式选择、错误参数/未知插件；平台端如暴露新方法，
   同步更新 Kotlin/Swift/ObjC/H5 包装与 smoke test。

## 5. GitHub Actions 验证流程

提交推送后手动触发（push 工作流监听 `main`，`sdk/unified-api` 分支需手动运行）：

```bash
git status
git add -A
git commit -m "feat(core): add must-have capability plugins (v0.4.0)"
# 若 SSH DNS 异常，先确认 IP 或使用：
# GIT_SSH_COMMAND="ssh -o HostName=20.205.243.160 -o HostKeyAlias=ssh.github.com" git push origin sdk/unified-api
git push origin sdk/unified-api

gh workflow run 472447787 -R wiseism/location-sdk --ref sdk/unified-api   # CI
gh workflow run 472475992 -R wiseism/location-sdk --ref sdk/unified-api   # Android Binding CI
gh workflow run 472475993 -R wiseism/location-sdk --ref sdk/unified-api   # H5 Binding CI
gh workflow run 472475994 -R wiseism/location-sdk --ref sdk/unified-api   # iOS Binding CI

gh run list -R wiseism/location-sdk --branch sdk/unified-api --limit 10
gh run view <run-id> -R wiseism/location-sdk --log-failed
```

验收标准：

- CI：core 单测（含 `test_capability_plugins`）、ASan/UBSan、纯 C API 消费者、考勤 CLI smoke 全部通过。
- Android Binding CI：JNI 宿主 smoke、Kotlin 编译、NDK 构建符号检查通过。
- H5 Binding CI：WASM 构建、Node smoke（版本 0.4.0）、PC/移动浏览器轨迹回归通过。
- iOS Binding CI：Swift/ObjC smoke（版本 0.4.0）、Swift 混编检查、轨迹回归通过。
- 如果系统 DNS 故障导致 gh 无法访问：可用 `gh auth token -u wiseism` 配合
  `curl.exe --resolve api.github.com:443:20.205.243.168 ...` 触发/查询，或修复网络后重试。

## 6. 常见问题排查

| 现象 | 排查 |
|---|---|
| 引擎创建失败，`ls_last_error()` 含 unknown ... algorithm | 检查插件名拼写与分类；确认是 correction/source_policy/indoor/integrity 哪一类；默认名见 `ls_algorithm_default_name` |
| Wi‑Fi 定位被拒 | 若使用 `network_fallback_policy` 且 `allow_network_sources=false` 会被拒；默认 `strict_source_policy` 不拒绝 |
| 高精度偏移被重复应用 | 只选一个 correction 插件；不要在外部先把同一偏移加到坐标又选 `enu_bias_correction` |
| 楼层不变化 | 确认 `has_pressure=true`、气压单位为 hPa、`floor_height_m` 合理、回差不过大；检查 `indoor_state().valid/floor_known` |
| 开发者选项导致 strict 被拒 | `strict_integrity` 会阻断全部标志；开发测试可改用 `rule_based_integrity` |
| 未知 integrity 插件 | `AttendanceService::check_in` 返回 `INVALID_CONFIG` / `unknown_integrity_algorithm`；检查 `AttendanceConfig::integrity_algorithm` |
| 云端评估总返回 disabled | 未设置 `LocationClientConfig::cloud_verifier`，或实现返回 `kDisabled/kUnavailable`；检查 `reason` |
| 云端服务请求返回 unsigned/签名校验失败 | 检查 `CLOUD_LOCATION_SECRET` 是否一致；验签需去掉响应中的 `signature` 字段后对剩余字段做 canonical JSON HMAC |
| 指纹插件无输出 | 确认选择了 `fingerprint_indoor` 且 `IndoorConfig::fingerprint_zones` 中存在与 `fingerprint_key` 完全相等的配置 |
| 考勤 strict 返回 `unverified_server_time` | 客户端未完成 `GET /v1/time` 验签，或未把 `server_time_verified` 置为 true；默认策略仅审计不阻断 |
| 版本断言失败 | 全仓库版本号必须一致：CMakeLists、version.hpp/cpp、pyproject、C API 注释、各端测试与 smoke |

## 7. 发布与回滚清单

- 版本号统一：`0.4.0`（`CMakeLists.txt`、`version.hpp`、`version.cpp`、`python/pyproject.toml`）。
- 兼容性：旧 C ABI 函数与结构体前缀字段未变；仅追加枚举值、函数与 `ls_attendance_result` 末尾字段。
  旧二进制若按旧头文件编译并重新链接需重新编译；源码级兼容。
- 回滚：`git revert <commit>` 后推送 `sdk/unified-api`，重新触发四条工作流；旧 `0.3.0` 行为由
  新插件默认值保证，回滚风险限于新增文件与枚举。
- 发布前更新：`docs/README.md` 索引、根 `README.md` 特性说明、`docs/plugins.md` 插件表与各端 README 版本号。
