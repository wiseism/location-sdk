# Location SDK 算法归纳与 2026 年 12 月工业界进展对比

- 盘点时间：2026-12-30
- 代码基线：`wiseism/location-sdk` `main`（`ae538d7`）
- 盘点范围：`core/` C++17 核心算法、`core/` C ABI、Android/H5/iOS 考勤与地址解析实现
- 说明：本文参数以当前源码为准。`docs/algorithms.md` 中有少量参数与实现漂移（例如最大速度、Hampel 阈值与衰减公式），本文已按源码纠偏，建议后续同步修订原文档。

---

## 1. 结论先行

1. **这套 SDK 的算法骨架是完整且自洽的“经典模型驱动管线”**：坐标转换 → NMEA 解析 → 多级异常门控 → 多源 Huber IRLS 融合 / 协方差交集 → 2D 常速卡尔曼（自适应 Q + NIS 门限 + Joseph 更新 + RTS 平滑）→ 圆/多边形 SDF 概率围栏状态机 → PDR 回退。对“办公室 x 米范围内考勤打卡”这一主场景，算法能力已经够用，且跨端一致性（C++ 单实现 + Android JNI / H5 WASM / iOS C ABI）做得比较扎实。
2. **与 2026 年 12 月工业界前沿相比，差距不在“滤波器和围栏”，而在更上游和更外围的六层**：
   - 观测量层级：我们只吃“已解算的位置”，工业界在走向原始观测/测距量（GNSS 原始观测 + RTK/PPP-B2b/HAS、UWB、BLE Channel Sounding、Wi-Fi 802.11az RTT、5G-A SRS）；
   - 融合模型层级：我们是位置级高斯加权 + Huber，工业界在走向紧耦合、因子图/迭代滤波、NLOS 识别与学习型自适应权重；
   - 安全与完好性层级：我们有几何/运动学粗差门控，但缺少设备端虚拟定位识别、GNSS 欺骗/干扰检测、服务端防重放与签名审计；
   - 室内/三维层级：我们是 2D 平面，工业界在推楼层级、室内外一体化和 3D 定位；
   - 平台合规与系统能力层级：Android 后台围栏政策、iOS 26 逆地理编码 API 迁移、耗电与后台调度；
   - 验证层级：我们主要是合成轨迹 + CI 回归，缺少真实路测/真实办公场景数据集与公开基准。
3. **不建议为了考勤场景去追厘米级 RTK 或 UWB 硬件**。考勤的核心风险是“代打卡/虚拟定位/地址不显示/边界抖动”，优先级应是：**防作弊与服务端校验（P0）→ 真实数据校准与紧耦合滤波（P1）→ 现代无线测量与室内外融合（P2）→ 端侧 AI 与 3D（P3）**。

---

## 2. 仓库算法归纳（以当前源码为准）

### 2.1 总体数据流

```
PositionMeasurement / NMEA / IMU
        │
        ├─ NMEA GGA/RMC/GSA 解析 + XOR 校验 + 精度建模
        │
        ▼
WGS-84 ↔ ECEF ↔ 局部 ENU（以引擎 origin 为原点）
        │
        ▼
OutlierDetector 多级门控
  非有限值 → 精度门限 → 绝对跳变 → 隐含速度 → Hampel 速度滑窗
        │（通过）
        ▼
MultiSourceFusion（0.75 s 窗口）
  trust × 来源可靠度 × 半衰期衰减 × (10/σ)² → Huber IRLS
  另提供两源网格搜索 / 多源近似协方差交集
        │
        ▼
KalmanFilter2D（状态 [px, py, vx, vy]，恒速模型）
  自适应过程噪声 + NIS 卡方门限 + Joseph 更新；离线可 RTS 平滑
        │
        ├─ 位置/速度/协方差 → 经纬度输出
        ├─ 更新全部 GeofenceMonitor（SDF + 置信度 + 迟滞/停留/宽限）
        └─ 同步 PDR 锚点；GNSS 缺口 ≥ 3 s 时由 IMU 输出 PDR-only 估计
```

### 2.2 各模块算法与关键参数

