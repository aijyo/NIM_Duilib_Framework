# NIM Duilib GPU 视频帧渲染与会议多路合图模块（`video_stage`）

`ui_components/video_stage` 是一个面向 `NIM_Duilib_Framework` 的**独立静态库模块**（零侵入 `duilib` 核心、零依赖 `ui_components.lib`），支持单路/多路视频会议 GPU 单纹理合图、可编程 HLSL/CSO Shader 执行管线（内置 `AlgorithmsUI` DCC/RAISR 超分与多格式渲染），以及无遮挡的 Duilib 原生键鼠与浮层交互（静音按钮、悬停工具栏、右键操作菜单、双击聚焦与键盘快捷键）。

---

## 一、架构与三种呈现模式（Mode A / B / C）

所有参会者的视频流先经过线程安全的三缓冲帧中心（`VideoFrameHub`）与统一帧率合并节拍，随后在 GPU（D3D11）中通过**单 Pass 合图**渲染到同一张 `CompositeRT` 纹理，再交由可插拔的 `IVideoPresenter` 上屏：

| 模式 | 类名 | 上屏链路 | 特点与适用场景 |
| :--- | :--- | :--- | :--- |
| **Mode A（默认）** | `D3D11OffscreenDuilibPresenter` | GPU 单纹理合图 → 双缓冲 Staging 异步回读 → DIB → Duilib `Paint()` | 100% 控件级原生融入，兼容分层/普通窗口、阴影、圆角、Tab/Scroll 嵌套与任意弹窗，零 Airspace 遮挡 |
| **Mode B（零回读）** | `D3D11DirectCompPresenter` | GPU 单纹理合图 → Flip-Model `IDXGISwapChain1` + `DirectComposition` 直出 + 同步透明 `DirectCompOverlayWnd` | **0 ms CPU 回读**、播放期宿主窗口零 `WM_PAINT`；利用 `Host → SurfaceWnd (WS_EX_NOREDIRECTIONBITMAP) → OverlayWnd (WS_EX_LAYERED, #01000000)` 属主链保 Z-Order，按键/悬停/右键菜单完全可用 |
| **Mode C（兜底）** | `SoftwareCpuPresenter` | 纯 CPU 多路色彩转换与圆角合成 → DIB → Duilib `Paint()` | 无 D3D11 硬件或 `DXGI_ERROR_DEVICE_REMOVED` 无法恢复时自动无缝降级 |

---

## 二、支持的视频格式与 Shader 执行管线

### 1. 支持的输入格式（`VideoPixelFormat`）
- **YUV 平面与透明融合**：`I420`（BT.601/709 Full & Limited，兼容 `i420_ps00`/`i420_ps09`）、`I420A`（4 平面含 Alpha 融合，兼容 `format_hlsl/1`）、`NV12`、`NV12A`（3 平面含 Alpha 融合，兼容 `format_hlsl/4`）、`NV21`
- **RGB 与通道打包**：`BGRA32`、`RGBA32`、`PackedYuvG_BR`（`format_hlsl/2`）、`PackedYuvR_GA`（`format_hlsl/3`）
- **零拷贝 GPU 纹理**：`D3D11Texture2D`（支持同设备 `ID3D11Texture2D*` 与跨设备 DXGI 共享句柄 `HANDLE` / NT Handle，支持 `BGRA`/`RGBA`/`NV12` 子资源视图）

### 2. 可编程 Shader 管线（`VideoShaderPipeline` / `IVideoShaderPass`）
- **单路前置增强（Pre-Composite）**：直接对各路视频 Y 平面执行 GPU 超分/锐化，无缝衔接合图 Pass：
  - `DccComputeUpscalePass`（`dcc_cs.cso` / `dcc_cs.hlsl`，2× 边缘定向 Compute Shader）
  - `DccPixelUpscalePass`（`dcc_vs` + `dcc_ps1` → `dcc_ps2` → `dcc_ps3`，三阶段 Pixel Shader 2× 超分）
  - `RaisrUpscalePass`（`camera_cs1/2/3.cso` + `camera_{small|large}{1..3}.bin` 1×/2×/3× 相机超分；`screen_cs.cso` + `screen.bin` 2× 屏幕共享超分；内置双帧历史 UAV 自动跳过静止 16×16 块）
