# Location SDK 文档索引

面向“智慧薪酬系统打卡定位”场景的多语言定位 SDK：核心算法只在 `core/` 用 C++17
实现一次，各端通过稳定 C ABI 复用。

| 文档 | 内容 |
|---|---|
| [architecture.md](architecture.md) | 分层架构、插件化设计、数据流、模块与文件、设计取舍 |
| [unified_api.md](unified_api.md) | 全平台统一对外 API（Mars 风格）：LocationSdk / LocationClient / AttendanceService 语义对照、数据模型、各端示例与错误约定 |
| [plugins.md](plugins.md) | 全平台可插拔算法 SDK：五类插件接口、内置算法、C++/C/Android/iOS/ObjC/H5 用法与扩展步骤 |
| [algorithms.md](algorithms.md) | 各算法数学模型、参数与实现细节 |
| [api.md](api.md) | C ABI 与各语言绑定接口说明 |
| [performance.md](performance.md) | CI 实测性能数据、离线回放精度对比 |
| [attendance.md](attendance.md) | 考勤打卡：可配置 x 米范围判定、纯文本记录、P0 反作弊/服务端校验/逆地理缓存、CLI 与 CI 验证 |
| [algorithms-industry-2026-12.md](algorithms-industry-2026-12.md) | 算法归纳、与 2026-12 国内外工业界进展对比、差距与演进路线 |
| [must-have-capabilities-design.md](must-have-capabilities-design.md) | 六项必补能力总体设计、插件契约、P1 扩展、C ABI 与云端服务协议 |
| [must-have-capabilities-tasks.md](must-have-capabilities-tasks.md) | 六项必补能力任务清单、P0 完成项、P1 落地状态与剩余产品化项 |
| [must-have-capabilities-runbook.md](must-have-capabilities-runbook.md) | 插件/新 API/服务端接入、C ABI 用法、GitHub Actions 验证与排障手册 |

## 快速验证（以 GitHub Actions 为准）

```bash
gh run list -R wiseism/location-sdk --limit 3
gh run view <run-id> -R wiseism/location-sdk --log-failed
gh run download <run-id> -R wiseism/location-sdk -D artifacts
```

CI 共 4 条工作流：

- `ci.yml`：`core`（Release 编译 + C++ 单测（含算法插件注册表/切换/自定义插件）+
  benchmark + 纯 C API 消费者（含插件 ABI）+ 考勤打卡 CLI 冒烟与纯文本记录 artifact）、
  `core-sanitizers`（ASan + UBSan 下重跑单测）、`python`（纯 Python 参考实现单测 +
  合成数据生成 + 离线回放）
- `android.yml`：JDK 宿主侧 JNI 冒烟测试（含插件创建/目录/查询/错误诊断、统一客户端配置/NMEA/IMU/考勤原语）+
  整条轨迹 RMSE/CEP/围栏事件回归、`kotlinc` 编译检查（含 `UnifiedApi.kt`）、NDK 构建 arm64-v8a/x86_64
  并校验导出的 JNI 符号
- `ios.yml`：CMake/Xcode 构建 iOS arm64 核心静态库，`swiftc -typecheck` 校验
  Swift 包装与 `CLocationSDK` modulemap，ObjC 插件封装类型检查，并在 macOS 宿主上运行
  Swift/ObjC 插件冒烟、统一客户端冒烟雾与整条轨迹回归
- `h5.yml`：Emscripten/embind 构建 WASM，Node 冒烟（含插件切换/目录/错误路径、统一配置构造/NMEA/IMU/考勤结果）+
  整条轨迹回归，并用 headless Chromium 分别在 PC Web 与手机 Web profile 下运行浏览器轨迹回归