| 模块 | 算法要点 | 关键参数（源码默认值） | 主要源码 |
|---|---|---|---|
| 坐标与距离 | WGS-84 大地坐标 ↔ ECEF ↔ ENU；Vincenty 椭球反解，不收敛回退 haversine；WGS-84 ↔ GCJ-02 正向闭式 + 固定点迭代反解；GCJ-02 ↔ BD-09 闭式 + 固定点精修；国境内才做偏移 | \(a=6378137\) m，\(f=1/298.257223563\)；GCJ-02 反解最多 8 次迭代；BD-09 反解最多 8 次精修 | `core/src/coordinates.cpp` |
| NMEA 解析 | 支持 GGA/RMC/GSA，多 talker 前缀；严格 `*hh` XOR 校验；解析 UTC、经纬度、质量、卫星数、HDOP/PDOP/VDOP、速度、航迹角；GGA/RMC 驱动引擎，GSA 只更新状态 | 精度模型 `max(1.5, hdop×4.0)`，RTK fixed ×0.25、RTK float ×0.6、DGPS ×0.8、卫星数 1~3 ×2.0，下限 0.5 m | `core/src/nmea.cpp`、`location_engine.cpp` |
| 异常点检测 | 顺序门控：非有限值 → 精度合法性 → 首样本直接接受 → 跳变门限 → 隐含速度门限 → Hampel 速度滑窗；离线另有半径邻域密度过滤 | `max_speed_mps=40`、`speed_slack_m=8`、`max_horizontal_accuracy_m=100`、`max_jump_m=300`、`min_dt_s=1e-3`、`hampel_window=5`、`hampel_threshold=4.0`、`hampel_min_mad_mps=2.0`、`hampel_min_dt_s=0.5`、`density_radius_m=30`、`density_min_neighbors=3` | `core/src/outlier_detector.cpp` |
| 多源融合 | 权重 \(w_i = \text{trust}\cdot r_s\cdot 0.5^{(\text{age}/30)}\cdot (10/\max(\sigma,1))^2\)；先加权均值，再用 Huber 权重 IRLS（残差按 σ 归一化）；信息累加 \(v=1/\sum w_i/10^2\)；Kish 有效样本数；输出主导来源与贡献源数量；另有协方差交集：两源 200 点网格搜索最小 trace，多源按 trace 逆加权近似 | 来源可靠度：GNSS 1.0、Wi-Fi 0.75、Cell 0.45、BLE 0.85、PDR 0.65、Fused 1.0、Unknown 0.2；`half_life_s=30`、`max_age_s=120`、`huber_k=1.345`、`irls_iterations=15`、最小精度 1 m、参考精度 10 m | `core/src/fusion.cpp` |
| 卡尔曼滤波 | 2D 恒速（CV）模型；连续白噪声加速度过程噪声离散化；NIS 门限拒绝粗差；自适应过程噪声按 NIS/2 的 EMA 调 `q_scale`；Joseph 形式更新协方差；保存历史做 RTS 后向平滑 | `accel_noise_psd=1.5`、`max_predict_dt_s=5.0`、`gate_chi2=13.8155`（2 自由度 99.9%）、`adaptive_alpha=0.25`、`q_scale∈[0.1,25]`、初始位置 σ=10 m、初始速度 σ=2 m/s、`max_history=2000` | `core/src/kalman_filter.cpp` |
| 电子围栏 | 圆：\(\text{sdf}=r-\|p-c\|\)；多边形：边界算内、even-odd 射线法、SDF 取到各边最短距离并带符号；置信度用 \(\Phi(\text{sdf}/\sigma)\)（圆为径向高斯精确解，多边形为最近边近似）；状态机带进入/离开余量、置信度门限、最小停留、离开宽限 | 默认 `enter_margin_m=0`、`exit_margin_m=0`、`use_confidence=true`、`min_enter_confidence=0.85`、`max_exit_confidence=0.15`、`min_dwell_ms=0`、`exit_grace_ms=0` | `core/src/geofence.cpp` |
| PDR | 加速度模值经一阶低通估计重力，动态加速度峰谷计步；Weinberg 步长 \(L=K(a_{\max}-a_{\min})^{1/4}\)；陀螺 z 轴积分航向（方位角从北顺时针），静止时 EMA 跟踪零偏；磁力计最短弧一阶修正；每步沿航向推位 | `weinberg_k=0.45`、步长限幅 `[0.35,1.0]` m、`gravity_tau_s=0.25`、峰值 1.2 m/s²、谷值 0.3 m/s²、最小步间隔 0.25 s、静止判据 0.12 m/s²、`gyro_bias_alpha=0.02`、`magnetometer_gain=0.1` | `core/src/pdr.cpp` |
| 引擎编排 | `ingest` 统一投影 → 异常门控 → 融合窗口剪枝/入窗 → 融合 → 首次初始化滤波器，否则 predict+update → NIS 拒绝则返回 `kalman_gated` → 成功则更新 `last_fix`、PDR 锚点、围栏；`ingest_imu` 仅在启用 PDR、检测到步、滤波器已初始化、存在历史 fix 且 GNSS 缺口 ≥ 3 s 时输出 PDR-only | `fusion_window_s=0.75`、`enable_pdr=false`、`gnss_gap_pdr_after_s=3.0`、`pdr_drift_ratio=0.15`；PDR 精度 σ 随漂移距离线性放大，`accuracy_m=√2·σ` | `core/src/location_engine.cpp` |
| 考勤打卡 | 每次打卡用办公点作原点新建 `LocationEngine`，注册半径 x 的圆围栏并关闭置信度/余量/停留/宽限；先校验配置与请求，测距后 `ingest`；被拒返回 `INVALID_MEASUREMENT` 与原因；否则按 `distance <= radius_m` 判 `SUCCESS/OUTSIDE`；输出 TSV 纯文本记录 | 默认 `radius_m=50`，可配置 x；`plain_text` 字段：`time/user_id/address/result/distance_m/radius_m/office/accuracy_m`；地址为空回退 6 位小数坐标 | `core/src/attendance.cpp` |
| 平台地址解析 | Android：系统 Geocoder → Nominatim → BigDataCloud；H5：同链路带 4 s 超时；iOS：`CLGeocoder`；均失败回退坐标，iOS 26 已弃用 `CLGeocoder` | 4 s 超时、失败回退、无缓存/令牌桶 | `android-demo/.../AddressResolver.java`、`h5/attendance.js`、iOS 各 demo |