- **全画布后处理（Post-Composite）**：支持内置 `UnsharpMask` / `WarmCinema` / `Grayscale` 或通过 `CustomPixelShaderPass` / `CustomComputeShaderPass` 动态挂载自定义 `.hlsl` / `.cso` 与每帧 `cbuffer` 更新回调。

---

## 三、快速接入示例

1. 在宿主 `.vcxproj` 中引用 `base.vcxproj`、`duilib.vcxproj` 与 `ui_components/video_stage/video_stage.vcxproj`。
2. 在窗口 XML 中放置 `<VideoStageBox name="video_stage" layout="grid" renderer="auto" targetfps="30" gap="8" cornerradius="8"/>`，并在窗口的 `CreateControl()` 中转发 `nim_video::CreateVideoStageControl(pstrClass)`。
3. 业务接入：
   ```cpp
   stage->SetShaderAssetDirectory(shader_dir);
   stage->UpsertParticipant({ "alice", L"Alice", false, true, true });
   stage->PushVideoFrame("alice", nim_video::VideoFrameView::FromI420(y, ys, u, us, v, vs, w, h));
   stage->AttachTileAction([](const std::string& uid, nim_video::VideoTileAction act) {
       if (act == nim_video::VideoTileAction::ToggleMute) { /* 通知 RTC SDK 静音 */ }
   });
   ```

---

## 四、问题排查与工程修复经验沉淀

在本次开发与真机验证中，踩到并彻底解决了以下 4 个具有代表性的 Windows + Duilib 工程坑，记录如下以便后续排障复用：

### 1. 跨屏 / 快速拖动窗口出现浅灰圆角“白框”与画面分离

- **现象**：将窗口快速拖动，或从屏幕 A 拖向屏幕 B（一半在 A、一半在 B）时，画面窗口背后会分离出一个实心浅灰圆角大框，单独停留在屏幕 A 上。
- **排障过程与误区**：
  - 初期曾怀疑是 30fps `UpdateLayeredWindow(&stale_pt)` 拖动期抢位或 DWM 非客户区圆角属性未关，尝试过 `DWMWA_NCRENDERING_POLICY = DWMNCRP_DISABLED`、`DWMWA_WINDOW_CORNER_PREFERENCE = DWMWCP_DONOTROUND` 以及在 `WM_ENTERSIZEMOVE`..`WM_EXITSIZEMOVE` 期间屏蔽 `WM_PAINT`，但灰框依然复现。
  - **关键定位手段**：
    1. 枚举进程内所有 `HWND` 确认并不存在第二个应用窗口；
    2. 在拖动回调中每 250ms 枚举全桌面可见顶层窗口并输出日志（`--drag-log`），同时用 `EnumDisplayDevices` 检查多屏驱动；
    3. 发现机器两块屏运行在**异构显示驱动**上：`DISPLAY1`（主屏 `0..1920`）是 `Microsoft Basic Display Driver`，`DISPLAY2`（左屏 `-1920..0`）是 `Intel(R) UHD Graphics 770`；拖动跨屏时 `explorer.exe` 会为带 `WS_THICKFRAME` 的窗口拉起系统贴靠/非客户区层（`XamlExplorerHostIslandWindow`），而 `Microsoft Basic Display Driver` 不支持亚克力半透明模糊，直接退化成了实心浅灰圆角块；
    4. 通过 `--popup-style`（去掉 `WS_THICKFRAME`）做 A/B 对照，灰框 100% 消失，而带 `WS_THICKFRAME` 的分层/非分层模式均会复现。
