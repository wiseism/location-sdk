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
  增大 `pressure_hysteresis_hpa` 防止楼层抖动。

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
服务端验签和重试队列按任务清单 P1-16/P1-17 实施。

## 3. C ABI 调用速查

```c
#include "location_sdk/c_api.h"

ls_engine* engine = ls_engine_create_with_plugin_names_v2(
    &origin, NULL,
    NULL, NULL, NULL, NULL, NULL,
    "enu_bias_correction", "network_fallback_policy", "barometric_floor_indoor");

ls_indoor_state indoor;
ls_engine_ingest_barometer(engine, t, 1013.25, 1, &indoor);
// indoor.valid / indoor.floor_known / indoor.floor / indoor.indoor

ls_integrity_decision d;
ls_integrity_evaluate(LS_INTEGRITY_DEVELOPER_OPTIONS, 1.0, 1, 1, "strict_integrity", &d);
// d.allowed == 0, d.reason == "developer_options"

ls_engine_destroy(engine);
```

- 旧 `ls_engine_create_with_plugin_names` 仍可用，等价于 v2 的后三个参数传 `NULL`。
- 查询插件：`ls_algorithm_count/list` 返回 18 个内置插件；`ls_algorithm_default_name(category)`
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
| 版本断言失败 | 全仓库版本号必须一致：CMakeLists、version.hpp/cpp、pyproject、C API 注释、各端测试与 smoke |

## 7. 发布与回滚清单

- 版本号统一：`0.4.0`（`CMakeLists.txt`、`version.hpp`、`version.cpp`、`python/pyproject.toml`）。
- 兼容性：旧 C ABI 函数与结构体前缀字段未变；仅追加枚举值、函数与 `ls_attendance_result` 末尾字段。
  旧二进制若按旧头文件编译并重新链接需重新编译；源码级兼容。
- 回滚：`git revert <commit>` 后推送 `sdk/unified-api`，重新触发四条工作流；旧 `0.3.0` 行为由
  新插件默认值保证，回滚风险限于新增文件与枚举。
- 发布前更新：`docs/README.md` 索引、根 `README.md` 特性说明、`docs/plugins.md` 插件表与各端 README 版本号。