### 2.3 当前工程验证与实测数据（来自 `docs/performance.md`，均为 CI 结果）

- 合成轨迹：起点合肥，60 s，87 条测量（GNSS 61 条 σ=5 m 含 3% 跳变，Wi-Fi 20，Cell 6，另有 6 条精度超限）。三端（H5/Android/iOS）整轨迹回放结果一致：
  - 接受 77/87；2D RMSE **4.289 m**；平均误差 3.741 m；CEP50 **3.674 m**；CEP95 **7.601 m**；最大误差 9.798 m；相对原始 GNSS RMSE 改善 **78.5%**；圆围栏事件 `entered 23.0 s / exited 32.1 s`。
- 微基准（Linux Release）：完整 `ingest` p50 约 **17.95 µs**，5.7 万次/秒；卡尔曼单步 p50 约 14.86 µs；异常检测约 0.11 µs；4 源 Huber 融合约 0.14 µs。
- 局限：以上是**合成数据**与单机微基准，不能替代真实手机、真实办公环境、真实 GNSS 遮挡/多径场景的精度与功耗评估。

---

## 3. 2026 年 12 月国内外工业界进展

> 以下按技术方向归纳，事实均来自公开来源，链接见第 6 节。检索时间为 2026-12-30。

### 3.1 高精度 GNSS：从“单点 + 差分”走向“多频 + 星基 PPP + 原始观测”

- **北斗 PPP-B2b + Galileo HAS 联合解算达到 5 cm 水平精度**：中国石油大学团队 2026-12-16 在 *Sensors* 发表、12 月 23 日报道的 RTKNAVI-BH 开源扩展，基于 RTKLIB 原生解码北斗 PPP-B2b 与 Galileo HAS，无需互联网或本地 RTK 基站；青岛 7 天静态实验水平 RMS 5.0 cm、垂直 10.4 cm，相比单 Galileo HAS 水平误差降低 48.5%。
- **u-blox ZED-F20P 三频（L1/L2/L5）RTK + PPP-RTK**：面向工业与消费级高精度，RTK 标称 0.006 m + 1 ppm CEP，支持 SPARTN SSR 的 PPP-RTK 与 RTCM OSR 的 RTK。
- **车载高精度规模化**：2026-12-28 报道，2026 年前三季度国内城市 NOA 装车 288.79 万辆，带动 u-blox、ST、高通、和芯星通、华大北斗的高精度 GNSS 模组/芯片竞争；2025 年国内超 1 亿台乘用车搭载北斗定位导航设备。
- **国内消费端“载波相位 + 短距 + AI-PDR”**：华为星迹定位（2026-10-12 沟通会，11 月/12 月落地报道）采用海思短距芯片 + GNSS 载波相位测量，测距精度较传统提升 10 倍以上，车道级亚米级；通过 RTK + AI-PDR 融合支持运动场跑道级导航；截至 2026-11 已支持 50 万个商圈围栏、1.7 万栋室内定位建筑。

**对我们的含义**：我们的 NMEA 解析只取 GGA/RMC 的 PVT 结果，精度模型是经验式 `HDOP×4` 做质量分级，没有原始观测/载波相位/多频/星基增强输入，也没有 GNSS 完好性（RAIM/FDE）和欺骗检测。短期内考勤不需要 5 cm，但**可以把 GNSS 精度字段、RTK/DGPS 质量、卫星数、HDOP 与融合权重更精细地耦合**，并在户外考勤场景优先信任 RTK/PPP 高精度解。

### 3.2 室内定位与多无线融合：分层多无线架构成为主流

