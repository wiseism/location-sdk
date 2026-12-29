# 算法说明

所有数学公式均在 `core/`（C++17）与 `python/location_sdk_ref/` 中各实现一份，后者用于
在 CI 中独立验证同一套模型与参数。

## 1. 坐标转换

- 椭球：WGS-84，$a = 6378137\,\text{m}$，$f = 1/298.257223563$，$b = a(1-f)$，
  $e^2 = 1 - b^2/a^2$。
- 大地坐标 $\leftrightarrow$ ECEF：标准闭式公式。
- ECEF $\to$ ENU（原点 $(\varphi_0,\lambda_0,h_0)$ 处）：旋转矩阵
  $$\begin{bmatrix}E\\N\\U\end{bmatrix}
  = \begin{bmatrix}-\sin\lambda_0 & \cos\lambda_0 & 0\\
  -\sin\varphi_0\cos\lambda_0 & -\sin\varphi_0\sin\lambda_0 & \cos\varphi_0\\
  \cos\varphi_0\cos\lambda_0 & \cos\varphi_0\sin\lambda_0 & \sin\varphi_0\end{bmatrix}
  \begin{bmatrix}\Delta X\\\Delta Y\\\Delta Z\end{bmatrix}$$
- GCJ-02：标准克拉索夫斯基偏移公式，仅在国境内生效（经度 72.004~137.8347，纬度
  0.8293~55.8271）。WGS84→GCJ02 正向闭式；GCJ02→WGS84 用固定点迭代求逆（收敛到亚毫米级）。
- BD-09：在 GCJ-02 基础上再叠加百度偏移；反解采用固定点迭代，而非业内常见的一步近似，
  往返残差 < $10^{-9}$ 度。
- 距离：大圆 haversine 作为初值，Vincenty 迭代求椭球面最短距离（毫米级）；方位角为
  前进方位 $[0, 360^\circ)$。

## 2. NMEA-0183 解析

- 支持 `$--GGA`、`$--RMC`、`$--GSA`，多星座前缀（GP/GL/GB/GA/GN）。
- 严格 XOR 校验和（`*hh`）；增量 feed 按 `\r\n` 切分，跨包碎片自动缓存。
- GGA 提供经纬度、高度、HDOP、定位质量、卫星数；RMC 提供 UTC 时间、速度、航迹角、
  定位有效性；GSA 提供 3D/2D 模式与 PDOP/HDOP/VDOP。无 UTC 日期时用调用方提供的时间兜底。

## 3. 异常点检测（多级门控）

对每个新样本依次检查，命中任一级即丢弃并记录 `OutlierReason`：

1. 非有限值（NaN/Inf）。
2. 精度门限：`accuracy <= 0` 或 `accuracy > max_accuracy_m`（默认 100 m）。
3. 隐含速度：距上一个已接受点的平面距离 / 时间差 $> v_{\max}$（默认 50 m/s），
   并根据噪声椭球做 $3\sigma$ 松弛，避免高精度/低精度跳变误杀。
4. 绝对跳变：相对最近已接受位置的距离门限。
5. Hampel 滑窗：对窗口内残差中位数做 MAD 稳健 z 分数判定（阈值默认 3.5）。
6. 批次密度过滤：融合窗口内按位置簇密度剔除孤立点，避免 WiFi 单点抖动拉偏融合。

参数集中在 `OutlierDetectorConfig`，可按业务场景调整（打卡场景可收紧速度门限）。

## 4. 多源融合

- 融合窗口 `fusion_window_s` 默认 0.75 s。
- 单源权重：
  $$w_i \propto \text{trust}_i \cdot r_{\text{source}} \cdot \exp\!\left(-\frac{\Delta t_i}{\tau}\right) \cdot \left(\frac{10}{\sigma_i}\right)^2$$
  即统一参考精度 10 m 的逆方差权重，乘来源可靠度与时间指数衰减。
- 加权最小二乘目标用 Huber 损失 IRLS 求解（阈值 $\delta = 1.345\sigma$，最多 15 次迭代），
  抑制窗内残余粗差。
- 两源融合（例如 GNSS+WiFi）时进一步在网格上搜索使融合协方差 trace 最小的权重，实现
  协方差交集（CI）意义下的保守融合。

## 5. 卡尔曼滤波

