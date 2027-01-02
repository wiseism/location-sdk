# 全平台可插拔算法 SDK（v0.3.0）

从 `sdk/pluggable-platform` 分支起，`location-sdk` 不再把算法写死在
`LocationEngine` 的成员变量里，而是把每个算法抽象为可替换插件：引擎构造时按名称
从注册表创建，运行时可以发现、列出并切换算法。所有端（C++ / C / Android / iOS
Swift / iOS Objective-C / H5 TypeScript+WASM）共用同一份 C++ 核心与同一个插件注册表。

## 1. 设计目标

1. **一套算法核心，全平台复用**：核心逻辑仍只在 `core/` 用 C++17 实现一次，
   Android/iOS/H5 仅做绑定，不重复实现定位算法。
2. **每个算法独立可插拔**：异常点门控、多源融合、运动滤波、PDR、电子围栏五类
   算法各自有抽象接口与工厂，可在构造引擎时按名称替换。
3. **默认行为零回归**：不传插件名时自动使用原有默认实现，旧的三参数构造函数 /
   `ls_engine_create` 调用保持原有数值结果。
4. **可发现、可诊断**：提供算法目录、默认算法名、当前生效插件查询与最近一次失败原因，
   便于 UI 配置、A/B 实验和多端联调。
5. **可扩展**：C++ 宿主可在创建引擎前注册自定义插件；C ABI 与各平台绑定通过字符串
   名称选择已注册实现。

## 2. 插件类别与接口

头文件：`core/include/location_sdk/algorithm_base.hpp`、
`core/include/location_sdk/algorithm.hpp` 以及各算法头文件。

| 类别（C 枚举值） | 抽象接口 | 输入配置 | 核心职责 |
|---|---|---|---|
| `outlier`（0） | `OutlierAlgorithm` | `OutlierConfig` | 精度/跳变/隐含速度/Hampel 门控，返回 `OutlierDecision` |
| `fusion`（1） | `FusionAlgorithm` | `FusionConfig` | 逆方差/时间衰减加权、Huber IRLS、协方差交集 |
| `filter`（2） | `FilterAlgorithm` | `KalmanConfig` | 2D CV 卡尔曼预测/更新、NIS 门限、RTS 平滑 |
| `pdr`（3） | `PdrAlgorithm` | `PdrConfig` | 峰值计步、Weinberg 步长、陀螺/磁力计航向 |
| `geofence`（4） | `GeofenceAlgorithm` | `GeofenceConfig` | 圆/多边形 SDF、置信度、迟滞、停留/宽限状态机 |

公共基类 `Algorithm` 定义：

```cpp
class Algorithm {
 public:
  virtual ~Algorithm() = default;
  virtual const char* name() const noexcept = 0;
  virtual AlgorithmCategory category() const noexcept = 0;
  virtual void reset() = 0;
};
```

`LocationEngine` 内部持有各类接口的 `std::unique_ptr`，每个围栏也持有独立的
`std::unique_ptr<GeofenceAlgorithm>`，因此切换插件不会影响其他类别或围栏。

## 3. 内置算法

| 类别 | 名称 | 默认 | 说明 |
|---|---|---|---|
| outlier | `hampel_speed_gate` | 是 | 精度门 + 跳变守卫 + 隐含速度 + Hampel 步速滤波 |
| outlier | `speed_gate` | 否 | 跳过 Hampel 的轻量门控（低延迟/少误杀场景） |
| fusion | `weighted_irls` | 是 | 逆方差 + 来源可靠度 + 时间衰减 + Huber IRLS |
| fusion | `weighted_mean` | 否 | 去掉 Huber 重加权，仅加权均值 + 协方差更新 |
| filter | `kalman_cv` | 是 | 自适应过程噪声 + NIS 门限 + Joseph 更新 + RTS |
| filter | `kalman_cv_fixed_q` | 否 | 固定过程噪声的 CV 卡尔曼 |
| pdr | `weinberg_pdr` | 是 | Weinberg 步长 + 陀螺航向 + 静止偏置跟踪 |
| pdr | `fixed_stride_pdr` | 否 | 未显式配置步长时使用固定 0.7 m 步长 |
| geofence | `hysteresis_sdf` | 是 | 置信度 + 迟滞 + 停留 + 宽限的稳健围栏 |
| geofence | `instant_geofence` | 否 | 精确边界瞬时判定，忽略置信度/迟滞/停留 |

算法名常量定义在 `location_sdk::algorithm_names`，与 C ABI 字符串保持一致。

## 4. C++ 使用方式

### 4.1 选择内置插件

```cpp
#include "location_sdk/location_engine.hpp"

using namespace location_sdk;

GeoPoint origin{31.8206, 117.2272, 30.0};
EngineConfig cfg;
cfg.outlier_algorithm  = "speed_gate";
cfg.fusion_algorithm   = "weighted_mean";
cfg.filter_algorithm   = "kalman_cv_fixed_q";
cfg.pdr_algorithm      = "fixed_stride_pdr";
cfg.geofence_algorithm = "instant_geofence";

LocationEngine engine(origin, cfg);
// engine.config().outlier_algorithm == "speed_gate"
// 未知插件名会抛出 std::invalid_argument，并带上插件名
```

