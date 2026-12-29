# 性能与精度数据

以下数据全部来自 GitHub Actions 实跑（`ubuntu-latest`，CMake `Release`，`-O3` 级别优化），
不在本地 Win11/WSL 编译。对应提交：`525937d`，CI run `52445486990`（success）。

## 1. 核心算法微基准（C++ `tools/cpp/benchmark.cpp`）

| 操作 | 迭代次数 | p50 (µs) | p95 (µs) | p99 (µs) | 吞吐 (ops/s) |
|---|---:|---:|---:|---:|---:|
| 大地坐标 ↔ 局部 ENU 往返 | 200,000 | 0.330 | 0.331 | 0.431 | 2,730,067 |
| 卡尔曼单步 predict+update | 200,000 | 14.857 | 16.350 | 24.425 | 66,933 |
| 异常点检测单次 | 200,000 | 0.110 | 0.121 | 0.151 | 7,113,687 |
| 4 源 Huber 融合 | 100,000 | 0.141 | 0.151 | 0.151 | 5,663,166 |
| 圆形围栏更新 | 200,000 | 0.090 | 0.091 | 0.110 | 8,499,828 |
| 8 顶点多边形围栏更新 | 100,000 | 0.350 | 0.361 | 0.521 | 2,592,551 |
| 引擎完整 ingest（GNSS+围栏） | 50,000 | 17.954 | 18.775 | 26.830 | 57,389 |
| PDR IMU 更新 | 200,000 | 0.090 | 0.101 | 0.130 | 8,163,670 |

解读：

- 引擎端到端单次 ingest 约 18 µs（p50），吞吐约 5.7 万次/秒；手机端 1~10 Hz 定位频率下
  CPU 占用可忽略。
- 卡尔曼单步 14.9 µs 是端到端的主要成本（4x4 无堆分配矩阵 + Joseph 更新）；异常检测、
  围栏判定均为亚微秒级。
- 结果由 CI 每次 push 重新生成并上传为 `benchmark-result` artifact（`benchmark_results/benchmark.json`）。

## 2. 合成轨迹离线回放精度（Python 参考实现）

数据集：`tools/generate_dataset.py --duration 60 --seed 42`，起点合肥
(31.8206, 117.2272, 30 m)，从圆形围栏外侧 -80 m 处以 3 m/s 向东穿过圆心
（半径 20 m 圆，t≈20 s 入内，t≈33.3 s 离开）。共 87 条测量：GNSS 61（σ=5 m，3% 粗差
跳变 150 m）、WiFi 20、Cell 6；另有 6 条精度超限被拒。

| 指标 | 原始 GNSS（61 条） | 融合+滤波后（80 条） | 改善 |
|---|---:|---:|---:|
| 2D RMSE | 19.929 m | 4.374 m | **-78.1%** |
| 平均误差 | 8.979 m | 3.790 m | -57.8% |
| CEP50 | 6.274 m | 3.557 m | -43.3% |
| CEP95 | 13.310 m | 7.928 m | -40.4% |
| 最大误差 | 144.113 m | 9.871 m | -93.2% |

- 粗差（150 m 跳变）被异常门控拦截；`rejected` 统计：`invalid_accuracy=6`（Cell 精度 120 m
  超过 100 m 门限）、`implied_speed=1`。
- 围栏事件：`circle` 在 t=22.0 s 触发 `entered`，t=32.1 s 触发 `exited`，与真值穿越时刻
  偏差约 1~2 s（由停留与 GPS 采样间隔决定，无抖动重复事件）。
- 结果由 CI 上传为 `replay-report` artifact（`replay_report.json` + `dataset.jsonl`）。

## 3. 复现命令

```bash
gh run download <run-id> -R wiseism/location-sdk -D artifacts
cat artifacts/benchmark-result/benchmark.json
cat artifacts/replay-report/replay_report.json
```

或本地（需自行具备工具链）：

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build --parallel
ctest --test-dir build --output-on-failure
./build/tools/cpp/location_benchmark
PYTHONPATH=python python -m unittest discover -s python/tests -v
PYTHONPATH=python python tools/generate_dataset.py --out dataset.jsonl
PYTHONPATH=python python tools/replay.py dataset.jsonl --fence-circle 0,0,20
```