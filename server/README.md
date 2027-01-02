# P0 考勤服务端强制校验网关（参考实现）

> 代码：`server/attendance_server.py`、`server/cloud_location_service.py`
> 测试：`server/test_attendance_server.py`、`server/test_cloud_location_service.py`
> 仅依赖 Python 3 标准库（HTTP + SQLite + HMAC），用于演示/回归测试，不是生产级网关。

## 为什么需要它

`LocationSDK` 的 `AttendanceService::check_in` 只负责端侧 UX 与本地日志；客户端上报的坐标、半径、距离都不可信。P0 要求把最终判定放到服务端：

- 办公点坐标与半径 `x` 由服务端配置（`offices.json`），**忽略客户端传的半径**；
- 校验 HMAC-SHA256 签名、时间窗（默认 ±120 s）、nonce 防重放；
- 按 `user_id` 限流（默认 60 s 内 5 次）；
- 拦截 `mock_location / virtual_location_app / rooted_or_jailbroken / emulator` 等风险环境；
- 支持 `default`/`strict` 完整性策略、多源一致性标志、服务器时间校验标志、风险分与证据包签名回执；
- 提供 `GET /v1/time` 可信服务器时间票据；
- SQLite 落结构化审计记录，供 `GET /v1/attendance/records` 查询。

## 考勤请求协议

`POST /v1/attendance/check-in`

```json
{
  "user_id": "U1001",
  "office_id": "hefei-hq",
  "latitude": 31.8206,
  "longitude": 117.2272,
  "accuracy_m": 5.0,
  "timestamp_s": 1800000000.0,
  "nonce": "nonce-00000001",
  "integrity_flags": 0,
  "trust": 1.0,
  "gnss_wifi_imu_consistent": true,
  "server_time_verified": true,
  "integrity_policy": "default",
  "signature": "<hex hmac-sha256>"
}
```

- `gnss_wifi_imu_consistent`、`server_time_verified` 缺省为按 `1/true` 处理以兼容旧客户端；
- `integrity_policy` 可选 `default`（默认）或 `strict`；
- 若提供上述可选字段，会纳入签名载荷（服务端按固定键顺序拼接），旧客户端仅传基础字段仍兼容。

基础签名原文固定格式（时间戳用 float 秒）：

```
{user_id}|{office_id}|{latitude:.6f}|{longitude:.6f}|{accuracy_m:.1f}|{timestamp_s:.3f}|{nonce}|{integrity_flags}|{trust:.2f}
```

`signature = hex(HMAC-SHA256(shared_secret, payload))`。`integrity_flags` 位定义与 C++ `AttendanceIntegrityFlag`、Android `IntegrityChecker` 一致：

| 位 | 值 | 含义 | default 策略 | strict 策略 |
|---|---|---|---|---|
| 0 | 1 | mock_location | 拒绝 + 审计 | 拒绝 |
| 1 | 2 | developer_options | 放行 + 审计 | 拒绝 |
| 2 | 4 | usb_debugging | 放行 + 审计 | 拒绝 |
| 3 | 8 | emulator | 拒绝 + 审计 | 拒绝 |
| 4 | 16 | rooted_or_jailbroken | 拒绝 + 审计 | 拒绝 |
| 5 | 32 | virtual_location_app | 拒绝 + 审计 | 拒绝 |
| 6 | 64 | vpn_or_proxy | 放行 + 审计 | 拒绝 |
| 7 | 128 | mock_time | 放行 + 审计 | 拒绝 |

完整性风险分（截断 `[0,1]`）：`min(1, 标志数*0.2 + 不一致*0.4 + trust<min_trust*0.3 + 未校验服务器时间*0.2)`。

## 响应与签名回执

- `200`：`SUCCESS`（范围内）或 `OUTSIDE`（范围外），响应字段含 `result`、`distance_m`、`integrity`、`integrity_flags`、`integrity_risk_score`、`integrity_policy`、`receipt`、`receipt_payload`、`server_time_s`；
- `GET /v1/time` → `200 {ok, server_time_s, receipt_payload, signature}`；
- `receipt` 是对 `receipt_payload`（规范化 JSON，键排序）计算的 HMAC-SHA256 十六进制签名；`verify_receipt(secret, payload, signature)` 返回 bool；
- `401 invalid_signature`；`403 integrity_violation`（带 `reason`，不消耗 nonce）；`409 replay_nonce`；`400 stale_timestamp/invalid_*/missing_fields`；`429 rate_limited`；`422 INVALID_MEASUREMENT` 或 `REJECTED_INTEGRITY`（低 trust，消耗 nonce）。

## 云端可选能力服务

`server/cloud_location_service.py` 是独立参考服务（默认离线可用，核心不依赖）：

- `POST /v1/cloud/geofence/evaluate`：圆/多边形围栏评估；
- `POST /v1/cloud/places/observe`：地点访问 dwell 状态机（OUTSIDE/ENTERED/DWELLING/VISIT_CONFIRMED/EXITED）；
- `POST /v1/cloud/trips/eta`：行程距离与 ETA（默认速度 12 m/s）；
- `GET /v1/cloud/events`、`GET /v1/cloud/audit`：事件/审计日志；
- `GET /healthz`：健康检查；
- 所有响应带 `signature`（排除 `signature` 字段后 canonical JSON 的 HMAC-SHA256），失败返回 `{ok:false,error,detail?}` 并使用对应 HTTP 状态码；审计与事件写入 SQLite。

## 启动与测试

```bash
# 考勤网关（默认 Hefei HQ, 50 m；可用 --offices offices.json 覆盖）
ATTENDANCE_SHARED_SECRET=change-me python3 server/attendance_server.py --port 8080 --db attendance.sqlite3

# 云端能力服务
CLOUD_LOCATION_SECRET=change-me python3 server/cloud_location_service.py --port 8090 --db cloud_location.sqlite3

# 运行全部服务端测试
python3 -m unittest server/test_attendance_server.py server/test_cloud_location_service.py -v
```

CI 的 `python` job 已执行 `python3 -m unittest discover -s server -p 'test_*.py' -v`。

## 与端侧 SDK 的关系

- 端侧用 `ls_attendance_check_in_ex` / `ls_attendance_check_in_ex2` 生成本地 `attendance.log` 可读副本，并透传 `integrity`、`integrity_risk_score` 等审计字段；
- 生产环境应由 App 在完成端侧定位后，按上述签名协议把同一组字段提交到本网关，以网关返回结果为准；
- 共享密钥必须由登录会话换取或放在安全存储中，不要硬编码进 H5/APK；H5 端无法可靠检测系统虚拟定位，必须依赖网关校验。
