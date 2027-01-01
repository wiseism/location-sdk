# 考勤打卡（Attendance Check-in）

面向“办公地点 x 米范围内算打卡成功”的真实需求，基于 LocationSDK 的
`LocationEngine` 实现。核心实现位于 `core/include/location_sdk/attendance.hpp`、
`core/src/attendance.cpp`，CLI 位于 `tools/cpp/attendance_cli.cpp`。

## 配置项

| 配置 | 字段 | 说明 |
|---|---|---|
| 办公地点 | `AttendanceConfig::office` | WGS-84 经纬度（`GeoPoint`） |
| 打卡半径 x 米 | `AttendanceConfig::radius_m` | 可配置，必须为有限正数；默认 50 m |
| 办公地点名称 | `AttendanceConfig::office_name` | 可选，写入纯文本记录 |

`radius_m` 每次调用 `AttendanceService(config).check_in(punch)` 时生效，不同配置
可得到不同结果（单测 `attendance_radius_configuration_controls_boundary` 覆盖）。

## 算法与 SDK 调用链

1. `AttendanceService::check_in` 校验配置与请求（非空用户编号、有限且在合法范围的
   经纬度/时间戳/精度）。
2. 以办公地点为原点创建 `LocationEngine`，并注册圆心 `(0, 0)`、半径
   `config.radius_m` 的圆形 `Geofence`。
3. 为了严格实现“x 米范围内都算成功”，围栏配置显式关闭概率门限并清零滞回：
   `use_confidence = false`、`enter_margin_m = 0`、`exit_margin_m = 0`、
   `min_dwell_ms = 0`、`exit_grace_ms = 0`。边界 `distance == x` 时
   `signed_distance_m == 0`，按 `>= 0` 判定为范围内。
4. 将上报位置封装为 `PositionMeasurement`，调用 `LocationEngine::ingest`
   经过 SDK 异常点门控、多源融合与 Kalman 滤波；随后读取
   `geofence_state("office")`。
5. 仅当测量被 SDK 接受且围栏状态为 `kInside` 时打卡成功（`SUCCESS`）；
   被异常点门控拒绝时返回 `INVALID_MEASUREMENT`，不会误判为成功。
   距离为 SDK 局部 ENU 平面下的水平距离（`hypot(east, north)`）。

## 结果状态

| status | success | 含义 |
|---|---|---|
| `SUCCESS` | true | 在 x 米范围内 |
| `OUTSIDE` | false | 超出 x 米范围 |
| `INVALID_MEASUREMENT` | false | 定位测量被 SDK 拒绝（如精度超过 100 m，reason=`invalid_accuracy`） |
| `INVALID_REQUEST` | false | 用户编号为空、位置/时间/精度非法 |
| `INVALID_CONFIG` | false | 办公地点非法或 `radius_m <= 0` |
| `REJECTED_INTEGRITY` | false | 设备完整性风险（模拟定位/虚拟定位 App/root/越狱/模拟器）或 `trust < 0.5`，reason 为 `mock_location` 等或 `untrusted_source` |

设备完整性位掩码定义在 `AttendanceIntegrityFlag`（与 C API `ls_attendance_integrity_flag` 一致）：
`mock_location=1`、`developer_options=2`、`usb_debugging=4`、`emulator=8`、
`rooted_or_jailbroken=16`、`virtual_location_app=32`。前四项中的阻断位
（mock/virtual/root/emulator）会拒绝打卡，其余仅写入审计不阻断（避免开发机插 USB 调试导致无法打卡）。

## P0 反作弊与服务端强制校验

- **端侧**：Android `IntegrityChecker` 检测 mock location（API 31+ `Location.isMock()`，旧版
  `isFromMockProvider()`）、开发者选项/ADB、模拟器、root 文件与已知虚拟定位包；iOS
  `AttendanceIntegrityChecker` / `LSIntegrityChecker` 使用 `CLLocation.sourceInformation`
  的 `isSimulatedBySoftware` / `isProducedByAccessory` 与越狱路径检测；H5 无可靠 OS 检测，依赖服务端。
  各端通过 `ls_attendance_check_in_ex(..., integrity_flags, ...)` 传给 core。
- **服务端**：`server/attendance_server.py` 是参考实现（Python 标准库 + SQLite），由服务端持有
  办公点和半径 x，校验 HMAC-SHA256 签名、±120 s 时间窗、nonce 防重放、按用户限流、
  完整性阻断位，重新计算 haversine 距离并落审计表；协议见 `server/README.md`。
- **逆地理编码**：Android `AddressResolver`、H5 `attendance.js`、iOS `AttendanceAddressResolver`
  / `LSAddressResolver` 统一使用 55 m 网格缓存（30 分钟）、并发请求合并、1100 ms 令牌桶、
  失败 30 s 内快速失败、1.5 s 超时；iOS 26+ 迁移到 MapKit `MKReverseGeocodingRequest`
  （`MKMapItem.address.fullAddress`），低版本回退 `CLGeocoder`。失败时 UI 文案为
  `暂未解析到街道地址（坐标 lat,lon）`，避免只显示裸坐标。

## 纯文本记录格式

每个打卡请求追加一行制表符分隔的纯文本，包含打卡时间、用户编号、定位地理地址：

```text
time=<time>\tuser_id=<id>\taddress=<latitude,longitude>\tresult=<status>\tdistance_m=<...>\tradius_m=<...>\toffice=<name>\taccuracy_m=<...>\tintegrity=<flag>
```

