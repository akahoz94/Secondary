# 2026-12-30 前后端全量检查与冒烟测试（最终轮）

## 检查范围

- **前端**：Win32 原生版（首页、快捷启动、性能监测、设置、**17 个组件**、对话框、托盘、导航）；WPF 原版 `Secondary.App`；Linux Avalonia 版 `Secondary.Linux`。
- **后端 / 数据 / 系统层**：`Secondary.Core`、`Secondary.Shared`、`Secondary.Windows`、`Secondary.Connect`、`Secondary.Diagnostics`、`Secondary.SensorHelper`；原生版 C++ 系统层（`sys.cpp` 采样/WASAPI/HTTP、`icons.cpp` Shell 图标与 favicon、`media_bt.cpp` SMTC/BLE、`brightness.cpp` DDC/CI 亮度、`displays.cpp` 多显示器、`model.cpp` 配置持久化、`main.cpp` 消息循环/托盘/单实例）。

## 本轮新增与修复

1. **屏幕亮度组件 `Brightness`**：参考本机 PowerToys PowerDisplay 的 DDC/CI 路径，使用 `GetNumberOfPhysicalMonitorsFromHMONITOR` + `GetPhysicalMonitorsFromHMONITOR` + `GetMonitorCapabilities` + `GetMonitorBrightness` / `SetMonitorBrightness` 读取与调节目标显示器亮度；本机实测 `DDC/CI 15%`（物理范围 0–100）。UI 显示百分比、显示器名称、DDC/CI 徽标、亮度条、−/＋/刷新按钮，支持点击亮度条直接设定。不支持的显示器明确显示「无法读取屏幕亮度 / 当前显示器需支持 DDC/CI」。
   - 曾尝试 WMI 回退，但静态链接 `wbemuuid.lib` 会额外拉入 `WMICLNT.dll` / COM 代理桩约 30 MiB 工作集，且本机 WMI 亮度接口返回「不支持」，故移除以保持最低内存目标。
2. **常驻屏幕选择**：`displays.cpp` 枚举显示器并兼容 WPF `DisplayId`；设置页「外观」与托盘「选择显示器」子菜单可切换，启动时按保存的 `DisplayId` 定位窗口，`WM_DISPLAYCHANGE` 自动重新应用。
3. **X 关闭按钮改为原版行为**：点 X 取消关闭，窗口留在原屏幕、托盘常驻；真正退出仅托盘「退出 Secondary」或设置页「退出 Secondary」。
4. **浅色主题纸张感**：画布/卡片/导航/Dock 全部改暖米黄，去掉投影，与深色主题一样保持沉浸融合。
5. **修复主题按钮与屏幕切换反馈**（用户实测反馈）：
   - `applyTheme()` 在明暗未变化时也强制重绘，避免「跟随系统」切到同色「深色/浅色」时无反应；分段控件选中项改为实心强调色胶囊 + 高对比反色文字 + 按下态，主题/导航栏大小/导航栏位置/常驻屏幕统一生效。
   - `applyDisplay()` 先 `SW_RESTORE` 解除最大化，用 `AdjustWindowRectEx` 计算含边框外框，按目标 DPI 换算并限制逻辑尺寸上限（1400×960 DIP），避免切换至竖屏或高 DPI 显示器时窗口被拉成异常大小；`WM_DPICHANGED` 在主动切换期间不覆盖目标矩形；切换后确保窗口显示在目标屏。
6. 此前轮次修复：WPF / Linux 前端「未提供演出者」→「未提供歌手」；媒体封面只在曲目变化时复制；`--measure` trace 无条件写出；`--smoke` 端到端入口。

## 构建结果

| 目标 | 结果 |
|---|---|
| 原生版 `native/build.bat`（MSVC 14.51，C++20 /MT /O1 /Os /LTCG） | 成功，620,032 B（605.5 KB） |
| 整个 .NET 解决方案 `Secondary.slnx`（11 个项目，dotnet 10.0.401） | 上一轮成功，0 警告 0 错误；本轮未重跑（SDK 10.0.401 当前缺失） |

## 冒烟与测试结果

