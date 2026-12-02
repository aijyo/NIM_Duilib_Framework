# Flash 控件的离线运行时

Flash 控件用 Microsoft Edge WebView2 承载 Ruffle 0.8.0。Ruffle 的 JavaScript 和 WebAssembly 文件放在应用程序 EXE 同级的 `ruffle/` 目录。首次准备发行包时下载一次，播放时从本地读取。WebView2 是单独的 Windows 运行时，部署到离线电脑时可使用微软提供的对应体系结构的 Evergreen 独立安装程序。[Ruffle 自托管说明](https://github.com/ruffle-rs/ruffle/blob/v0.8.0/web/packages/selfhosted/README.md) · [微软 WebView2 运行时分发说明](https://learn.microsoft.com/microsoft-edge/webview2/concepts/distribution)

## 准备播放器

在仓库根目录执行以下命令。默认安装到 `bin/ruffle/`。脚本使用 Python 3 标准库，校验官方发布包和许可证文件的 SHA-256 后安装，再次执行会核对已安装文件。

```powershell
python tools/fetch_ruffle.py
```

将应用交付给使用者时，把整个 `ruffle/` 文件夹与 EXE 一起复制。保留两个带哈希文件名的 WASM 模块，Ruffle 会根据浏览器支持的 WebAssembly 特性选择模块。[Ruffle 0.8.0 自托管发布包与校验值](https://github.com/ruffle-rs/ruffle/releases/expanded_assets/v0.8.0)

## 离线打包

在线准备机的 `tmp/ruffle-archives/` 中有以下两个上游文件。将它们复制到离线打包机的同一缓存目录，或用 `--cache` 指定路径。

| 文件 | SHA-256 |
| --- | --- |
| `ruffle-0.8.0-web-selfhosted.zip` | `9c08a0220a79dbe410435499d576d7ce6d0f146b4691ceb1e4e4d46ed2cf0bc4` |
| `ruffle-0.8.0-web-LICENSE.md` | `83e0a3ea1690281ca2c70f92c17dff9a05f110c0100242478a89bb0a06e815a3` |

例如，把播放器部署到离线打包目录的 EXE 旁可执行以下命令。

```powershell
python tools/fetch_ruffle.py --offline --cache D:/packages/ruffle --dest D:/distribution/ruffle
```

校验报错时，错误会列出损坏或缺失的文件。可在空目标目录中用完整缓存重新部署。

## 许可证

上游将 Ruffle 按 MIT 或 Apache-2.0 双许可证发布。脚本保留发布包的 `LICENSE_MIT` 和 `LICENSE_APACHE`，并将同一版本的 Web 组件和第三方依赖声明安装为 `THIRD_PARTY_NOTICES.md`。分发时请保留这三个文件。[上游许可证和第三方声明](https://github.com/ruffle-rs/ruffle/blob/v0.8.0/web/LICENSE.md)

## 验证实际播放

准备好运行时和 WebView2 SDK 后，可在 Visual Studio 2022 开发者 PowerShell 中单独运行 Flash 回归测试。它创建屏幕外的窗口，检查异步错误、快速切换、创建时关窗、暂停与续播，并通过画面验证课程成功加载相对路径的子 SWF。测试还会核对 XML 初始化的声音按钮，以及在播放期间用 C++ 修改后的位置、尺寸和颜色。

```powershell
msbuild tests/flash_smoke/flash_smoke.vcxproj /p:Configuration=Debug /p:Platform=x64 /p:PlatformToolset=v143
.\bin\flash_smoke64_d.exe
```
