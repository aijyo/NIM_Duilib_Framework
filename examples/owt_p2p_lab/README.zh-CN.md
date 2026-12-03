# OWT P2P 媒体实验台

这是独立的 Windows x64 Duilib 示例。两个窗口各自运行一个 OWT P2P 端点；每个窗口左侧为本地预览，右侧为收到的对端画面。默认使用不同的合成测试图和带噪测试音，可在没有摄像头的机器上体验。详细的接口对应关系在 [DESIGN.zh-CN.md](DESIGN.zh-CN.md)。

## 本机开始体验

已编译时，双击本目录的 **双端体验.cmd**。或从 PowerShell 运行：

```powershell
.\start-pair.ps1
.\start-pair.ps1 -Codec snac -Port 27655
.\start-pair.ps1 -Codec encoded -Port 27656
```

每条命令各启动一对端点。第一组使用 Opus；第二组让 OWT 调用真实 SNAC 编解码器；第三组由业务每 20 ms 生成 SNAC 负载并通过 `EncodedAudioStreamProvider` 发送。第三组的发送音频来自示例的外部生成器，接收端经过 OWT 解码和正常播放。运行一组时可关闭其他窗口，避免多个通话同时播放。

1. **看清发送与接收的区别**。等两端均收到音视频，在 A 开发送灰度，观察 A 的本地和 B 的远端同时变灰。关掉后，在 B 开接收灰度，此时 A 的本地画面继续保持彩色。
2. **体验真实视频算法**。在 A 打开“区域分割着色”。A 的本地预览和 B 收到的画面将显示色块与分割边界。面板中可以看到真实处理的帧数和耗时。
3. **听真实降噪**。在 A 打开“NS Default 3”，对比 B 听到的声音、处理前后 RMS 与回调耗时。算法在发送编码前按 10 ms 处理，走 16 kHz 单声道语音路径。两端戴耳机或分用设备更容易辨别听到的方向；两个本机窗口会共用系统默认播放设备。
4. **检查压缩负载**。打开接收编码音频观察器或编码视频观察器，查看实际观察到的格式和数据。在发端启用 VP8 标记实验后，观察发送、接收还原计数以及右侧视频是否继续播放。发送侧会等待接收端就绪。
5. **比较采集处理**。逐轨 APM 前、逐轨编码前和解码后处理可以在通话中挂卸。设备级 APM 前后及最终混音的处理器在首次建厂前注册，开关控制旁路。自定义 AEC 模式使用实际播放参考和延迟；选择该模式时，逐轨 APM 前处理不可同时启用。切换输入源或 AEC 配置时按界面提示重启端点。

以 A 发给 B 为例，语音经过 A 的麦克风或合成源、WebRTC 音频处理、可选的逐轨降噪，再由 Opus 或 SNAC 编码。B 先取得编码音频观察回调，随后解码、逐轨处理、混音并送入播放设备。直接发送预编码音频时，A 的外部编码器直接给 provider 供包。视频在 A 的 I420 处理器内做区域分割或灰度，然后分给本地预览和 VP8 编码器；B 的解码后处理只作用于 B 的显示。信令和标记实验的控制确认走 TCP，媒体经过 WebRTC。

## 构建

需要 Visual Studio 2022 的 C++ x64 工具、Windows SDK、CMake，以及包含本次接口修改的 OWT `dev_2026`（如 `cc8d647`）。先在 OWT 源码根目录运行其 `scripts/build_windows.py` 构建 **x64 Release**。然后在此子项目运行：

```powershell
.\build.ps1 -OwtRoot 'D:\code\work\owt-dev-2026\src' `
  -AlgorithmsDir 'D:\code\ai_work\zoom\AlgorithmsUI\app' `
  -SnacDll 'D:\code\work\owt-snac-local\model\build\snac_codec.dll' `
  -SnacAssets 'D:\code\ai_work\zoom\AlgorithmsUI\source\native_assets'
```

这三个算法参数可省略。基础的 Opus、VP8 和公共处理接口使用默认 OWT SDK。脚本独立构建 Duilib 的 base、duilib 库和本项目的 GUI、探针。生成的 VS 工程在 `build`，可执行程序和皮肤在 `build/Release`。路径设置保存在本机 `build/local.json`，供双端启动器读取。

- `AlgorithmsDir` 指向 AlgorithmsUI 的发布目录，包含 `CameraAlgorithms.dll`、`NativeRuntime/AlgorithmsNS.dll`、`NativeModels/ns_default3_native.bin`。适配层在开启指定算法时才载入对应 DLL。
- `SnacDll` 使用本地 SNAC demo 构建的插件，并保留它旁边的 `onnxruntime.dll`。`SnacAssets` 是同一模型版本的资源目录，包含 `snac_encode.onnx`、`snac_decode.onnx`。这里复用已有插件和模型，不在示例里复制权重。
- 双端启动器为子进程提供以上目录。直接启动单个 EXE 时，会自动兜底读取同级或上级 `local.json` 中的路径；也可以点标题栏 **设置** 按钮（或右下角按钮）修改并持久化保存到 `owt_p2p_lab_settings.ini`，或通过 `OWT_LAB_ALGORITHMS_DIR`、`OWT_LAB_SNAC_DLL`、`OWT_LAB_SNAC_ASSETS` 环境变量与命令行参数覆盖。

## 相机、麦克风和局域网

单机用 A 的实际设备和 B 的合成输入，可运行 `.\start-pair.ps1 -SourceA device`。使用一个端点的“设备”选项可打开本机默认麦克风和可用摄像头。双机时在各自机器打开一个程序，顶部工具栏与标题栏 **设置** 窗口已将 **本端监听 IP/端口** 与 **对端连接 IP/端口** 分开配置：A 填本机可访问的局域网 IP 或 `0.0.0.0`（设置窗口支持一键探测填入本机局域网 IP）并点 **监听**，B 在对端连接框填 A 的局域网 IP 与相同端口并点 **连接**。两端选择相同的音频模式。局域网需要允许信令 TCP 端口和 WebRTC 进程的 ICE 媒体连接。示例使用直接信令，适用于本机和可互达的受信任局域网。

## 自动验证

探针与桌面窗口使用同一个 `Session`。通过 Python 标准库启动两个独立进程，在真正的 P2P 通道上操作开关和比较数据。

```powershell
py -3 verify/test_pair.py --probe build/Release/owt_p2p_probe.exe --output runs/opus --case opus
$c = Get-Content -Raw build/local.json | ConvertFrom-Json
py -3 verify/test_pair.py --probe build/Release/owt_p2p_probe.exe --output runs/full `
  --algorithms "$($c.AlgorithmsDir)" --dll "$($c.SnacDll)" --models "$($c.SnacAssets)"
```

主要文件有 `ui/`（Duilib 窗口）、`session/`（P2P 会话、TCP 信令和成对实验控制）、`media/`（媒体回调、测量与渲染）、`algorithms.cpp`（真实算法适配）和 `codec.cpp`（SNAC 插件及预编码发送）。