- **5G-A + AI + LiDAR SLAM 大型交通枢纽落地**：GSMA 2026 年 12 月报告，中兴、中国电信、南京新禾通感在南京南站用 5G-A SRS 信道图 + AI 定位模型 + LiDAR SLAM，实现约 3 m 室内定位；2026 年 9 月上线，已有 100 万用户，网约车平均等待时间从 20 分钟降到 4 分钟。复用现有 5G 室分，无需新增基础设施。
- **多技术融合的量化证据**：MDPI *Sensors* 2026-12-22 综述指出，在 5 组行人实测中，GNSS+UWB+IMU 融合在可用历元相对全站仪的水平 RMSE 达 0.34 m；另一组车辆试验中，将车辆运动/姿态加入入口切换规则后，切换响应时间从 12 s 降到 1 s。文章强调地下车库坡道、楼宇入口等“GNSS 退化但未完全拒止”的过渡带，测量仍可能有用，关键是质量检验和参考系一致性。
- **分层多无线（Wi-Fi/UWB/BLE 各司其职）**：EE Times Asia 2026-05 报道，Cisco 9176 AP 已把 GNSS、UWB、802.11az Wi-Fi 集成到单一 AP；802.11az NTB 依赖现有 AP 可达 30 cm~1 m；UWB（802.15.4z）典型 10~30 cm；BLE Channel Sounding 目标亚米级。竞争焦点从“哪种无线赢”转向“如何把异构无线整合进统一框架”（omlox 等）。
- **UWB 进入规模化采用期**：Wi-Fi NOW 2026-11 报道欧洲首届 UWB Summit：ABI 预测 UWB 设备出货从 2026 年约 5.97 亿增至 2030 年近 11.8 亿；802.15.4ab 相比 15.4z 链路预算提升约 20~30 dB，可覆盖数百米；企业 AP 内置 UWB 成为降低 RTLS 部署成本的主路径；同时明确 BLE Channel Sounding 是消费设备中的主要竞争者。

**对我们的含义**：我们的 `PositionSource` 已抽象出 GNSS/Wi-Fi/Cell/BLE/PDR/Fused，具备接多源的位置级接口，但**没有距离/角度/原始观测的观测模型**，也没有室内地图/楼层约束。工业界已经在用“5G SRS + AI + SLAM”和“UWB/BLE CS/Wi-Fi RTT + IMU 紧耦合”解决室内；我们若要进室内，应先把接口从“位置测量”升级为“观测测量”（距离、RSSI/CSI、TDoA/PDoA、原始 GNSS），否则只能做松耦合位置级加权。

### 3.3 BLE Channel Sounding 与 UWB 测距芯片/算法：从标准到商用

- **BLE Channel Sounding（Core 6.0）**：PBR（相位测距）+ RTT（往返时间，兼安全测距防中继攻击）。Bluetooth SIG 称目标厘米级，早期实现约 ±20 cm；IEEE SPS 2026-07 称 Android/iOS 多款手机已支持，实际预期 20~50 cm；Bluetooth 博客 2026-06 称 Google Pixel 10 已通过 Channel Sounding 提供安全距离估计，Android 有新的 RangingManager API。Core 6.2/6.3 继续增强安全、精度上报与效率。
- **芯片侧“定位计算引擎”上移**：NXP 2026-10-27 发布 KW43（车规数字钥匙）与 MCX W70（工业 IoT），内置 Localization Compute Engine，官方称测距算法处理加速近 45%，2027 Q2 更广泛供货。TI CC2755 集成 APU 与 NPU-CDE，可跑 MUSIC 等超分辨与神经网络后处理，在智能门锁演示中达到 sub-50 cm。
- **算法侧多锚点扩展**：arXiv 2026-11 的 RA-PDoA 让 1 个主动锚点做双向 CS、多个被动接收锚点监听同一传输，恢复信道响应后做超分辨时延估计；在人体遮挡下把 P90 定位误差从 175.3 cm 降到 95.5 cm，空中时间不随锚点数增长。

**对我们的含义**：BLE 在我们的融合里只是“位置源”且可靠度 0.85、标称精度 8 m，这其实是把 BLE 当成“位置点”而非“测距/测角量”。工业界的 BLE CS 是 20~50 cm 级测距，UWB 是 10~30 cm；如果我们未来要提升室内/会议区考勤精度，**应新增 RangeMeasurement / AngleMeasurement 观测类型与测距观测模型**，而不是继续用“BLE 位置点 + 固定可靠度”。

### 3.4 AI + PNT、5G/6G 定位与系统级融合