- **最终根治方案**：
  - 自定义皮肤的无边框 Duilib 窗口**不要使用 `WS_OVERLAPPEDWINDOW`（其隐含 `WS_THICKFRAME` 与 `WS_EX_WINDOWEDGE`）**，应改为：
    ```cpp
    DWORD style = WS_POPUP | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU | WS_CLIPCHILDREN | WS_CLIPSIBLINGS;
    ```
  - 同时在宿主窗口 `HandleMessage` 中基于 `WindowImplBase::OnNcHitTest` 已返回的 `HTLEFT..HTBOTTOMRIGHT`，用 `WM_SETCURSOR` + `WM_NCLBUTTONDOWN`/`WM_MOUSEMOVE`/`WM_LBUTTONUP` 自行实现八方向边框拖拽缩放（遵守 `GetMinInfo()`），既彻底消除 Windows 11 跨屏灰框，又保留完整缩放与任务栏最小化/最大化能力（见 `examples/video_meeting/main.cpp` 与 `meeting_form.cpp`）。
- **经验总结**：遇到桌面残影/白框类问题，**不要凭直觉猜 DWM 参数**，先用 `EnumWindows` + `EnumDisplayDevices` 查清窗口归属进程和显卡拓扑，再用最小风格开关做 A/B 对照，能一步定位真因。

### 2. 池化覆盖层 `VideoTileOverlay` 在 `Arrange()` 后全部叠回左上角 `(0, 0)`

- **现象**：视频帧左上角角标出现 `D3D11Tex` 与 `Screen RAISR 2x | I420` 多个文字叠画在一起。
- **根因**：`VideoStageBox` 继承自 `ui::Box`，池化的 `VideoTileOverlay` 设置了 `SetFloat(true)`。当窗口内任意 `width="auto"` 文本更新触发父容器 `Arrange()` → `Box::SetPos()` 时，默认 `ui::Layout::ArrangeChild` 会对所有 `IsFloat()` 子控件调用 `SetFloatPos`，把全部 Tile 重置到 `(rc.left, rc.top)`。
- **修复**：为 `VideoStageBox`（以及 Mode B 的 `DirectCompOverlayWnd` 根容器）传入专用的空操作布局 `VideoStageControlLayout`（`ArrangeChild` 不改写子项坐标），并在 `SetPos` 中通过 `ApplyOverlayRects()` 统一按 `TilePlacement` 定位。

### 3. 分层窗口启动与状态同步期的冗余 `WM_PAINT` 风暴

- **现象**：`drag_trace.log` 显示窗口刚创建几十毫秒内收到了上百条重复 `WM_PAINT`。
- **根因**：Duilib 分层窗口中 `Window::Invalidate()` 原本会无条件 `PostMessage(WM_PAINT)`（不会像非分层窗口那样由系统自动合并脏区），而 `VideoTileOverlay::UpdateVisualState()` 每次同步都无条件调用 `SetText`/`SetBorderColor`/`SetStateColor`/`SetVisible`。
- **修复**：
  1. 在 `VideoTileOverlay::UpdateVisualState()` 与 `UpdateHoverBarVisibility()` 中对所有属性增加“值变化才写入”的脏值保护；
  2. 在框架层 `ui::Window`（`duilib/Core/Window.h` / `Window.cpp`）新增 `m_bPaintPosted` 合并标记，保证同一窗口在途的 `PostMessage(WM_PAINT, 0, 0)` 至多 1 条，进入 `Window::Paint()` 后再复位。

### 4. 动态加载 `d3d11.dll` 析构顺序与工具集/代码页坑

- **析构崩溃（`0xC0000005`）**：当 `VideoFrameHub` 或外部调用方仍持有 `ComPtr<ID3D11Texture2D>` 时，若在切换后端或 `Reset()` 阶段过早 `FreeLibrary(d3d11.dll)`，后续 `Release()` 会跳进已卸载 DLL 触发访问违例。
  - **修复**：`d3d11.dll`/`dxgi.dll`/`dcomp.dll` 按进程生命周期驻留（仅释放 COM 接口与设备资源，不卸载系统 DLL），且 `VideoStageBox::~VideoStageBox()` 先 `frame_hub_.Clear()` 再 `presenter_->Reset()`。
- **Debug ABI 与 UTF-8 系统代码页坑**：
  - 本机仅安装 VS 2022（`v143`），若误链接其它工具集（如 `v145`）预编的 Debug `duilib_d.lib`，窗口销毁时会因 Debug STL 迭代器代理 ABI 不一致触发 `0xC0000409`。
  - Windows 开启 UTF-8 Beta（代码页 `65001`）时，编译仓库原有 GBK 源码（`duilib.vcxproj`）需带 `$env:CL = "/source-charset:.936"` 并重建 PCH（`/t:Rebuild`）。

