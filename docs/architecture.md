# Location SDK 架构说明

## 目标

面向"智慧薪酬系统打卡定位"场景，同时具备通用定位 SDK 的算法深度：多源融合定位
（GNSS / WiFi / 基站 / 蓝牙 / IMU PDR），去漂移、卡尔曼滤波、坐标转换、围栏判定。
核心算法只在 `core/` 用 C++17 实现一次，各端通过绑定层复用。

## 目录

```
location-sdk/
├── core/       C/C++ 核心定位引擎（算法 + 融合 + 滤波）
├── android/    Android 绑定层（Kotlin + JNI）
├── ios/        iOS 绑定层（Swift + C 接口）
├── h5/         H5/Web 绑定（TypeScript + WASM）
├── python/     算法验证、数据分析、离线评估（纯 Python 参考实现）
├── matlab/     算法原型（坐标转换 / 卡尔曼）
├── tools/      轨迹回放、合成数据生成、性能基准
├── scripts/    构建与检查脚本
└── docs/       接口文档、算法说明、性能数据
```

## 核心数据流

```
位置测量（GNSS / WiFi / Cell / BLE / PDR）
        │
        ▼
坐标转换（WGS84/GCJ-02/BD-09 → 局部 ENU）
        │
        ▼
异常点检测（精度门限 / 速度门限 / Hampel / 马氏距离）
        │
        ▼
多源融合（时间衰减权重 / IRLS-Huber / 协方差交集）
        │
        ▼
卡尔曼滤波（CV 模型 + 自适应过程噪声 + 卡方门限 + RTS 平滑）
        │
        ▼
输出估计（经纬度、精度、协方差）──▶ 电子围栏状态机（圆/多边形 + 置信度 + 停留）
```

## 模块与文件

| 模块 | 头文件 | 职责 |
|---|---|---|
| 基础类型/矩阵 | `types.hpp`, `detail/matrix.hpp` | 地理点、局部坐标、小维度定长矩阵 |
| 坐标转换 | `coordinates.hpp` | WGS84/ECEF/ENU、GCJ-02、BD-09、测距与方位 |
| NMEA 解析 | `nmea.hpp` | GGA/RMC/GSA 解析与校验 |
| 卡尔曼滤波 | `kalman_filter.hpp` | 二维 CV 扩展卡尔曼 + 自适应 Q + 门限 + RTS |
| 异常点检测 | `outlier_detector.hpp` | 速度/精度/马氏/Hampel 多级门控 |
| 多源融合 | `fusion.hpp` | 权重模型、加权最小二乘、Huber IRLS、协方差交集 |
| 电子围栏 | `geofence.hpp` | 圆/多边形 SDF、置信度、迟滞状态机、停留判定 |
| PDR | `pdr.hpp` | 计步（峰值检测）、Weinberg 步长、陀螺航向 |
| 引擎编排 | `location_engine.hpp` | 把上述模块串成可用的定位引擎 |
| C API | `c_api.h` | 供各语言绑定使用的稳定 C ABI |

> 后续功能点随提交逐步补齐，本文件同步更新。