- **AI/ML 进入 PNT 主链路**：Keysight《PNT Report 2026》（2026-11）将“AI/ML 用于韧性混合 PNT”“LEO PNT”“6G ISAC”“量子惯导”等列为未来 2~5 年值得关注的技术；强调多源互补、抗干扰/防欺骗、完整性。
- **GNSS + AI**：Sony 2026-10 技术博客指出，AI 主要用于多径/NLOS 识别、异常测量判别与传感器融合权重实时调整，而不是替代传统数学模型。
- **3GPP**：3GPP Rel-20 的 6G 研究 TR 38.914 于 2026-06 RAN#112 通过，定位被纳入 6G 性能与场景要求（室内热点、城区、工业、高铁、NTN 等），并包含感知评估；ETSI TS 138 305 V19.1.0（2026-02，Rel-19）已包含 LPP/NRPPa 与 Sidelink Positioning Protocol（SLPP）；Samsung Research 2026-05 介绍 Rel-19/20 中 SA2 对 AI/ML 定位的数据采集与模型训练数据传送支持（UE→LMF、UE 侧模型训练）。
- **国内地图/终端**：百度地图鸿蒙版 2026-11-07 上线室内导航，首批 22 城 106 家商业综合体，底层用华为星迹楼层级定位；百度车道级定位采用“多源融合 + AI 增强 RTK + 自适应卡尔曼 + 完好性监测 + 车道级地图匹配”，公开口径终端车道识别准确率 70%~95%；高德定位开放平台提供 GPS+北斗+基站（含 5G）+Wi-Fi 混合、室内外一体化、圆形/多边形/线/行政区围栏，标称最高精度 5~10 m、虚拟定位识别率 99%（厂商口径）。

**对我们的含义**：我们的所有模块都是确定性模型，没有学习型 NLOS/粗差判别、没有完好性指标（保护级/告警）、没有 AI 自适应权重。但注意：**AI 应加在“观测量质量判别与权重自适应”环节，而不是把整个定位链路换成黑盒**；同时 3GPP 的 LPP/SLPP 与 5G-A 定位提醒我们，手机侧 SDK 未来应支持“平台定位提供者 + 网络辅助定位”的标准化接入。

### 3.5 考勤/地理围栏：平台政策收紧，防作弊从“可选”变“刚需”

- **Android/Google Play 围栏政策变化**：Google Play 2026-04-15 宣布（政策截止 2027-01-27）不再接受“地理围栏”作为前台服务（foreground service）的合法用途；替代方案是 Google Play services 的 Geofence API，需要 `ACCESS_BACKGROUND_LOCATION`、精确位置声明，单应用最多 100 个活跃围栏，后台事件通常 2~3 分钟、静止较久可达 6 分钟，重启后需重新注册。该变化对“用前台服务常驻轮询位置做考勤”的架构是硬约束。
- **主流考勤产品的防作弊组合**：钉钉考勤帮助中心明确：检测到虚拟定位软件/开发者选项模拟位置会提示“考勤作弊”，管理员可开启防作弊拦截，拦截后记录并升级为人脸识别或禁止打卡；支持按办公地点（高德地址）设置范围、Wi-Fi/地址组合打卡。小步外勤等产品称可识别 120+ 种作弊软件、人脸识别防冒名、防人机分离；Truein 等海外产品把“人脸匹配 + GPS + 离线打卡标记”作为打卡验证标准。
- **2026-12-11 学术实现**：印尼某高校论文（React Native + Node.js）给出可落地的分层校验：设备端检查开发者选项/USB 调试、拒绝 `mocked` 位置、服务端再次拒绝带 mock 标记或无坐标请求（HTTP 403/400），并按项目存储围栏中心与半径在服务端强制校验。
- **逆地理编码 API 迁移与限流**：iOS 26（2025 发布，2026 年已广泛应用）将 `CLGeocoder` 标记为 deprecated（iOS 5.0–26.0），改由 MapKit 的 `MKReverseGeocodingRequest` / `MKGeocodingRequest` 返回 `MKMapItem` 的 `MKAddress` / `MKAddressRepresentations`。实际测试（2026-10 数据）显示单进程 8.7 s 内 50 次成功后第 51 次触发 `MKError.loadingThrottled`，约一分钟后才恢复；需要按网格缓存、并发合并、令牌桶与移动距离阈值控制请求量。Android/高德等平台同样对逆地理编码有配额与频率限制。

**对我们的含义**：当前 `AttendanceService::check_in` 是“客户端上报坐标 → 本地算距离 → 写纯文本”，**没有 mock location 检测、没有服务端校验、没有请求签名/随机数/时间窗、没有逆地理编码缓存与限流**；iOS 所有 demo 仍用 `CLGeocoder`，在 iOS 26 上属于 deprecated API，且高并发时会限流。Android 端如果为了“后台自动打卡”使用前台服务常驻定位，2027-01-27 后会被 Google Play 政策卡住，需要改成 Geofence API 或只在用户主动打卡时前台取一次位置（考勤场景其实更适合后者）。

---

## 4. 逐项对比矩阵