### 5. CPU 模式最大化 / 短时卡顿后 UI 永久失去键鼠响应（但视频仍在播放）

- **现象**：在 Mode C（CPU 软件合成）最大化，或在多页场景批量切换视频源出现短时卡顿后，画面中的视频流仍在持续刷新、系统任务管理器显示进程“正在响应”，但窗口内所有鼠标移动与点击（包括右上角最小化/还原/关闭按钮）完全失效，UI 线程单核 CPU 长期维持在 ~100%。
- **根因（Win32 消息队列优先级导致的输入饥饿）**：
  - Win32 `PeekMessageW` 严格遵循优先级：**Sent 消息（`SendMessage` / `WM_NULL`） > Posted 消息（`PostMessage`） > 硬件输入消息（`WM_MOUSEMOVE`、`WM_LBUTTONDOWN`、`WM_KEYDOWN`） > 合成 `WM_PAINT` / `WM_TIMER`**。
  - 旧版 `ui::TimerManager`（`duilib/Utils/TimerManager.cpp`）由独立多媒体定时器线程每 `16 ms` 无条件调用 `PostMessage(m_hMessageWnd, WM_USER_DEFINED_TIMER, 0, 0)`，没有任何在途合并；且 `TimerManager::Poll()` 在执行回调**前**采样 `currentTime`，回调结束后仍用旧的 `currentTime + uPause` 重新入队。
  - 一旦单帧合成耗时超过 `16 ms`（如 CPU 模式全屏合成）或 UI 线程短暂阻塞，多媒体线程就会不断向队列堆积 `WM_USER_DEFINED_TIMER`；每次 `Poll()` 消费 1 条又产生数条新消息，且下一拍时间已过期，导致 Posted 队列**永远无法排空**。于是 Sent 消息（`WM_NULL`）与 Posted 消息（视频定时器 + `WM_PAINT`）持续运行，而优先级更低的硬件鼠标/键盘消息被永久饿死。
- **根治方案**：
  1. **定时器消息原子合并与执行后重排**（`duilib/Utils/TimerManager.h` / `TimerManager.cpp`）：引入 `std::atomic<bool> m_bTimerMsgPosted`，`TimeCallback` 仅在无在途消息时投递 1 条 `WM_USER_DEFINED_TIMER`，并在 `WndProcThunk` 完成 `Poll()` 后通过 RAII Guard 复位；周期定时器在回调**完成后**重新采样 `QueryPerformanceCounter(&postTime)` 并以 `postTime + uPause` 入队，确保即便单帧超时，帧间也必有排空窗口响应键鼠输入。
  2. **分层窗口 `WM_PAINT` 合并**（`duilib/Core/Window.h` / `Window.cpp`）：通过 `m_bPaintPosted` 将同一帧内多次 `Invalidate()` 合并为最多 1 条 `PostMessage(WM_PAINT, 0, 0)`，消除次级队列洪泛。
  3. **CPU 合成热点优化**（`ui_components/video_stage/video_presenter.cpp`）：将 YUV→RGB 改为 10-bit 定点整数运算，仅在四角圆角区域执行 `RoundedRectCoverageCpu`（跳过 99.9% 内部像素的 `std::sqrt`），内部不透明像素直接打包写入 BGRA，大幅降低 CPU 模式帧耗时与单核占用。

---

## 五、会议室多路视频源调度机制（可见优先 + 串行加载 + 异步回收）

在多页会议室（例如 2～3 页、12～24+ 参会者）切换视频文件夹、重洗视频源、新增流或快速翻页时，如果直接为全员并发打开 Media Foundation 解码器并在 UI 线程同步销毁旧流，会导致界面长时间卡死和解码器锁竞争。为此，`VideoStageBox` 与 `examples/video_meeting` 采用以下解耦调度架构：

### 1. 配置意图（Config）与运行时解码器（Active Reader）分离