字段留空字符串等价于选择该类别默认实现。引擎构造完成后，`config()` 中保存的是
解析后的真实名称；`engine.outlier_detector().name()` 等也可查询具体实现名。

### 4.2 发现算法

```cpp
for (const AlgorithmDescriptor& d : AlgorithmRegistry::instance().list_all()) {
  // d.category, d.name, d.description, d.is_default
}
```

### 4.3 注册自定义插件（C++ 宿主）

```cpp
#include "location_sdk/algorithm_registry.hpp"

class MyOutlier final : public location_sdk::OutlierAlgorithm {
 public:
  const char* name() const noexcept override { return "my_outlier"; }
  void reset() noexcept override { /* 清理内部状态 */ }
  location_sdk::OutlierDecision check(const location_sdk::TimedLocalPoint& sample,
                                      double predicted_sigma_m) override {
    // 返回 accept=false + reason 即可拒绝样本
    return {};
  }
  bool has_reference() const noexcept override { return has_ref_; }
  const location_sdk::TimedLocalPoint& last_accepted() const noexcept override { return last_; }
  // ...
};

// 在创建引擎前注册一次；重复注册同名插件会覆盖旧工厂
location_sdk::AlgorithmRegistry::instance().register_outlier(
    "my_outlier", "custom outlier gate",
    [](const location_sdk::OutlierConfig&) {
      return std::make_unique<MyOutlier>();
    });

EngineConfig cfg;
cfg.outlier_algorithm = "my_outlier";
LocationEngine engine(origin, cfg);
```

其他类别对应 `register_fusion` / `register_filter` / `register_pdr` /
`register_geofence`。工厂函数签名见 `algorithm_registry.hpp`。注册表内部加锁，
创建插件时先复制工厂再在锁外调用，避免工厂回调注册表造成死锁。

## 5. C ABI

新增接口（`core/include/location_sdk/c_api.h`）：

```c
const char* ls_last_error(void);
int ls_algorithm_count(void);
int ls_algorithm_list(ls_algorithm_info* out, int max_count);
int ls_algorithm_exists(int category, const char* name);
const char* ls_algorithm_default_name(int category);

ls_engine* ls_engine_create_with_plugin_names(
    const ls_geo_point* origin, const ls_engine_config* config,
    const char* outlier, const char* fusion, const char* filter,
    const char* pdr, const char* geofence);

int ls_engine_plugin_name(const ls_engine* engine, int category,
                          char* out, int out_size);
```

- `ls_algorithm_info` 字段：`category`、`name[48]`、`description[160]`、`is_default`。
- `ls_engine_create_with_plugin_names` 中任意参数为 `NULL` 或空字符串时使用该类别的
  默认插件；未知名称返回 `NULL`，失败原因通过 `ls_last_error()` 获取。
- `ls_engine_plugin_name` 返回 1 表示写入成功，0 表示引擎为空、类别非法或缓冲区不足。
- `ls_engine_create` 与 `ls_engine_create_with_config` 行为不变，等价于全部使用默认插件。
- `ls_algorithm_default_name` 返回线程局部缓冲区中的字符串，下一次同线程调用可能覆盖。

## 6. Android（Kotlin + JNI）

`LocationEngine` 新增可选 `plugins: EnginePlugins` 参数，旧构造调用完全兼容：

```kotlin
val engine = LocationEngine(
    31.8206, 117.2272, 30.0,
    EnginePlugins(
        outlier = "speed_gate",
        fusion = "weighted_mean",
        filter = "kalman_cv_fixed_q",
        pdr = "fixed_stride_pdr",
        geofence = "instant_geofence"
    )
)
val active = engine.activePlugins
val catalog = LocationEngine.availableAlgorithms() // List<AlgorithmInfo>
```

- `EnginePlugins.default` 与内置默认名称一致。
- 传入未知插件名时构造函数抛出 `IllegalArgumentException`，消息包含原生
  `ls_last_error()` 细节。
- JNI 新方法：`nativeCreateWithPlugins`、`nativePluginNames`、`nativeAlgorithmCatalog`、
  `nativeLastError`。

## 7. iOS

### 7.1 Swift

```swift
let plugins = EnginePlugins(outlier: "speed_gate",
                            fusion: "weighted_mean",
                            filter: "kalman_cv_fixed_q",
                            pdr: "fixed_stride_pdr",
                            geofence: "instant_geofence")
let engine = LocationEngine(origin: origin, plugins: plugins)
let active = engine.activePlugins()              // EnginePlugins?
let catalog = LocationEngine.availableAlgorithms() // [AlgorithmInfo]
if !engine.isValid { /* 查看匹配失败原因：插件名错误 / 原生创建失败 */ }
```

`LocationEngine(origin:)` 不传 `plugins` 时使用 `.default`。未知插件名会得到
`isValid == false` 的引擎对象，此时 `activePlugins()` 返回 `nil`、所有操作安全失败。

