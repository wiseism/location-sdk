# Location SDK 架构说明

## 目标

面向“智慧薪酬系统打卡定位”场景，同时具备通用定位 SDK 的算法深度：多源融合定位
（GNSS / WiFi / 基站 / 蓝牙 / IMU PDR），去漂移、卡尔曼滤波、坐标转换、围栏判定。
核心算法只在 `core/` 用 C++17 实现一次，各端通过绑定层复用，Python 仅作为算法
验证与离线评估的参考实现。

## 目录

```
location-sdk/
├── core/       C/C++ 核心定位引擎（算法 + 融合 + 滤波 + 插件注册表 + C ABI）
├── android/    Android 绑定层（Kotlin + JNI，暴露插件选择/目录查询）
├── ios/        iOS 绑定层（Swift + Objective-C 薄封装 + C 接口）
├── h5/         H5/Web 绑定（TypeScript + WASM/embind，暴露插件构造与目录）
├── python/     算法验证、数据分析、离线评估（纯 Python 参考实现）
├── matlab/     算法原型（坐标转换 / 卡尔曼 / 围栏概率）
├── tools/      轨迹回放、合成数据生成、性能基准、纯 C API 消费者示例
├── scripts/    构建与检查脚本
└── docs/       接口文档、算法说明、插件指南、性能数据
```

## 可插拔算法层

`LocationEngine` 不再直接拥有具体算法成员，而是通过 `AlgorithmRegistry` 按名称
创建五类插件（详见 [plugins.md](plugins.md)）：

```
EngineConfig(plugin names)
        │
        ▼
AlgorithmRegistry ──▶ outlier  plugin ──▶ fusion plugin ──▶ filter plugin ──▶ estimate
   (mutex, factories)       │                                     ▲
                            └──▶ pdr plugin ──────────────────────┘（GNSS 缺失回退）
                                                         │
                                                         ▼
                                              geofence plugin / 每个围栏独立实例
```

- 抽象接口：`OutlierAlgorithm`、`FusionAlgorithm`、`FilterAlgorithm`、
  `PdrAlgorithm`、`GeofenceAlgorithm`，均继承 `Algorithm`。
- 内置默认名：`hampel_speed_gate`、`weighted_irls`、`kalman_cv`、`weinberg_pdr`、
  `hysteresis_sdf`；另提供 `speed_gate`、`weighted_mean`、`kalman_cv_fixed_q`、
  `fixed_stride_pdr`、`instant_geofence` 作为可切换实现。
- C++ 宿主可调用 `AlgorithmRegistry::instance().register_*()` 注册自定义算法；
  C ABI 与各端通过 `ls_algorithm_list` / `ls_engine_create_with_plugin_names` /
  `ls_engine_plugin_name` 发现、选择、查询插件。
- 兼容：省略插件名时解析为类别默认实现；未知名称在 C++ 抛 `std::invalid_argument`，
  C ABI 返回 `NULL` 并写入 `ls_last_error()`。

## 核心数据流

```
位置测量（GNSS NMEA / WiFi / Cell / BLE / PDR）
        │
        ▼
坐标转换（WGS84/GCJ-02/BD-09 → 局部 ENU，原点为引擎构造时的参考点）
        │
        ▼
异常点检测（非有限值 / 精度门限 / 隐含速度 / 绝对跳变 / Hampel / 批次密度）
        │
        ▼
多源融合（0.75s 滑动窗口；逆方差权重×trust×时间衰减；Huber IRLS；两源协方差交集）
        │
        ▼
卡尔曼滤波（二维 CV，自适应 Q，NIS 卡方门限，Joseph 更新，可离线 RTS 平滑）
        │
        ▼
输出估计（经纬度、ENU、速度、精度）──▶ 电子围栏状态机（圆/多边形 SDF + 置信度 + 迟滞 + 停留 + 宽限）
        ▲
        └── GNSS 缺失超时后，PDR（峰值计步 + Weinberg 步长 + 陀螺航向 + 静止偏置跟踪）回退输出
```

