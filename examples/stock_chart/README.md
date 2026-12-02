# StockChart 行情图表

运行 `bin/stock_chart64.exe`，可以切换分时、日 K、年 K、CPU 和 Direct2D。示例使用合成行情。底部导航条的两端调整时间范围，中间选区和主图支持平移。滚轮锚定鼠标位置缩放，日期选择器用于精确指定日 K 或年 K 区间。“回到最新”保留当前跨度。

## 在应用里使用

链接 `base`、`duilib`、`ui_components`。将 `nim_comp::CreateAdvancedControl` 传给 `ui::GlobalManager::Startup`，或在现有工厂中调用。一个 XML 标签即可包含主图、成交量和时间导航条。

```xml
<StockChart name="price" renderer="cpu" gradient="true" dots="false" />
```

```cpp
auto* chart = static_cast<ui::StockChart*>(FindControl(L"price"));
chart->SetBars(std::move(bars));             // std::vector<ui::StockBar>
chart->SetMovingAverages({{5, 0xffa97e22}, {20, 0xff6966b0}});
chart->SetTimeRange(firstUnix, lastUnix);    // 两端均含
chart->SetRenderer(ui::ChartBackend::Direct2D);
```

- 在 UI 线程批量交付按时间严格递增的数据。时间字段使用 Unix 秒，成交量为本周期总量。传入 `std::move` 可将历史数组直接交给控件。相同时间戳的 `UpsertBar`、`UpsertMinute` 替换整条快照，新时间戳会插入对应位置。行情源负责交易日历、交易周期、复权和从累计量换算每周期量。
- 分时图使用 `SetIntradayPoints`，可配置 `SetSessions`、`SetPreviousClose` 和 `SetDisplayUtcOffsetMinutes`。会话区间包含开收盘时刻，`breakBefore` 可指定额外断点。样本的 `average` 使用 NaN 表示无均价值。`areatopcolor` 和 `areabottomcolor` 控制价格线下方渐变，`connectprices="false"` 切换为独立价格点。切换交易日时先清空旧分时序列，再替换会话和样本。
- K 线使用 `SetBars`，`SetBarPeriod` 选择刻度显示格式。日、周、月和年 K 由调用方提供已聚合 OHLCV。均线使用原始周期的收盘价，拥有足够预热数据后开始绘制。主图和概览按物理像素宽度采样，均线复用分块摘要。
- `SetVisibleRange(first, end)` 使用左闭右开原始索引，`SetTimeRange(first, last)` 使用包含两端的时间范围。日期区间无数据时返回 false。可通过 `SetEventMarkers` 添加绑定样本时间的标记。
- 默认使用 `renderer="cpu"`。在 Duilib 的 GDI 窗口中，`renderer="d2d"` 使用 Direct2D 软件栅格，将内容画入与 GDI 共享内存的 WIC 位图。`renderer="d2d-gpu"` 让 Direct2D 在物理显卡的持久纹理上绘制，每帧只读回脏区。三种模式共用行情、坐标、绘制精度和交互逻辑。
- 首绘后，`GetActualRenderTarget()` 返回实际目标，`GetRendererAdapterName()` 返回 GPU 路径使用的适配器。硬件或共享位图不可用时，控件依次尝试可用的 Direct2D 目标及 CPU DUI，并完整重画。`GetHardwareResult()` 和 `GetFallbackReason()` 可用于诊断。示例标题栏会显示实际渲染目标。

## 绘制和局部更新

缩小 K 线时，同一屏幕像素列内取第一根的开盘、最后一根的收盘、整列的最高和最低，并累加成交量。分时线保留列内首尾和按发生顺序排列的高低点。价格线和蓝色填充共用顶点，填充在每个连续交易时段内闭合。高密度均线每列取首尾有效值，十字游标可从原始收盘价查询对应周期的均值。

在交易时段和纵轴范围固定时，更新最后一笔分时会复用已画好的历史部分。重画区包含前一段连接线、旧点和新点、笔宽及抗锯齿边缘，并同步恢复该区域的填充、均价线和成交量。价格或成交量突破原有纵轴范围时，主图重新计算坐标。拖动和缩放共用一个可视范围，底部全历史概览保留缓存。