| 项目 | 结果 |
|---|---|
| 原生版 `--smoke`（端到端 40 项，含亮度读取/组件渲染/显示器选择后窗口尺寸合理/X 取消关闭） | **40 PASS / 0 FAIL** |
| 原生版 `--selftest`（11 项） | **11 PASS / 0 FAIL** |
| `Secondary.Tests`（后端/核心/连接/本地化） | 上一轮 **451 tests passed**；本轮未重跑（本机当前未安装 `global.json` 要求的 .NET SDK 10.0.401，仅存 7.0.305 / 8.0.425） |
| `Secondary.Linux.Tests`（Linux 外壳无头检查） | 上一轮 **375 checks passed**；本轮未重跑（同上） |
| `Secondary.UiTests`（WPF UI/布局/交互） | 上一轮 **6308 assertions passed**（80 种视口/缩放/主题组合）；本轮未重跑（同上） |
| 单实例 | 首进程窗口正常；第二进程立即退出（exit=0），首进程存活 |
| 后台启动 `--background` | 进程存活、无主窗口（托盘模式） |
| 视觉快照 | 深/浅色屏幕亮度组件、四页、620×620 窄窗口、媒体+蓝牙组件页均目检正常，无文字截断 |

冒烟实测资源：WASAPI 正常（7 个会话）、shell 图标解码正常、性能页 CPU/温度/硬盘采样正常、蓝牙设备电量可读、媒体会话可读、DDC/CI 亮度可读（15%）、3 块显示器枚举正常；亮度读取仅增加约 0.06 MiB 工作集。稳态私有内存约 15–25 MiB，空闲工作集约 18 MiB；冒烟峰值工作集 73.85 MiB（同时加载 4 页 GDI+ 缓冲、WinRT 媒体/蓝牙与 Shell 图标），9 线程。

## 已知未覆盖范围（非缺陷）

- 仓库 `README.md`、`docs/*.md` 仍是原版繁体中文历史文档；本次只修正了实际前端 UI 文案。
- Linux 版仅在 Windows 上通过无头测试验证，未在真实 Linux 桌面运行。
- 已完成部署：原生版 exe 安装到 `%LOCALAPPDATA%\Secondary\Secondary.exe`，开机自启 `HKCU\...\Run\Secondary` 已切换为该 exe（带 `--background`），并已推送到 fork `akahoz94/Secondary` 的 `feature/chinese-language-and-startup` 分支；旧 WPF v1.5.7 目录保留未删除。

## 补轮：原版功能对齐与全屏/组件几何修复（2026-12-30 晚）

| 修复项 | 说明 |
|---|---|
| Per-Monitor V2 DPI 感知 | `SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)`，消除 150% 缩放副屏上的系统 DPI 虚拟化与坐标错位 |
| 组件自然尺寸纠正 | 原版 `HomeWidget.Configure(..., new Size(320,300))`，此前误用时钟的 `(462,182)`，导致组件比 `FindNewPlacement` 预估宽 142px 而互相重叠 |
| 旧布局自动迁移 | 首页绘制时按最终画布检测重叠，自动用均衡网格 / 错落瀑布重排并保存，兼容早期版本遗留坐标 |
| 时钟顶部保护区 | 时钟靠上时为组件画布预留独立高度，时钟不再被组件压住 |
| 主题分段按钮选中态 | 按 command 比较而非中文标签，跟随系统/深色/浅色点击后持久高亮 |
| 选择显示器 = 全屏铺满 | WS_POPUP 铺满目标显示器，Esc / 托盘「窗口模式」/ 设置页「窗口模式」返回一般窗口，副屏断开回退主屏 |
| 右键热点命中 | 修复后注册热点覆盖 `wframe:` / `sctile:` 导致右键菜单失效的问题 |
| 组件 8 方向缩放与吸附线 | 移植 `WidgetGeometry.Resize/Snap`，Alt 暂停吸附、Esc 取消拖拽、虚线辅助线 |
| 快捷方式功能对齐 | 首页组件补「＋ 添加快捷方式 / ＋ 添加网址 / 管理全部」；启动页补分组横纵切换、导出/导入设置、右键编辑、拖入文件/网址、拖动排序 |
| 自定义首页 | 时钟样式/大小/水平与垂直位置/归中/颜色、背景图片、恢复默认 |
| 天气数据源 | 可选和风天气开发版 Key（设置页），默认免密钥 Open-Meteo；硬件传感卡片说明 PDH/NVML 实时采样 |

验证：原生版 `--selftest` **11 PASS / 0 FAIL**；`--smoke` **52 PASS / 0 FAIL**（新增主题持久化、分组布局、导入导出、天气 Key、时钟颜色、8 方向缩放热点、快捷方式组件入口断言）；冒烟峰值工作集 **80.48 MiB / 9 线程**。快照目检：首页时钟完整、11 组件 3×4 无重叠、设置页主题选中态正确、快捷方式页工具栏完整。

未复刻的原版可选项：本机视频背景（MP4 H.264 循环静音）、多步骤宏编辑器（等待/热键/脚本）；AI 用量按用户要求不实现。
