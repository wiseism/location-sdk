# Python 参考实现

纯标准库（无第三方依赖）的算法原型与离线评估工具，对应 `core/` 的 C++ 实现：

| 模块 | 对应 C++ | 内容 |
|---|---|---|
| `coordinates.py` | `coordinates.cpp` | WGS84/ECEF/ENU、GCJ-02、BD-09、haversine/Vincenty |
| `kalman.py` | `kalman_filter.cpp` | 2D CV 卡尔曼、自适应 Q、卡方门限、Joseph 更新、RTS 平滑 |
| `fusion.py` | `fusion.cpp` | 时间衰减/可靠性/逆方差权重、Huber IRLS、协方差交集 |
| `geofence.py` | `geofence.cpp` | 圆/多边形 SDF、置信度概率、迟滞与停留状态机 |
| `metrics.py` | — | RMSE、CEP50/95、R95、围栏分类指标 |
| `simulator.py` | — | 合成轨迹 + GNSS/WiFi/基站测量 + 粗差 |
| `engine.py` | `location_engine.cpp` | 离线回放流水线（门控→融合→滤波→围栏） |

## 运行测试

```bash
PYTHONPATH=python python -m unittest discover -s python/tests -v
```

## 离线回放与评估

```bash
python tools/generate_dataset.py --out dataset.jsonl --duration 60
python tools/replay.py dataset.jsonl --fence-circle 0,0,20 --out report.json
```