说明：离线 C++ SDK 不依赖网络逆地理编码，默认“定位地理地址”记录为 WGS-84 坐标文本
`latitude,longitude`（6 位小数）；调用方可通过 `AttendancePunch::address_text` 传入
逆地理编码得到的街道地址，此时 `result.address` 与纯文本记录中的 `address=` 字段使用
该街道地址，制表符/换行会被替换为空格并裁剪首尾空白，保证一行一条记录。
`append_attendance_record` 以追加模式写入文件（不存在时创建），并在末尾补换行。

Android 考勤 demo 会在打卡前异步解析地址（先系统 `Geocoder`，失败后回退到
OpenStreetMap Nominatim / BigDataCloud），解析成功则把中文街道地址传给 JNI 写入
`address=`，解析失败或超时才回退为坐标文本；界面同时显示当前定位地址和每条打卡
记录的地址/坐标。该解析需要 `INTERNET` 权限。

H5 考勤页 `h5/attendance.html` 使用同一套 WASM `AttendanceService`（embind
`attendanceCheckIn`）与安卓同款布局/配色，浏览器 `navigator.geolocation` 定位，
Nominatim → BigDataCloud 逆地理编码失败回退坐标，纯文本记录保存在 `localStorage`。

iOS 通过 C API `ls_attendance_check_in_ex` 暴露给 Swift `AttendanceService` 与 Objective-C
`LSAttendanceService` / 混编 `LXMObjCAttendanceService`，在 `ios/AttendanceDemo/` 提供同布局的
SwiftUI 考勤页（`CoreLocation` + P0 完整性检测 + 共享逆地理管线），纯文本记录追加到
Documents/attendance.log；CI 在 macOS host 上运行 `ios/test/AttendanceSmoke.swift`、
`ObjCAttendanceSmoke.m` 与 `MixedInteropSmoke.swift` 校验范围内成功、范围外、可配置半径 x
与模拟定位拒绝/审计，并用 iPhoneOS SDK 对 SwiftUI/OC/混编页面做 typecheck。

学习示例：`ios/ObjectiveCDemo/` 为纯 Objective-C + UIKit 版本（OC 封装 C API、
程序化 Auto Layout、CoreGraphics 自绘地图/按钮、CoreLocation 逆地理编码），
`ios/MixedDemo/` 为 Objective-C + Swift 双向混编版本（Bridging Header 让 Swift
调用 OC 服务；`@objc` Swift 类生成 `MixedDemo-Swift.h` 供 OC 调用并承载 SwiftUI 页面）。
两者分别在 iOS SDK 做类型检查、在 macOS host 运行
`ios/test/ObjCAttendanceSmoke.m` 与 `ios/test/MixedInteropSmoke.swift`。

CI 实际产物示例（`attendance-record` artifact）：

```text
time=2026-12-29T10:15:30+08:00	user_id=U1001	address=31.820600,117.227200	result=SUCCESS	distance_m=0.000	radius_m=50.000	office=Hefei HQ	accuracy_m=5.000	integrity=ok
time=2026-12-29T10:16:00+08:00	user_id=U1002	address=31.820600,117.228200	result=OUTSIDE	distance_m=94.677	radius_m=50.000	office=	accuracy_m=5.000	integrity=ok
```

## CLI 用法

```bash
./build/tools/cpp/attendance_cli \
  --office-lat 31.8206 --office-lon 117.2272 --radius-m 50 \
  --office-name "Hefei HQ" --user-id U1001 \
  --lat 31.8206 --lon 117.2272 --accuracy-m 5 --source gnss \
  --time 2026-12-29T10:15:30+08:00 \
  --log attendance.log
```

未传 `--time` 时使用当前 Unix 时间并格式化为 UTC `YYYY-MM-DDTHH:MM:SSZ`；
也支持 `--timestamp-s <epoch>`。解析/参数非法返回退出码 2，日志写入失败返回 3，
其余完成判定返回 0（结果通过输出与日志中的 `result=` 字段区分）。

## 测试与 GitHub Actions

- `core/tests/test_attendance.cpp` 新增 8 个单测：范围内成功与纯文本字段、范围外拒绝、
  半径配置项控制边界、异常精度测量拒绝、非法配置/请求、纯文本日志追加与追加失败、
  UTC 时间格式化、逆地理地址文本覆盖与空白回退，以及 `test_c_api.cpp` 的 C API
  `ls_attendance_check_in` 范围内/范围外/空参数用例。C++ 单测总数 74。
- `.github/workflows/ci.yml` 的 `core` job 新增 “Attendance check-in CLI smoke test”：
  在 runner 上编译 `attendance_cli`，执行范围内成功与范围外失败两次打卡，校验
  `result=SUCCESS` / `result=OUTSIDE`、日志 2 行，并上传 `attendance-record`
  artifact（含 `attendance.log` 与两次 CLI 输出）。
- 2026-12-29 提交 `4755d9d` 的验证结果：`CI` run `52494175631`（core、
  core-sanitizers、python 全通过，包含 ASan/UBSan 下运行新增单测）、
  `H5 Binding CI` run `52494175496` success、`Android Binding CI` run
  `52494175501` success；`iOS Binding CI` run `52494175503` 因 macOS runner
  排队处于 queued（iOS 核心静态库同样会编译新增的 `attendance.cpp`）。