| 维度 | 本仓库现状 | 2026-12 工业界前沿 | 差距 | 对考勤场景的影响 |
|---|---|---|---|---|
| GNSS 输入 | NMEA GGA/RMC/GSA 的 PVT 结果；精度按 HDOP/质量经验建模 | 多频 L1/L2/L5、原始观测、RTK/PPP-RTK、北斗 PPP-B2b + Galileo HAS 星基增强（5 cm 级） | 大（信号层） | 中：户外考勤 5~10 m 足够，但高楼/室内边缘需更好质量判别 |
| 融合模型 | 位置级逆方差 + 可靠度 + 半衰期 + Huber IRLS；两源 CI | 紧耦合滤波/因子图、原始量融合、NLOS 识别、学习型自适应权重 | 中~大 | 中：多源加权已可用，但异常源污染与动态权重仍可提升 |
| 滤波 | 2D CV EKF，自适应 Q，NIS 卡方门限，Joseph，RTS | 更常见 IMM/CTRV/误差状态滤波、鲁棒 M 估计、因子图后端 | 中 | 低~中：步行/办公场景 CV 足够；车载/剧烈机动不够 |
| 室内与非 GNSS | 只有位置级 Wi-Fi/Cell/BLE 输入 + PDR 回退 | UWB 10~30 cm、BLE CS 20~50 cm、Wi-Fi 802.11az 30 cm~1 m、5G-A SRS + AI + SLAM 约 3 m | 大 | 高（若要做室内/楼层考勤） |
| PDR | 轻量计步 + Weinberg + 陀螺/磁力计；仅 GNSS 缺口 ≥3 s 输出，不回灌滤波器 | 手机旋转矢量/活动识别、步态模型、ZUPT/ZARU、地图/楼层约束、与 GNSS 紧耦合 | 中 | 中：室内短时保持连续性有用，但当前误差会累积 |
| 围栏 | 圆/多边形 SDF + 正态概率 + 迟滞/停留/宽限状态机 | 平台 Geofence API（100 个/应用、后台 2~6 min 延迟）+ 云端规则引擎 + 多围栏/路径偏离/停留规则 | 小~中（算法不弱，系统能力弱） | 高：需关注 Android 后台政策与云端/离线一致性 |
| 防作弊/完好性 | 仅几何/运动学粗差门控与精度上限 | 虚拟定位/多开/模拟器识别、GNSS 欺骗/干扰检测、RAIM/FDE、服务端二次校验、人脸升级验证 | 大 | **最高**：考勤的真实性核心 |
| 地址显示 | Android/H5 三级在线逆地理 + 坐标回退；iOS `CLGeocoder`（已弃用） | iOS 26 MapKit `MKReverseGeocodingRequest`；网格缓存 + 令牌桶 + 移动阈值；国内地图开放平台逆地理 | 中 | 高：用户已反馈“只显示坐标” |
| 后台/功耗 | 无后台调度，每次打卡新建引擎 | 平台围栏唤醒 + 自适应占空比 + 传感器活动识别触发 | 中 | 中：取决于是否要自动打卡 |
| AI/ML | 无 | NLOS/多径分类、异常测量判别、学习型权重；Keysight 将 AI PNT 列为核心趋势 | 大 | 低~中（P0/P1 之后） |
| 3D/楼层 | 2D ENU | 室内外一体化、楼层级、3D UWB/5G | 大 | 仅多楼层考勤需要 |
| 验证 | 合成 60 s 轨迹 + CI 回归 + 微基准 | 真实路测/场测、公开数据集、端到端功耗与合规测试 | 大 | 高：当前无法证明真实场景稳定性 |

---

## 5. 演进建议（按优先级，面向考勤主场景）

### P0：先补齐“可信打卡 + 地址可用”（建议 1~2 周）

1. **设备端防作弊**
   - Android：检查 `Location.isMock()` / `Settings.Secure.ALLOW_MOCK_LOCATION`、开发者选项与 USB 调试、模拟器特征、常见虚拟定位 App 与多开环境；把检测结果作为 `trust` 降权或直接拒绝，并写入审计字段。
   - iOS：检查 `CLLocationSourceInformation.isSimulatedBySoftware` / `isProducedByAccessory`（按系统版本可用性判断），结合越狱/注入环境检测。
   - GNSS 质量：校验 `fix_quality`、卫星数、HDOP 与速度/位置一致性，异常时拒绝或降权。
2. **服务端强制校验**
   - 办公点与半径 x 放服务端配置；客户端只上报位置、精度、来源、时间戳、设备环境摘要、随机数与签名；服务端重新做异常门控、围栏判定、时间窗/防重放/频率限制，并落审计日志；
   - 打卡记录保留 `attendance.log` 纯文本作为本地可读副本，同时服务端结构化存储，避免客户端篡改。
3. **地址显示修复**
   - iOS 全部 demo 迁移到 iOS 26 的 `MKReverseGeocodingRequest`（用 `@available(iOS 26.0, *)`，低版本保留 `CLGeocoder` 回退），读取 `MKMapItem.address.fullAddress/shortAddress` 或 `addressRepresentations`；
   - Android/H5 现有三级链路保留，但增加：按约 50~100 m 网格缓存地址、并发请求合并、令牌桶/最小间隔、移动距离阈值触发、4 s 超时后显示“坐标 + 解析中/暂无法解析街道地址”，避免直接裸露坐标；
   - 地址解析失败时不要伪造街道地址，明确标注“坐标位置”，并可让用户手动修正/选择地图点（需产品确认）。

