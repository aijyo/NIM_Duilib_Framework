# 在现有 Duilib 程序中使用 CEF

本仓库提供两条 Windows 构建路径。原 Visual Studio 解决方案使用随库分发的 NIM CEF 3.2623.1401（Chromium 49.0.2623.110）。现代 CMake 工程使用 **CEF 158.0.6+g23f1736，Chromium 158.0.8127.89**。这是 2026-12-02 核对官方索引时，Windows x86 和 x64 共同提供的最高稳定主版本。项目按版本和 SHA-256 固定输入，两种内核各自有完整的头文件、wrapper 和运行时。[CEF 发布索引](https://cef-builds.spotifycdn.com/index.html) · [SDK 下载脚本](../tools/fetch_cef.py)

## 构建与测试

在仓库根目录运行以下命令。现代路径使用 Windows、支持 C++20 的 MSVC、Windows SDK、Python 3、系统 tar 和 CMake 3.21 或以上。下面的生成器对应本次验证的 Visual Studio 2026，需使用支持该生成器的 CMake 版本。两种架构分别配置构建目录。

```powershell
py -3 tools/fetch_cef.py x64
cmake -S cmake/cef-modern -B tmp/cef-build-x64 -G "Visual Studio 18 2026" -A x64
cmake --build tmp/cef-build-x64 --config Release --parallel
ctest --test-dir tmp/cef-build-x64 -C Release --output-on-failure
& .\tmp\cef-build-x64\bin\cef\Release\cef.exe
```

32 位把命令中的 `x64` 改为 `Win32`。调试应用时可将 `Release` 改为 `Debug`，CEF minimal 分发包为两种配置提供同一套 Release 运行时。已有离线归档可用 `--archive <文件>` 校验后安装。若使用独立 SDK 目录，配置 CMake 时传 `-DCEF_ROOT=<目录>`。[构建工程](../cmake/cef-modern/CMakeLists.txt) · [浏览器回归程序](../tests/cef_smoke/main.cpp)

独立输出位于 `tmp/cef-build-<架构>/bin/<应用>/<配置>/`。分发整个应用目录，其中包含同名 EXE 和 DLL、libcef、Chromium 的资源及 locales、Duilib 皮肤和许可文件。EXE 是 CEF 提供的沙箱启动程序，它将沙箱上下文交给客户 DLL。构建脚本按 CEF 的 Windows 要求为输出目录赋予受限应用包读取和执行权限。安装程序应在实际安装目录复现该权限。现代示例使用当前用户的 LocalAppData 存放独立的配置和缓存。[Windows 沙箱要求](https://chromiumembedded.github.io/cef/sandbox_setup)

## 接入自己的窗口

已有项目可以继续使用原解决方案构建。要切换到现代内核，应按同一架构重编调用 CEF 的模块。下面演示在自己的 CMake 工程中使用仓库提供的目标。应用的入口仍为原来的 `wWinMain`。

```cmake
cmake_minimum_required(VERSION 3.21)
project(my_ui LANGUAGES C CXX RC)
add_subdirectory(path/to/NIM_Duilib_Framework/cmake/cef-modern nim_duilib)
nim_cef_client(my_ui_app main.cpp main_window.cpp app.rc)
```

沿用示例的初始化和关闭顺序。在主线程调用 `CefManager::Initialize`，传入可写的绝对用户数据目录和渲染模式，运行 Duilib 消息循环。关窗时使用 `CefManager::PostQuitMessage` 等待最后一个浏览器关闭，之后由初始化线程调用 `UnInitialize`。现代启动适配器在进入应用入口之前处理子进程。样例代码还演示了注册 XML 自定义工厂，以及在浏览器创建后绑定桥接函数。[启动适配器](../cmake/cef-modern/bootstrap.cpp) · [示例入口](../examples/cef/main.cpp) · [窗口与控件工厂](../examples/cef/cef_form.cpp)

### 原生子窗口的关闭顺序

旧版 Chromium 49 的原生浏览器在另一个 UI 线程创建子 HWND。宿主窗口收到 `WM_CLOSE` 时，对该窗内的原生浏览器控件调用 `DeferWindowClose(resume_close)`。若有控件返回 `true`，标记本次消息已处理，保留父 HWND，到回调里重新投递 `WM_CLOSE`。回调用窗口的 `ToWeakCallback` 绑定，同一窗口只保留一次待处理的重试。所有控件都就绪后，在父 HWND 有效时对打开开发者工具的控件调用 `DettachDevTools()`，然后请求 `CefManager::PostQuitMessage` 并执行原有窗口关闭逻辑。示例里的两个原生控件复用了这个顺序，现代原生模式也可使用同一接口。[完整关窗示例](../examples/cef/cef_form.cpp) · [控件接口](../ui_components/cef_control/control/cef_control_base.h)

| 老项目用法 | 现代内核的对应行为 |
| --- | --- |
| XML `CefControl`、`CefControlBase*` | 继续在窗口自定义工厂注册。普通非分层窗口可承载原生子 HWND，分层窗口选离屏控件。模式与初始化参数一致。 |
| `LoadURL`、`LoadString(html, url)` | 支持导航及绝对 Windows 文件路径。HTML 指定 HTTP、HTTPS 或 file 基址时可继续解析相对 URL，数据由当前浏览器主文档的资源处理器返回。空基址及其他协议使用 data URL。 |
| `NimCefWebInstance.call/register`、`RegisterCppFunc`、`CallJSFunction` | 保留示例使用的双向桥接。注册和调用时机可参照本地测试页。能导航至外部页面的窗口应按页面来源控制可用的本机操作。 |
| 指定 iframe | 主框架可省略参数，也可以沿用按 frame 名称调用的重载。按标识调用请使用现代重载入口 `CallJSFunctionByFrameId(name, params, callback, frame->GetIdentifier())`。CEF 158 的标识是不透明字符串。旧内核的正整数只在旧引擎中有效。 |
| 老版本 Windows 或旧插件 | 保留旧解决方案进行维护。现代工程面向 Windows 10 及以上，使用沙箱多进程和现代 Chromium，Flash/PPAPI 依赖需要更换。 |

应用的 `app.rc` 编入客户 DLL。`wWinMain` 接收该 DLL 的实例句柄，`GlobalManager::OpenResZip` 和 `Window::SetIcon` 从同一模块加载嵌入资源。自定义资源也可用 `GlobalManager::GetResourceModule()` 查找。磁盘皮肤随现代示例部署。旧引擎的 `nim_libcef.dll`、旧导入库和现代 `libcef.dll` 分属各自的构建目录。升级 SDK 时应一起更新下载脚本中的版本与哈希、CMake 版本检查，并重新运行两个架构的 CTest。[本地桥接页面](../tests/cef_smoke/smoke.html) · [皮肤与控件](../.agents/skills/nim-duilib-ui/references/skin-controls.md)

## 本次验证

在 Windows 11、MSVC v145 和 Windows SDK 10.0.26100.0 上构建了 Win32 与 x64 的 Debug 和 Release。每个现代配置都有原生 HWND 和离屏两种模式，各自覆盖常规关闭与创建中关闭。常规用例验证 HTTP 基址的连续内容替换、虚拟 file 文档加载相对 PNG、URL 片段切换、双向 JavaScript 调用和错误返回、离屏像素或原生窗口，以及嵌入 ZIP。另一个独立 CMake 工程用 `add_subdirectory` 接入后也成功启动并退出。[可重复的 CTest 场景](../tests/cef_smoke/main.cpp)

旧引擎 Win32 Release 浏览器示例在启用 DevTools 时做了 78 次快速关窗验证，全部正常退出。可手工复测两种顺序。一是在主窗首次响应时立即关闭，二是先关闭 DevTools，再关闭主窗。实际构建和运行使用现代 Windows，XP 与原始 v120_xp 工具链未做实机验证。
