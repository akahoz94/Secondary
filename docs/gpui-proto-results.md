# GPUI 单页原型 vs Win32 原生版（实测对比）

日期：2026-12-30 · 机器：本机（Windows，Rust 1.98 stable，MSVC）

## 原型是什么

- 目录：`gpui-proto/`（独立 Cargo 工程，`gpui 0.3.0` + `gpui_platform 0.3.0`）
- 内容：用 GPUI 复刻「性能监测」整页（左侧导航栏、眉标/标题/LIVE、6 张数据卡、网络条、3 条 60 秒曲线），每秒用模拟数据刷新一次。
- **不含** PDH / NVML / WinRT 等系统采样，只测「GPUI 渲染这一页」的固定成本；原生版数字含真实采样，因此对 GPUI 是偏宽松的比较。
- 构建配置：`opt-level="z"`、`lto=true`、`codegen-units=1`、`panic="abort"`、`strip=true`。

## 实测数据（同口径：WorkingSet64 / PrivateMemorySize64 / Threads，每 500ms 采样 6 秒，预热 4 秒）

| 指标 | Win32 设置页（基线） | Win32 快捷启动页 | Win32 首页 | Win32 性能监测页 | **GPUI 原型（性能监测页）** |
|---|---|---|---|---|---|
| exe 体积 | 664 KB | 664 KB | 664 KB | 664 KB | **5.78 MiB（6.06 MB，约 9×）** |
| 工作集峰值 | 8.4 MiB | 8.0 MiB | 10.6 MiB | 17.8 MiB | **59.1 – 60.5 MiB** |
| 私有内存峰值 | 15.6 MiB | 16.1 MiB | 21.7 MiB | 47.4 MiB | **75.7 – 76.6 MiB** |
| 线程数峰值 | 5 | 5 | 7 | 18（PDH + NVML） | **40** |
| 启动到出现窗口 | — | — | — | — | 851 – 897 ms |

GPUI 原型 4 次运行：59.50 / 59.53 / 59.05 / 60.48 MiB 工作集，76.47 / 76.59 / 75.69 / 76.46 MiB 私有，线程恒为 40。

对比结论（GPUI 原型 ÷ Win32 性能监测页）：工作集约 **3.4×**，私有内存约 **1.6×**，线程 **2.2×**，体积 **8.9×**；
对比 Win32 空闲基线（设置页）：工作集约 **7×**，私有内存约 **4.9×**，线程 **8×**，体积 **8.9×**。

## 观感

- 截图：`artifacts/verification-native/gpui-proto.png`（GPUI）与 `game.png`（Win32）。
- 两者布局、字号、配色基本一致；GPUI 的曲线与文字抗锯齿略更细腻，圆角/描边更均匀；Win32 GDI+ 版本观感已非常接近，肉眼差距远小于内存差距。
- 透明半透明色注意：GPUI `rgba()` 是 `0xRRGGBBAA`，与原生 GDI+ 的 ARGB 相反。

## 构建摩擦

- `gpui 0.3.0` 使用了尚未稳定的 `std::mem::DropGuard`（`drop_guard`，rust-lang/rust#144426），本机 Rust 1.98 stable **直接编译失败**。
- 原型采用：复制 `gpui` 到 `gpui-proto/vendor/gpui`，在 `src/gpui.rs` 首行加 `#![feature(drop_guard)]`，并用 `RUSTC_BOOTSTRAP=1 cargo build --release` 构建；完整依赖编译约 3–4 分钟，改一行代码增量重链约 1 分 20 秒。
- 说明：要么等 GPUI 适配 stable / 升到更新的工具链，要么长期维护这层补丁。

## 结论

- GPUI 对 Secondary 这种常驻副屏小工具：**体积、内存、线程数都明显更高**，而系统能力（托盘、热键、WASAPI、蓝牙、SMTC、PDH/NVML）仍需 Win32 实现，与「性能消耗最低」的目标相反。
- 若未来要做跨平台版本或需要 120fps 动画/复杂图表交互，GPUI 才有明显价值。
- 建议：Secondary 继续走 C++ + Win32 + GDI+；GPUI 原型保留在 `gpui-proto/` 作为参考（`target/`、`vendor/` 已加入 `.gitignore`）。