## 构建与运行

在仓库根目录使用 VS 2022 C++ 开发者 PowerShell，以下示例针对 v143、x64 和 Windows SDK 10.0.26100.0。

```powershell
MSBuild examples/stock_chart/stock_chart.vcxproj /m /p:Configuration=Release /p:Platform=x64 /p:PlatformToolset=v143 /p:WindowsTargetPlatformVersion=10.0.26100.0
.\bin\stock_chart64.exe --check
.\bin\stock_chart64.exe --benchmark cpu
.\bin\stock_chart64.exe --benchmark d2d
.\bin\stock_chart64.exe --benchmark d2d-gpu
.\bin\stock_chart64.exe --benchmark cpu --layered
.\bin\stock_chart64.exe --benchmark d2d --layered
.\bin\stock_chart64.exe --benchmark d2d-gpu --layered
```

若构建机默认按 UTF-8 解码旧版 Duilib 的 GBK 源文件，可用上面相同的架构、配置、工具集和 SDK，分别构建 `base/base.vcxproj`、`duilib/duilib.vcxproj`、`ui_components/ui_components.vcxproj`。仅在 Duilib 那次构建的环境变量 `CL` 中加上 `/source-charset:.936`，切换预编译头编码时使用 `/t:Rebuild`。三个依赖均构建完成后，用 `/p:BuildProjectReferences=false` 构建示例工程即可复用这些库。

## 压测口径

每种窗口和后端组合使用一个新进程，加载 1,000,000 根确定性生成的一分钟 OHLCV。窗口客户区为 1,200 × 700，初始范围为第 250,000 到 749,999 根。测试通过 Win32 鼠标消息驱动主图平移、导航选区平移、手柄缩放及滚轮缩放，每项预热 24 帧，再记录 144 帧。主图开启 MA5 和 MA20，另含成交量与全历史概览。

计时包含输入处理、数据聚合、绘制、窗口提交和 `GdiFlush`，不含桌面合成器下一次垂直同步等待。程序逐帧校验视口变化和实际绘制次数，检查平移缩放时的历史概览重建次数，并拒绝将 CPU 回退计作 Direct2D。内存来自 Windows 进程计数器，分别记录空窗、载入后、交互结束和进程峰值。

## 优化后百万根对照实测

Windows 11 Pro 26200，Core i7-13700，32 GiB 内存，x64 Release。新旧渲染器链接同一批图表、窗口、基准和数据代码。每种配置分三轮独立进程运行，普通窗口和分层窗口使用相同的鼠标轨迹。在第二轮对调新旧版本顺序。每项操作每轮预热 24 帧并记录 144 帧，正式计时关闭阶段诊断。

耗时列为三轮单帧 P95 的中位数，单位 ms。内存列是四项交互结束后的三轮中位数，单位 MiB，含 45.78 MiB 原始 OHLCV。工作集包含驻留的共享页面，两项指标采用不同口径。

| 后端与窗口 | 主图拖动 | 底部选区平移 | 手柄缩放 | 滚轮缩放 | 进程私有提交 | 进程工作集 |
|---|---:|---:|---:|---:|---:|---:|
| 旧 Direct2D DC · 普通 | 13.14 | 13.21 | 13.89 | 27.05 | 69.61 | 99.53 |
| Direct2D 共享位图 · 普通 | 8.37 | 8.99 | 11.86 | 10.87 | 70.83 | 103.82 |
| Direct2D GPU · 普通 | 10.31 | 10.05 | 13.60 | 10.80 | 107.56 | 128.03 |
| CPU DUI · 普通 | 6.16 | 5.70 | 5.77 | 9.05 | 61.81 | 84.82 |
| 旧 Direct2D DC · 分层 | 29.08 | 25.98 | 53.88 | 58.69 | 69.11 | 99.04 |
| Direct2D 共享位图 · 分层 | 8.19 | 8.26 | 9.84 | 9.91 | 70.05 | 103.41 |
| Direct2D GPU · 分层 | 9.33 | 9.32 | 12.76 | 9.81 | 107.59 | 127.96 |
| CPU DUI · 分层 | 10.92 | 12.92 | 14.69 | 13.95 | 61.82 | 84.85 |

