# Android 考勤打卡测试 App

用于在真实 Android 手机上测试考勤打卡需求的最小原生应用（无 AndroidX/Gradle 外部依赖）：

- 调用系统 `LocationManager` 获取真实定位（GPS/网络，首次请求定位权限）。
- 定位来源映射：`gps` provider 记为 `GNSS(1)`；`network` provider 优先读取系统 extras
  `networkLocationType`（wifi→`Wi‑Fi(2)`，cell/gsm/cdma/lte/nr→`Cell(3)`），否则根据当前
  活动网络传输类型推断（Wi‑Fi→2、蜂窝→3），无法判断时记为 `Fused(6)`，不再一律当成 Wi‑Fi。
  `ACCESS_NETWORK_STATE` 权限已加入 manifest（普通权限）。
- 通过 JNI 调用共享 C++ core 的 `AttendanceService`（`core/src/attendance.cpp`）：
  办公地点 x 米范围内打卡成功，半径可配置。
- 以纯文本追加记录到应用私有文件 `filesDir/attendance.log`，包含打卡时间、
  用户编号、定位地理地址（逆地理编码后的中文街道地址；解析失败时回退为
  `latitude,longitude` 坐标文本）以及结果、距离、半径、精度。
- 打卡前异步逆地理编码：系统 `Geocoder` 优先，失败后尝试 OpenStreetMap Nominatim
  与 BigDataCloud，最长等待 4 秒；界面显示“定位地址/坐标”，记录卡片区分“地址/坐标”。
- 勾选“以本次定位作为办公地点”可直接验证范围内成功；取消勾选或修改半径/坐标
  可验证范围外失败。

构建由 GitHub Actions `Android Binding CI` 的 `android-demo-apk` job 完成：
使用 runner 自带的 Android SDK/NDK/build-tools，经 `aapt2` + `javac` + `d8` +
`zipalign` + `apksigner` 生成 `location-attendance-demo-debug.apk`，并上传
artifact `location-attendance-demo-apk`。本地不编译。

签名固定使用仓库内提交的测试专用 debug keystore `android-demo/debug.keystore`
（alias `androiddebugkey`，口令 `android`，仅用于测试安装，不可用于正式发布）；
同一签名保证后续构建可直接覆盖安装升级，无需卸载。`apk-verify.txt` 同时记录
v1/v2/v3 校验结果与证书 SHA-256 指纹，可用于核对签名一致。

安装测试：

```bash
adb install -r location-attendance-demo-debug.apk
```

首次打开授予定位权限，点击“定位并打卡”；如需直接测试成功可勾选
“以本次定位作为办公地点”，或在获取一次定位后点击“把上次定位填入办公地点”。
纯文本记录位于应用私有目录 `files/attendance.log`，界面中会直接显示完整内容。