## 模块与文件

| 模块 | 头文件 | 实现 | 职责 |
|---|---|---|---|
| 基础类型/矩阵 | `types.hpp`, `detail/matrix.hpp` | header-only | 地理点、局部坐标、4x4 定长矩阵 |
| 坐标转换 | `coordinates.hpp` | `coordinates.cpp` | WGS84/ECEF/ENU、GCJ-02、BD-09、Vincenty 距离、方位 |
| NMEA 解析 | `nmea.hpp` | `nmea.cpp` | 增量 GGA/RMC/GSA 解析与 XOR 校验和 |
| 卡尔曼滤波 | `kalman_filter.hpp` | `kalman_filter.cpp` | 二维 CV 线性卡尔曼 + 自适应 Q + 门限 + RTS |
| 异常点检测 | `outlier_detector.hpp` | `outlier_detector.cpp` | 多级门控与批次过滤 |
| 多源融合 | `fusion.hpp` | `fusion.cpp` | 权重模型、Huber IRLS、协方差交集 |
| 电子围栏 | `geofence.hpp` | `geofence.cpp` | 圆/多边形 SDF、概率、迟滞状态机、停留 |
| PDR | `pdr.hpp` | `pdr.cpp` | 计步、步长、航向、偏置跟踪 |
| 引擎编排 | `location_engine.hpp` | `location_engine.cpp` | 通过注册表创建并编排各算法插件、管理状态与事件队列 |
| 插件接口与注册表 | `algorithm_base.hpp`, `algorithm.hpp`, `algorithm_registry.hpp` | `algorithm_registry.cpp`, `builtin_algorithms.cpp` | 算法抽象接口、内置实现注册、运行时发现/选择/自定义注册 |
| C API | `c_api.h` | `c_api.cpp` | 供各语言绑定使用的稳定 C ABI（含插件目录与字符串工厂） |
| 版本 | `version.hpp` | `version.cpp` | 版本字符串 |

`core/CMakeLists.txt` 使用 `GLOB CONFIGURE_DEPENDS` 收集 `src/*.cpp` 与 `tests/test_*.cpp`，
新增功能文件后无需手改 CMake；编译开启 `-Wall -Wextra -Wpedantic -Wshadow -Wconversion`。

## 绑定层

| 目录 | 绑定方式 | 状态 |
|---|---|---|
| `android/` | JNI（`location_sdk_jni.cpp`）+ Kotlin `LocationEngine` | CI：宿主 JNI 冒烟 + 整条轨迹回归、Kotlin 编译、NDK arm64-v8a/x86_64 构建与符号校验 |
| `ios/` | C header modulemap + Swift `LocationEngine` | CI：iOS arm64 核心静态库构建 + Swift 类型检查 + macOS 宿主整条轨迹回归 |
| `h5/` | Emscripten embind + TypeScript 加载器 | CI：WASM 构建 + Node 冒烟 + 整条轨迹回归 |
| `python/` | 纯 Python 参考实现（非 ctypes 绑定） | CI：单测 + 离线回放 |
| `matlab/` | 三个算法原型函数 | 交叉验证用 |

绑定层不重复实现算法，全部调用 `c_api.h`。Android、iOS、H5 分别由
`.github/workflows/android.yml`、`ios.yml`、`h5.yml` 独立验证；
Kotlin/Swift 端到端 UI 测试与 TypeScript 类型检查仍由宿主工程负责。

## 线程模型与边界

- `LocationEngine` / `ls_engine` **非线程安全**：典型用法是每个定位工作线程独占一个实例。
- 所有字符串 ID 在 C API 中为 `char[64]`（含终止符），超长 ID 截断存储。
- 引擎构造时以 `origin` 建立局部 ENU 平面；所有围栏几何均在该本地平面内定义，适合
  单城市/园区级（数十公里内）打卡围栏；跨超大范围需重新创建引擎或换参考原点。
- 不内置网络、权限、地图瓦片与后台保活；这些属于宿主 App 职责。