- **为什么这样做**：业务层（添加用户、选择目录、重洗视频、修改静音）需要立即记住每个参会者对应的视频源，但不应该把“记录配置”与“同步打开/关闭重型解码器”耦合在 UI 线程上。
- **实现方式**（`examples/video_meeting/media_source.h` / `media_source.cpp`）：
  - `configs_` 仅保存每个 `user_id` 的轻量配置（类型、路径、显示名、随机起点、静音状态、递增版本号 `revision`）；批量操作通过 `BeginBatchUpdate()` / `EndBatchUpdate()` 合并为单次调度，UI 线程耗时 O(1)。
  - `active_readers_` 仅保存**当前真正运行或正在打开的解码器实例**，由统一的 `ReconcileLocked()` 按当前可见集与版本号自动对齐。

### 2. 可见集合驱动按需激活（未显示的源不加载）

- **为什么这样做**：翻页之外或 Spotlight 模式下不可见的流若持续解码，会成倍浪费磁盘 I/O、CPU/GPU 解码器和内存，还会拖慢当前页的首帧点亮；合成动画流同理。
- **实现方式**：
  - `VideoStageBox`（`ui_components/video_stage/video_stage_box.h` / `video_stage_box.cpp`）提供 `GetVisibleUserIds()`、`AttachVisibleUsersChanged()` 与 `ClearStreamFrame()`；每当布局计算（`RebuildLayoutAndOverlays()`）使当前可见用户有序列表发生变化（翻页、Grid/Speaker/Spotlight 切换、Pin/Unpin、增删成员）时，立即通知宿主。
  - `VideoMeetingForm::OnVisibleUsersChanged()` 将可见列表同步给 `MediaSourceManager::SetVisibleUsers()` 以及合成流线程：
    - **隐藏页流**：仅保留 `configs_`，不创建 `IMFSourceReader`、不占解码线程；切回该页时自动恢复加载；合成动画与 `gpu_tex` 定时刷新也自动跳过不可见用户。
    - **切源清残影**：调用 `stage_->ClearStreamFrame(uid)` 清除旧流缓存帧，避免新源打开前宫格停留在上一个视频的残影画面。

### 3. 单通道串行优先级加载（One-by-One Serial Loader）与瞬时取消

- **为什么逐个加载而不是同时加载**：9 宫格同时发起多个 `MFCreateSourceReaderFromURL` 会触发 Media Foundation / DXVA MFT 内部全局锁竞争与磁盘随机读风暴，造成所有宫格一起长时间黑屏甚至卡顿。
- **实现方式**：
  - `MediaSourceManager` 运行专用后台线程 `loader_thread_`，严格按当前页布局顺序（主画面/左上角优先）从 `load_queue_` **逐个取出并串行打开**。
  - 每路在 `loader_thread_` 完成 `MFCreateSourceReaderFromURL` → 格式协商 → 可选随机 seek → **解码并输出首帧让该宫格先亮起**后，再移交给独立的播放线程按 PTS 稳态播放，随即继续加载下一路。
  - 若加载途中用户再次翻页、切换布局或重洗目录，`ReconcileLocked()` 会直接作废尚未出队的过期请求（置 `stop = true` 并重建优先级队列），新页视频立刻插队到队首，不浪费时间加载已不可见的旧页。
  - `MediaSourceManager::GetLoadStats()` 暴露实时进度（配置总数、当前页目标数、已出帧就绪数、排队数），会议室底部状态栏按约 200ms 节奏显示逐个加载进度与隐藏页休眠数量。

### 4. 后台异步回收（Async Reaper）与音频懒加载（Lazy Audio Open）

- **为什么不能在 UI 线程 `join()`**：旧流可能正阻塞在 `MFCreateSourceReaderFromURL`、`ReadSample` 或 `waveOutClose`，在 UI 线程串行 `join()` 几十个线程会直接冻结界面数秒。
  - **实现方式**：UI 线程淘汰旧流仅设置 `reader->stop = true` 并压入 `retire_queue_`，由后台 `reaper_thread_` 异步等待 `open_finished` 条件变量并执行 `video_worker.join()` 与 COM 释放（仅在程序退出 `Shutdown()` 时同步等待收尾）。