- 状态 $x=[p_x,p_y,v_x,v_y]^T$，观测 $z=[p_x,p_y]^T$；连续白噪声加速度模型：
  $$F=\begin{bmatrix}1&0&\Delta t&0\\0&1&0&\Delta t\\0&0&1&0\\0&0&0&1\end{bmatrix},\quad
  Q = q\begin{bmatrix}\Delta t^4/4&0&\Delta t^3/2&0\\0&\Delta t^4/4&0&\Delta t^3/2\\
  \Delta t^3/2&0&\Delta t^2&0\\0&\Delta t^3/2&0&\Delta t^2\end{bmatrix}$$
- 自适应过程噪声：依据 NIS（归一化新息平方）$d^2 = y^T S^{-1} y$ 与门限 $\chi^2_{2,0.999}=13.8155$
  比较，连续偏大时放大 $q$，平稳时回落，兼顾机动响应与静止平滑。
- 门限：NIS 超限时对量测降权/拒绝，避免跳变点进入滤波器；协方差更新采用 Joseph 形式
  $P^+ = (I-KH)P^-(I-KH)^T + KRK^T$ 并对称化，数值上长期稳定。
- RTS 后向平滑：保存每步 $F_k, P^-_k, x^-_k$，离线轨迹回放时后向递推
  $x^s_k = x^+_k + C_k(x^s_{k+1}-x^-_{k+1}),\; C_k = P^+_k F_k^T (P^-_{k+1})^{-1}$。
- 4x4 矩阵工具在 `detail/matrix.hpp` 内联实现，无动态分配。

## 6. 电子围栏

- 几何均定义在局部 ENU 平面。
- 圆：带符号距离 $\text{sdf} = r - \lVert p-c\rVert$；多边形：射线法判内外，距离取到各边
  最近距离，外正内负。
- 在园概率：$P(\text{in}) = \Phi\left(\frac{\text{sdf}}{\sigma}\right)
  = \tfrac12\left[1+\operatorname{erf}\left(\frac{\text{sdf}}{\sigma\sqrt2}\right)\right]$，
  $\sigma$ 为当前估计精度（下限取 1e-3 防除零）。
- 状态机：
  - 进入需满足 `sdf > enter_margin` 且持续 `min_dwell_ms`（默认 0）才发 `ENTRY`；
  - 离开需满足 `sdf < -exit_margin` 且持续 `exit_grace_ms`（默认 0）才发 `EXIT`；
  - 通过余量迟滞 + 停留 + 宽限，解决围栏边界抖动导致的打卡状态反复横跳。
- 事件通过固定容量队列供 `poll_geofence_events` 拉取。

## 7. PDR（行人航位推算）

- 计步：加速度模值去均值后峰值检测（默认 100 Hz 采样），带最小步间隔与幅度阈值。
- 步长：Weinberg 公式 $L = K\sqrt[4]{a_{\max}-a_{\min}}$，$K=0.45$。
- 航向：陀螺 z 轴积分（顺时针方位角约定：0° 为北，90° 为东）；静止时跟踪并扣除零偏。
- 磁力计修正：提供水平分量对航向漂移做校正（可选）。
- 回退策略：GNSS 缺失超过 `gnss_gap_pdr_after_s`（默认 3 s）后，引擎用 PDR 每步推位
  并输出 `pdr_only=1` 的估计继续驱动围栏状态机，GNSS 恢复后退出回退并重置 PDR 基准。

## 8. 引擎编排（LocationEngine）

1. 输入测量（直接坐标 / NMEA / IMU）统一投影到局部 ENU。
2. 过异常检测；被拒绝的样本保留在估计中标记 `outlier_rejected=1` 与原因码。
3. 通过样本进入融合窗口；窗口内多源数据由 Huber IRLS 加权融合得到观测。
4. 观测驱动卡尔曼 predict/update，得到平滑后的位置、速度与精度。
5. 更新经纬度并驱动全部电子围栏；输出 `ls_estimate`。
6. 无 GNSS 超时后切 PDR 推位；`reset()` 清空滤波器、融合窗、PDR 与围栏状态。

## 9. 已知边界与可扩展方向

- 仅二维 CV 模型，未引入转弯模型（CTRV）或自适应转向；对车辆高机动场景可扩展状态维度。
- 磁力计仅做简单航向修正，未做硬/软铁椭球标定；实际手机端可接入厂商旋转矢量。
- 围栏坐标为本地平面，极区或跨带超大范围需改用球面/UTM 分区。

## 相关代码

- `core/src/coordinates.cpp`, `nmea.cpp`, `outlier_detector.cpp`, `fusion.cpp`,
  `kalman_filter.cpp`, `geofence.cpp`, `pdr.cpp`, `location_engine.cpp`
- `python/location_sdk_ref/` 同名模块
- 测试：`core/tests/test_*.cpp`（61 个用例）、`python/tests/test_*.py`