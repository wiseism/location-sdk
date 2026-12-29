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