本次三轮中，普通窗口的滚轮 P95 依次为旧 DC 12.90、65.62、27.05 ms，共享位图 11.66、10.87、10.86 ms，硬件纹理 7.28、46.98、10.80 ms。每次平移和缩放的全历史概览重建数均为零。CSV 记录了 30 个独立进程的实际目标、每项手势的 P50/P95/最大值、首绘时间以及进程内存。时间列为毫秒，所有内存列为 MiB。[逐轮数据](benchmark_results.csv)

在同一进程中连续回放四遍完整手势，每遍 672 次视口更新（含预热）。共享位图每遍结束时的私有提交为 70.95、70.34、70.71、71.03 MiB，峰值为 71.39 MiB。Intel GPU 对应值为 107.78、106.57、106.57、106.65 MiB，峰值为 107.78 MiB。

在独立的一次普通窗口回放中，另一个进程按 PID 采样 Windows GPU Process Memory 计数器。Intel GPU 路径取得 10 个样本，共享 GPU 内存观测最高为 28.03 MiB，专用 GPU 内存为 0.00 MiB。共享位图路径取得 9 个样本，两项均为 0.00 MiB。CPU 路径未出现该进程的 GPU 计数器实例。这些是抽样值，不能与进程工作集直接相加。

## Direct2D 瓶颈定位

首版普通窗口的滚轮 P95 在三轮中分别为 73.33、19.77 和 12.42 ms。该版只保存整帧分位数，无法还原 73.33 ms 那一轮的慢帧调用栈。现在可在同一帧上配对输入处理、数据聚合、均线蒙版构建与上传、绘制提交、GPU 回读及窗口开销。以下命令启用诊断。正式性能对照使用关闭诊断的新进程。

```powershell
$env:STOCK_CHART_PROFILE = '1'
.\bin\stock_chart64.exe --benchmark d2d-gpu
Remove-Item Env:STOCK_CHART_PROFILE
```

`profile_frame` 按本轮整帧耗时选出实际的 P95 帧与最慢帧，`profile_frame_stage` 列出该帧的各阶段。父阶段的 `inclusive_ms` 包含子阶段，各阶段的 `self_ms` 可以直接相加。各阶段各自的 P95 往往来自不同帧。