- **为什么音频要懒加载**：会议场景通常同时只有 1 路取消静音，其余 8 路处于静音状态。若每路 MP4 都提前打开第二份音频 `IMFSourceReader` 与 `waveOut` 句柄，会让打开耗时与线程数翻倍。
  - **实现方式**：`video_worker` 仅在检测到该流实际未静音（`!muted && audio_enabled_`）时才懒启动 `RunAudioFileWorker()`，打开后直接 seek 到当前视频时钟 PTS 实现无缝音画同步，并在 `video_worker` 退出前由其唯一负责 `join()` 收尾。

### 5. 内存与线程控制：帧缓存严格按可见集裁剪 + 约束解码器并发 + 隐藏/最小化停渲染

多路高清 MP4 场景下，即使只打开当前页 9 路，若不做帧缓存裁剪与解码器参数约束，内存仍可能飙升至 650～720 MB、线程数达到 170+。根因与对应治理策略如下：

1. **`VideoFrameHub` 与 GPU 纹理仅缓存可见流（Off-Page 零帧留存）**：
   - **原因**：`VideoFrameHub` 为每路维护三缓冲（1080p NV12 约 `3 × 3.1 MB ≈ 9.3 MB/路`），`VideoD3D11Compositor` 亦为每路缓存输入纹理与 RAISR 历史 UAV。此前仅在移除用户时清理，翻页后隐藏页的帧与纹理仍长期常驻内存，且正在退出的旧流尾帧还可能重新建槽。
   - **实现**：`VideoFrameHub::SetAllowedStreams(visible_ids)` 在布局/翻页变更时**同步淘汰非可见槽位**并在 `PushFrame()` 入口 O(1) 丢弃非可见用户的迟到帧；`VideoStageBox::NotifyEffectiveVisibleUsers()` 同步调用 `frame_hub_.SetAllowedStreams()` 与 `presenter_->PruneStreams()`，将帧缓存与显存严格封顶在当前可见路数内。
2. **限制 Media Foundation 软件解码器线程数与前瞻缓冲**：
   - **原因**：24 核环境下，Windows 软件 H.264 解码器 `msmpeg2vdec.dll` 默认每个 `IMFSourceReader` 开启多达 **16 个工作线程**及对应的多线程并行 DPB 缓冲（9 路 = 144 个解码线程、约 450～500 MB 内存）；同时默认开启 `MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING` 会为每路额外挂入重型 Video Processor MFT 与表面池。
   - **实现**（`examples/video_meeting/media_source.cpp`）：
     - `OpenVideoFileReader()` 优先以 `MF_LOW_LATENCY = TRUE` 且**不启用** `MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING` 打开标准 H.264/HEVC MP4（原生直出 NV12），仅在非标准格式协商失败时再回退开启 Video Processing；
     - 通过 `ICodecAPI` 设置 `CODECAPI_AVDecNumWorkerThreads = 1` 与 `CODECAPI_AVLowLatencyMode = TRUE`，将 9 路软件解码线程从 ~144 条压降至 ~9 条，显著降低每路 DPB 内存占用。
3. **窗口最小化或隐藏时停止渲染与解码**：
   - **原因**：窗口最小化或不可见时，继续解码视频、生成合成动画、上传 GPU 纹理和持有帧缓存毫无收益。
   - **实现**：`VideoStageBox::MessageHandler()` 监听 `WM_SIZE`（`SIZE_MINIMIZED` / `SIZE_RESTORED` / `SIZE_MAXIMIZED`）与 `WM_SHOWWINDOW`，连同控件自身的 `SetVisible_()` / `SetInternVisible()` 统一收口到 `NotifyEffectiveVisibleUsers()`。窗口隐藏/最小化时有效可见集变为空集 `{}`，自动触发帧缓存与纹理清空、所有活跃解码器异步停止、合成动画线程休眠与 `gpu_tex` 暂停（实测最小化时总 CPU 占用降至 **0%**）；恢复显示时自动按可见顺序逐个点亮当前页。