### P1：真实数据校准与紧耦合（建议 2~4 周）

1. 采集真实数据集：Android/iOS 各在办公室内、楼下、园区、城市高楼间、地铁/地下车库采集 GNSS + Wi-Fi + Cell + IMU + 平台 fused location 与真值（人工标注点/已知办公点坐标）；建立离线回放与指标门禁（RMSE/CEP50/CEP95/最大误差、围栏误判率、打卡成功率、地址解析成功率、P95 延迟）。
2. 把“位置级融合”升级为“观测级/误差状态融合”：
   - GNSS：使用水平精度、HDOP、卫星数、fix 质量、速度一致性构造量测方差；有条件时接原始观测/RTK/PPP 状态；
   - Wi-Fi/Cell：按经验误差椭圆（各向异性协方差）替代 10 m/25 m 固定参考精度与对角等方差；
   - PDR：把步长/航向作为运动模型输入滤波器（或做 ZUPT/零速更新），GNSS 恢复时做闭环校正，而不是只输出独立的 PDR-only 位置。
3. 鲁棒性：在 Huber 之外评估 Cauchy/Tukey 或 RANSAC 式多源一致性检验；用新息协方差一致性（NEES/NIS 统计）校准 `accel_noise_psd`、`q_scale` 与各源权重，避免用固定常数“拍脑袋”。

### P2：现代无线测量与室内外一体化（按业务需要）

1. 抽象 `RangeMeasurement` / `AngleMeasurement` / `RawGnssObservation` 接口；接入 Android RangingManager（BLE CS）、Wi-Fi RTT/802.11az、UWB（若设备支持）与 5G UE 定位能力（通过平台 API）。
2. 测距观测模型：距离 = \(\|p-a\| + b\)，支持锚点坐标、非视距偏差建模与鲁棒核；与现有 EKF/因子图后端统一。
3. 室内外切换：基于 GNSS 可见星数/HDOP/信号质量与无线锚点可用性做迟滞切换；引入楼层/地图约束（如室内地图栅格、通道图）抑制 PDR 漂移。
4. 平台围栏合规：Android 改用 Google Play services Geofence API（≤100 个围栏、`setLoiteringDelay`、后台位置权限声明），或考勤场景仅在用户主动打卡时前台单次定位；不要在 2027-01-27 后继续用前台服务做围栏常驻。

### P3：端侧 AI 与 3D（中长期，不是考勤必需）

1. 轻量端侧模型做 NLOS/多径/虚拟定位特征分类（输入：C/N0、残差、HDOP、卫星数、速度一致性、设备环境特征），输出测量可信度供融合权重使用；模型可导出 TFLite/ONNX，避免端到端黑盒定位。
2. 多楼层/3D：引入气压计高度、楼层地图、UWB/5G 3D 观测；为室内考勤提供楼层级判定。
3. 关注 3GPP Rel-19/20 的 LPP/SLPP 与 5G-A/6G 定位能力，评估运营商网络辅助定位作为室内兜底。

---

## 6. 参考来源（公开链接）