### 7.2 Objective-C

`ios/ObjectiveCDemo/LSLocationEngine.h` 提供薄封装：

```objc
LSLocationEnginePlugins *plugins = [[LSLocationEnginePlugins alloc]
    initWithOutlier:@"speed_gate" fusion:@"weighted_mean" filter:@"kalman_cv_fixed_q"
               pdr:@"fixed_stride_pdr" geofence:@"instant_geofence"];
LSLocationEngine *engine = [[LSLocationEngine alloc] initWithOrigin:origin plugins:plugins];
LSLocationEnginePlugins *active = engine.activePlugins;
NSArray<LSAlgorithmInfo *> *catalog = [LSLocationEngine availableAlgorithms];
```

未知插件时 `engine.isValid == NO`，`engine.creationError` 包含具体插件名。

## 8. H5 / Web

JavaScript（WASM embind）：

```js
const mod = await createLocationSdkModule();
const catalog = mod.algorithmCatalog(); // vector<AlgorithmInfo>
const defaults = mod.defaultPlugins();
const engine = new mod.Engine(
  31.8206, 117.2272, 30.0,
  'speed_gate', 'weighted_mean', 'kalman_cv_fixed_q', 'fixed_stride_pdr', 'instant_geofence');
if (!engine.valid()) console.error(mod.lastError());
const active = engine.activePlugins();
```

TypeScript（`h5/src/index.ts`）：

```ts
const sdk = await LocationSdk.load('/wasm/location_sdk.js');
const client = sdk.createClient({
  origin: { latitudeDeg: 31.8206, longitudeDeg: 117.2272, altitudeM: 30 },
  plugins: { filter: 'kalman_cv_fixed_q', geofence: 'instant_geofence' },
});
console.log(client?.isValid, client?.activePlugins);
const catalog = sdk.availableAlgorithms();
```

`new mod.Engine(lat, lon, alt)` 三参数形式仍使用默认插件；八参数形式按
`outlier, fusion, filter, pdr, geofence` 顺序选择插件；十一参数形式在插件前增加
`enablePdr, fusionWindowS, gnssGapPdrAfterS` 完整引擎配置。统一 API 详见
[unified_api.md](unified_api.md)。

## 9. 兼容性与错误语义

| 场景 | 行为 |
|---|---|
| 省略 plugins / 传 `NULL` / 空字符串 | 使用该类别默认插件 |
| 名称已注册 | 创建对应插件实例 |
| 名称未注册 | C++ 抛 `std::invalid_argument`；C ABI 返回 `NULL` 且 `ls_last_error()` 含名称；Android `LocationSdk.createClient` 返回 `null`（旧 `LocationEngine` 抛异常）；iOS/ObjC/H5 统一入口返回 `nil`/`null`，旧引擎得到无效对象并暴露错误 |
| 重复注册同名插件 | 覆盖工厂，后续新引擎使用新实现；已创建引擎不受影响 |
| `reset()` | 调用当前插件自身的 `reset()` |
| 插件实例归属 | 每个引擎/围栏独占自己的插件实例，不共享状态 |

## 10. 新增一个算法的步骤

1. 在 `algorithm_base.hpp` / 对应算法头文件中确认接口方法。
2. 实现新类，继承对应抽象接口（例如 `OutlierAlgorithm`），实现 `name()`、
   `category()`（类别基类已提供）、`reset()` 及业务方法。
3. 在 `core/src/builtin_algorithms.cpp` 注册内置名，或由 C++ 宿主运行时注册。
4. 在 `core/tests/test_algorithms.cpp` 增加：目录发现、选择创建、行为差异、
   未知名称失败四类用例。
5. 若内置到所有平台，在 `h5/test/smoke.cjs`、`android/src/test/java/com/locationsdk/NativeEngine.java`、
   `ios/test/AttendanceSmoke.swift`、`ios/test/ObjCAttendanceSmoke.m` 中加入选择与查询断言。
6. 在本文档第 3 节与 `docs/api.md` 登记算法名称与兼容性。

## 11. CI 验证矩阵

| 工作流 | 覆盖内容 |
|---|---|
| `ci.yml` | C++ 单测新增 `test_algorithms.cpp`（注册表/默认切换/自定义插件/未知名称）；C API 新增目录/插件创建/查询/错误用例；sanitizers；纯 C 消费者调用新插件 ABI |
| `android.yml` | 宿主 JNI 冒烟调用 `nativeCreateWithPlugins` / `nativePluginNames` / `nativeAlgorithmCatalog` / `nativeLastError`；Kotlin 编译检查；NDK 与符号校验 |
| `ios.yml` | Swift/ObjC 类型检查；macOS 宿主 Swift 与 ObjC 冒烟验证目录、插件选择、`activePlugins` 与非法插件 |
| `h5.yml` | Node 冒烟与浏览器轨迹回归（默认 3 参数路径 + 八参数插件路径 + 错误路径） |