复跑旧代码时，一帧 13.20 ms 的滚轮操作花了 0.91 ms 聚合主图、3.53 ms 更新均线蒙版、3.33 ms 执行 `EndDraw`。在原 DC 目标上为两条均线分配独立纹理，上传中位数从 3.35 ms 降为 0.20 ms，但 `EndDraw` 从 2.63 ms 增至 6.37 ms。这次对照说明等候位置发生了转移。Direct2D 的 DC 目标会先画到内部位图，再经 GDI 写回。覆盖当前批次还在使用的位图也可能触发提前提交。[DC 互操作](https://learn.microsoft.com/en-us/windows/win32/direct2d/direct2d-and-gdi-interoperation-overview) · [CopyFromMemory](https://learn.microsoft.com/en-us/windows/win32/api/d2d1/nf-d2d1-id2d1bitmap-copyfrommemory)

默认的 Direct2D 目标将 WIC 和 GDI 两端映射到同一块像素内存。显式 GPU 模式则验证实际设备的适配器标识，只回读本次脏区。GPU 模式为两条均线和概览按需保留至多三张 A8 蒙版。针对当前 Intel 驱动的单变量对照中，两槽和三槽在相同手势后分别使用 252.05 和 108.05 MiB 进程私有内存。软件位图路径只需一张蒙版。

本机 DXGI 枚举顺序中，首项为 Microsoft Basic Render Driver，第二项 Intel UHD Graphics 770 可以显式创建设备。默认旧 DC 目标未公开其底层适配器。显式硬件路径在创建设备时核对适配器 LUID，GPU 基准在载入和交互结束时校验实际后端与硬件纹理，并报告适配器名称和 HRESULT。Windows 在某些环境中会把未设置软件标志的 Basic Render Driver 作为默认适配器。[DXGI 适配器枚举](https://learn.microsoft.com/en-us/windows/win32/direct3ddxgi/d3d10-graphics-programming-guide-dxgi)

最终构建另外在普通窗口运行了分阶段诊断。下表每行取该进程的实际滚轮 P95 帧，单位 ms。GPU 的同步回读包括等待 GPU、刷新 GDI 和按行复制。阶段中另含图元提交、蒙版构建、文字、位图合成等耗时。[P95 帧与最慢帧的阶段数据](benchmark_profiles.csv)

| 目标 | 整帧 | 主图聚合与几何 | 图表渲染合计 | 均线蒙版上传 | EndDraw | 同步回读 |
|---|---:|---:|---:|---:|---:|---:|
| 旧 Direct2D DC | 19.69 | 0.96 | 16.72 | 7.20 | 3.88 | — |
| Direct2D 共享位图 | 9.79 | 1.12 | 5.76 | 1.16 | 0.75 | — |
| Intel UHD 770 硬件纹理 | 9.72 | 1.27 | 5.81 | 0.07 | 0.04 | 2.54 |

无诊断的正式对照重现了旧 DC 的长尾，普通窗口有一轮滚轮 P95 为 65.62 ms，分层窗口有一轮为 72.91 ms。另做的旧 DC 逐帧诊断未捕获这一量级的滚轮 P95，因此不能把历史 73.33 ms 都算作纹理上传或设备等待。新 GPU 路径普通窗口仍有一轮滚轮 P95 为 46.98 ms。

## 首版百万根 K 线实测（优化前）

2026-12-02，本机 Windows 11 Pro（26200）、Intel Core i7-13700、32 GiB 内存，使用 VS 2022 v143 的 x64 Release。每种配置独立启动三次，每种手势共测 432 帧。两种 Direct2D 配置在全部轮次均确认实际后端为 Direct2D。

下表单位为 ms。前四列是各轮单帧 P95 的中位数，末列是从交付已生成的行情数组到首帧绘制完成的中位数。

| 后端和窗口 | 主图拖动 | 底部选区平移 | 拖动范围手柄 | 滚轮缩放 | 载入及首绘 |
|---|---:|---:|---:|---:|---:|
| CPU DUI · 普通 | 7.01 | 6.64 | 5.94 | 6.07 | 23.54 |
| Direct2D · 普通 | 15.65 | 16.29 | 20.23 | 19.77 | 34.65 |
| CPU DUI · 分层 | 8.04 | 7.99 | 8.07 | 10.90 | 28.92 |
| Direct2D · 分层 | 16.92 | 18.47 | 21.93 | 22.69 | 37.70 |

内存均为整个示例进程的 MiB。前四列取三轮中位数，最后两列取三轮最大值。100 万根原始 OHLCV 合计 45.78 MiB，已计入下表。进程计数器不单独测量显存。

| 后端和窗口 | 空窗私有提交 | 首绘后私有提交 | 交互后私有提交 | 交互后工作集 | 峰值私有提交 | 峰值工作集 |
|---|---:|---:|---:|---:|---:|---:|
| CPU DUI · 普通 | 13.50 | 61.66 | 62.04 | 84.80 | 62.21 | 87.30 |
| Direct2D · 普通 | 15.04 | 68.45 | 69.93 | 100.26 | 69.95 | 105.50 |
| CPU DUI · 分层 | 13.49 | 61.62 | 61.81 | 84.76 | 61.83 | 84.83 |
| Direct2D · 分层 | 14.98 | 68.45 | 69.95 | 100.25 | 69.95 | 103.51 |

四种配置在每轮拖动及缩放中的全历史概览重建次数均为 0。CPU 普通窗口在三轮的全部手势中，最慢一帧为 10.82 ms。Direct2D 普通窗口的滚轮波动最大，三轮 P95 分别为 73.33、19.77、12.42 ms，最慢一帧为 87.58 ms。以本机的百万根交互耗时和进程内存为依据，组件默认使用 CPU。
