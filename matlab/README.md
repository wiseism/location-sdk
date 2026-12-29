# MATLAB 算法原型

用于和 `core/`、`python/` 交叉验证的小规模原型，不参与 SDK 发布：

- `wgs84_to_gcj02.m`：GCJ-02 偏移
- `kalman_cv_update.m`：二维常速度卡尔曼单步预测+更新（Joseph 形式）
- `geofence_circle_probability.m`：精度感知的圆形围栏在园概率