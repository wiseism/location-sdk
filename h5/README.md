# H5 / Web 绑定层（TypeScript + WASM）

核心算法用 Emscripten 把 `core/` 编译为 WASM，TypeScript 只做加载与类型声明，
避免“三端三套定位算法”。

## 构建

```bash
emcmake cmake -S h5 -B build-h5 -DCMAKE_BUILD_TYPE=Release
cmake --build build-h5
```

产物：`build-h5/location_sdk.js` + `location_sdk.wasm`。

## 类型与调用

见 `src/index.ts`：`createLocationSdkModule()` 返回带 `Engine` 类的模块，
接口与 C API 对齐（addCircleFence / addPolygonFence / ingest / pollEvents / geofenceState）。

## 测试

```bash
# 构建后（需 Emscripten）
node h5/test/smoke.cjs build-h5/location_sdk.js
python3 tools/generate_dataset.py --out benchmark_results/dataset.jsonl --duration 60 --seed 42
node h5/test/trajectory.cjs build-h5/location_sdk.js benchmark_results/dataset.jsonl benchmark_results/h5_trajectory_report.json
```

`trajectory.cjs` 会对整条 60 s 轨迹断言 RMSE、平均误差、CEP50/CEP95、最大误差、
相对原始 GNSS 的 RMSE 改善以及圆围栏 `entered`/`exited` 事件时刻；CI 中由
`.github/workflows/h5.yml` 自动执行并上传 `h5-trajectory-report`。

浏览器层由 `browser.html` + `browser-harness.js` 在 headless Chromium 中运行，
`h5.yml` 分别用桌面视口/UA 与移动端视口/DPR/Mobile UA 跑 PC Web、手机 Web 两套
profile，再由 `check_browser_report.cjs` 校验并输出报告（artifact
`web-browser-trajectory-reports`）。

## 考勤打卡 UI（对齐 Android 端）

`h5/attendance.html` + `attendance.css` + `attendance.js` 是与 Android 考勤 demo
同布局同配色的 Web 考勤页（蓝渐变头部、大号圆形时钟打卡按钮、定位示意地图、
距离进度条、街道地址、打卡记录卡片、可折叠考勤设置与纯文本记录）。

- 通过 `module.attendanceCheckIn(...)` 调用 WASM 编译的 C++ `AttendanceService`，
  办公地点可配置 x 米范围内判定成功，纯文本记录保存在浏览器 `localStorage`
  （key `location_sdk_attendance_log_v1`）。
- 真实浏览器使用 `navigator.geolocation`（需要 HTTPS 或 localhost），随后异步
  逆地理编码（Nominatim → BigDataCloud），失败或超时 4 秒回退为 WGS-84 坐标。
- 浏览器 Geolocation 不暴露真实底层来源，考勤页默认上报 `source=6 (Fused)`；若宿主
  明确知道来源（例如原生桥接传入 GNSS/Wi-Fi/基站结果），可通过页面参数
  `?source=gnss|wifi|cell|fused` 或数字 `0..6` 覆盖，避免把融合定位误标为 GNSS。
- CI 用 headless Chromium 分别以 PC 与移动端 profile 自动打卡（页面支持
  `test=1&autoPunch=1&mockLat=...&mockLon=...&mockAddress=...&source=...` 测试参数），
  由 `h5/test/check_attendance_dom.cjs` 校验 UI 区块、结果、中文街道地址与响应式布局。

## 统一对外 API（v0.4.0，Mars 风格）

```ts
const sdk = await LocationSdk.load('/wasm/location_sdk.js');
const client = sdk.createClient({
  origin: { latitudeDeg: 31.8206, longitudeDeg: 117.2272, altitudeM: 30 },
  plugins: { filter: 'kalman_cv_fixed_q', geofence: 'instant_geofence' },
  enablePdr: true,
});
if (!client) throw new Error(sdk.lastError());
client.addCircleFence('office', { eastM: 0, northM: 0 }, 50);
const est = client.ingest({
  timestampS: 0, latitudeDeg: 31.8206, longitudeDeg: 117.2272, accuracyM: 5.0,
});
const events = client.pollEvents();
const attendance = sdk.createAttendanceService({
  office: { latitudeDeg: 31.8206, longitudeDeg: 117.2272, altitudeM: 30 },
  radiusM: 50, officeName: 'Hefei HQ',
}).checkIn({
  userId: 'U1001',
  position: { latitudeDeg: 31.8206, longitudeDeg: 117.2272, altitudeM: 30 },
  timestampS: 1700000000,
  addressText: '安徽省合肥市蜀山区黄山路1号',
});
client.close();
```

详见 [../docs/unified_api.md](../docs/unified_api.md)。

## 可插拔算法（v0.4.0）

```js
const mod = await createLocationSdkModule();
const engine = new mod.Engine(
  31.8206, 117.2272, 30.0,
  'speed_gate', 'weighted_mean', 'kalman_cv_fixed_q', 'fixed_stride_pdr', 'instant_geofence');
if (!engine.valid()) console.error(mod.lastError());
console.log(engine.activePlugins(), mod.algorithmCatalog().size(), mod.defaultPlugins());
```

三参数 `new mod.Engine(lat, lon, alt)` 保持默认插件行为；八参数选择插件，
十一参数同时配置 `enablePdr, fusionWindowS, gnssGapPdrAfterS`。
详见 [../docs/plugins.md](../docs/plugins.md)。