1. GSMA Foundry，*Big Step Forward for Indoor Navigation*（2026-12，南京南站 5G-A + AI + LiDAR SLAM，约 3 m）：https://www.gsma.com/get-involved/gsma-foundry/wp-content/uploads/2026/12/Big-Step-Forward-for-Indoor-Navigation.pdf
2. MDPI *Sensors*，*Indoor and Underground Positioning in GNSS-Challenged Environments: A Review...*（2026-12-22）：https://www.mdpi.com/1424-8220/27/1/19
3. Global CORS Networks，*RTKNAVI-BH Brings BeiDou and Galileo PPP Corrections to RTKLIB, Achieving 5 cm Accuracy*（2026-12-23）：https://corsstations.com/news/rtknavi-bh-brings-beidou-and-galileo-ppp-corrections-to-rtklib-achieving-5-cm-accuracy/
4. 腾讯新闻，*高精度 GNSS，1 亿台乘用车装上北斗...*（2026-12-28）：http://news.qq.com/rain/a/20261228A04Z2O00
5. u-blox，*ZED-F20P Integration Manual*：https://content.u-blox.com/sites/default/files/documents/ZED-F20P_IntegrationManual_UBXDOC-304424225-19671.pdf
6. 华为星迹定位相关报道（2026-12-05，转引 11 月发布会）：http://m.toutiao.com/group/7715616901371560463/
7. IEEE Signal Processing Society，*Are We There Yet? Indoor Localization and Tracking*（2026-07-01）：https://signalprocessingsociety.org/index.php/newsletter/2026/07/are-we-there-yet-indoor-localization-and-tracking
8. EE Times Asia，*Indoor Positioning Moving Toward Layered, Multi-Radio Architectures*（2026-05-04）：https://www.eetasia.com/indoor-positioning-moving-toward-layered-multi-radio-architectures/
9. Wi-Fi NOW，*UWB in ACTION October 29...*（2026-11-11）：https://wifinowglobal.com/resources/uwb-in-action-october-29-the-year-of-indoor-navigation-inside-europes-first-uwb-summit/
10. Wi-Fi NOW，*BLE Technology Guide Part Two: Bluetooth Channel Sounding*（2026-10-04）：https://wifinowglobal.com/resources/ble-technology-guide-part-two-bluetooth-channel-sounding-or-precision-ranging-comes-to-bluetooth/
11. Bluetooth SIG，*True distance awareness with Bluetooth Channel Sounding*（2026-06-01）：https://www.bluetooth.com/blog/true-distance-awareness-with-bluetooth-channel-sounding/
12. arXiv，*Scalable BLE Channel Sounding Localization with Ranging-Assisted PDoA*（2026-11）：https://arxiv.org/html/2611.09451v1
13. NXP KW43/MCX W70 报道（2026-11-02，原发布 2026-10-27）：https://wiot-group.com/think/en/news/nxp-kw43-mcx-w70-bluetooth-channel-sounding/
14. TI，*Application of CC2755-Based Bluetooth Channel Sounding Technology in Smart Door Lock Keyless Entry Systems*：https://www.ti.com/lit/an/spla002/spla002.pdf
15. Keysight，*The Keysight PNT Report 2026*（2026-11）：https://www.keysight.com/content/dam/keysight/en/doc/gate/reports/The-Keysight-PNT-Report-2026.pdf
16. Sony Semiconductor Solutions，*GNSS + AI: The Next Evolution of Intelligent Positioning*（2026-10）：https://www.sony-semicon.com/en/products/lsi-ic/gps/blog/20261002.html
17. 3GPP，*Rel-20 – Evolving 5G-Advanced and Laying the Foundations for 6G*（2026-09）：https://www.3gpp.org/ftp/Inbox/Marcoms/Highlights_editors_read/Editors_read_Tech_articles_only.pdf
18. ETSI TS 138 305 V19.1.0（2026-02）：https://www.etsi.org/deliver/etsi_ts/138300_138399/138305/19.01.00_60/ts_138305v190100p.pdf
19. Samsung Research，*AI in 6G Network: Service and System Aspect*（2026-05-28）：https://research.samsung.com/blog/AI-in-6G-network-Service-and-System-Aspect
20. IDEAXECUTION，*Geofencing foreground service ends 27 Jan: use the Geofence API*（2026-12-15，引用 Google Play 2026-04-15 政策）：https://www.ideaxecution.com/google-play-geofencing-foreground-service-geofence-api/
21. Android Developers，*Optimize location use for real-world scenarios*：http://www.shturl.cc/7f789d23a927a95871ee6141c2d68d01
22. DingTalk Help Center，*Absensi berbasis lokasi*（含虚拟定位/防作弊说明）：https://help.dingtalk.io/id/attendance/set-location-clock-in
23. Truein，*10 Best Geofencing Apps & Time Clock Software for Employees (2026)*（2026-12-17）：https://truein.com/blogs/best-geofencing-time-clock-apps-for-employees
24. 小步外勤，*外勤定位系统的电子围栏怎么用*（2026-08-22）：https://www.xiaobuwq.com/blog/electronic-fence-outdoor-location-system-usage-scenarios
25. 学术论文，*IMPLEMENTASI FACE RECOGNITION DAN GEOFENCING GPS...*（2026-12-11）：https://ejournal.unisbablitar.ac.id/antivirus/article/download/6207/2831/26048
26. Apple Developer，*CLGeocoder*（iOS 5.0–26.0 Deprecated）：https://developer.apple.com/documentation/CoreLocation/CLGeocoder?language=objc
27. Apple Developer，*MKReverseGeocodingRequest*：https://developer.apple.com/documentation/mapkit/mkreversegeocodingrequest.md
28. Swift By Deya，*Geocoding, Reverse Geocoding, and Request Limits*（2026-03-09，iOS 26 迁移与限流实测）：https://swiftbydeya.com/ios-geocoding/
29. 百度地图，《AI 地图 Tech 说》车道级定位（2025-12）：https://blog.csdn.net/baiduopenmap/article/details/155536185
30. 高德开放平台，定位产品页：https://developer.amap.com/product/locate
31. 艾瑞/锦囊专家，*2026 车道级 SR 导航报告*（2026-08-29）：https://www.jnexpert.com/article/detail?id=34704
32. 百度地图鸿蒙版室内导航上线报道（2026-11/12，基于华为星迹）：https://m.weibo.cn/detail/5362992254291180