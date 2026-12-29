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