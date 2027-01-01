# P0 考勤服务端强制校验网关（参考实现）

> 代码：`server/attendance_server.py`；测试：`server/test_attendance_server.py`
> 仅依赖 Python 3 标准库（HTTP + SQLite + HMAC），用于演示/回归测试，不是生产级网关。

## 为什么需要它

`LocationSDK` 的 `AttendanceService::check_in` 只负责端侧 UX 与本地日志；客户端上报的坐标、半径、距离都不可信。P0 要求把最终判定放到服务端：

- 办公点坐标与半径 `x` 由服务端配置（`offices.json`），**忽略客户端传的半径**；
- 校验 HMAC-SHA256 签名、时间窗（默认 ±120 s）、nonce 防重放；
- 按 `user_id` 限流（默认 60 s 内 5 次）；
- 拦截 `mock_location / virtual_location_app / rooted_or_jailbroken / emulator` 等风险环境；
- 服务端重新计算距离并判定 `SUCCESS / OUTSIDE / REJECTED_INTEGRITY / INVALID_MEASUREMENT`；
- SQLite 落结构化审计记录，供 `GET /v1/attendance/records` 查询。

## 请求协议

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
  "signature": "<hex hmac-sha256>"
}
```

签名原文固定格式（各端必须按同样格式拼接，时间戳用 float 秒）：

```
{user_id}|{office_id}|{latitude:.6f}|{longitude:.6f}|{accuracy_m:.1f}|{timestamp_s:.3f}|{nonce}|{integrity_flags}|{trust:.2f}
```

`signature = hex(HMAC-SHA256(shared_secret, payload))`。`integrity_flags` 位定义与 C++ `AttendanceIntegrityFlag`、Android `IntegrityChecker` 一致：

| 位 | 值 | 含义 | 服务端动作 |
|---|---|---|---|
| 0 | 1 | mock_location | 拒绝 + 审计 |
| 1 | 2 | developer_options | 放行 + 审计 |
| 2 | 4 | usb_debugging | 放行 + 审计 |
| 3 | 8 | emulator | 拒绝 + 审计 |
| 4 | 16 | rooted_or_jailbroken | 拒绝 + 审计 |
| 5 | 32 | virtual_location_app | 拒绝 + 审计 |

## 响应

- `200`：`SUCCESS`（范围内）或 `OUTSIDE`（范围外），`ok` 分别为 `true` / `false`（`result` 以服务端判定为准）；
- `401`：`invalid_signature`；
- `403`：`integrity_violation`，带 `reason`（如 `mock_location`）；
- `409`：`replay_nonce`；
- `400`：`stale_timestamp` / `invalid_*` / `missing_fields`；
- `429`：`rate_limited`；
- `422`：`INVALID_MEASUREMENT`（精度非法）或 `REJECTED_INTEGRITY`（`trust < 0.5`）。

## 启动与测试

```bash
# 启动（默认 Hefei HQ, 50 m；可用 --offices offices.json 覆盖）
ATTENDANCE_SHARED_SECRET=change-me python3 server/attendance_server.py --port 8080 --db attendance.sqlite3

# 运行单元测试 + HTTP 往返测试
python3 -m unittest server/test_attendance_server.py -v
```

CI 的 `python` job 已执行 `python3 -m unittest discover -s server -p 'test_*.py' -v`。

## 与端侧 SDK 的关系

- 端侧仍用 `ls_attendance_check_in_ex` 生成 `attendance.log` 纯文本可读副本，并携带 `integrity=<flag>` 审计字段；
- 生产环境应由 App 在完成端侧定位后，按上述签名协议把同一组字段提交到本网关，以网关返回结果为准；
- 共享密钥必须由登录会话换取或放在安全存储中，不要硬编码进 H5/APK；H5 端无法可靠检测系统虚拟定位，必须依赖网关校验。
