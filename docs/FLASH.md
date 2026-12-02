# 播放本地 SWF 课件

上游 FlashDemo 通过 ActiveX 调用 `IShockwaveFlash`。本库使用 WebView2 和本地 Ruffle 运行时，应用可独立分发播放器。[上游 FlashDemo 实现](https://github.com/duilib/duilib/blob/85658d47036445626f5a24d5287f348fff871604/FlashDemo/App.cpp#L27)

`FlashPlayer` 把 Ruffle 嵌入 Duilib 窗口。它可以加载本地 `.swf`，处理鼠标、键盘、时间轴和 Ruffle 支持的 ActionScript。课程引用的图片、音频、XML 和子 SWF 应保留在入口文件所在目录及其子目录中，维持原有相对路径。控件通过本地虚拟 HTTPS 地址读取文件，播放时使用磁盘上的运行时。[公共接口](../ui_components/flash_player/flash_player.h) · [Ruffle 兼容性](https://ruffle.rs/compatibility)

## 运行示例

启动控件总演示 `bin/controls64_d.exe`，点击标题栏里的 **Flash 课件**。课件在总演示进程中打开，关闭后可以继续体验其他控件。这个入口使用普通顶层窗口承载 WebView2，与主窗口的分层阴影兼容。[主窗口皮肤](../bin/resources/themes/default/controls/controls.xml) · [共享课件窗口](../examples/flash/lesson_window.cpp)

1. 在 Windows 10 或 11 上安装 Microsoft Edge WebView2 Evergreen 运行时，执行 `py -3 tools/fetch_ruffle.py`，将 Ruffle 部署到 `bin/ruffle/`。[运行时与离线分发](RUFFLE-RUNTIME.md)
2. 准备 Visual Studio 2022 C++ 工具集和 Windows SDK。Flash 库使用 NuGet 的 `Microsoft.Web.WebView2` 版本 `1.0.3179.45`。使用本机 NuGet 全局缓存，或用下方命令将 SDK 还原到示例解决方案的 `packages` 目录。[官方 SDK](https://www.nuget.org/packages/Microsoft.Web.WebView2/1.0.3179.45)
3. 在仓库根目录用下面的命令构建控件总演示和同架构的依赖。历史 XP 工具集保留基础控件演示，含 Flash 的版本使用现代工具集。其他 WebView2 SDK 路径可用 MSBuild 参数 `/p:WebView2SdkDir=解包目录` 指定。旧工程中的 GBK 源文件需要编译器使用代码页 936。

```powershell
nuget install ui_components/flash_player/packages.config -OutputDirectory examples/packages
MSBuild examples/controls/controls.vcxproj /m /p:Configuration=Debug /p:Platform=x64 /p:PlatformToolset=v143 /p:WindowsTargetPlatformVersion=10.0.26100.0
& .\bin\controls64_d.exe
```

打开课件后橙点沿三角形移动。右下角显示暂停图标，点一下会停住橙点并切换成播放图标，再点一下从原处继续。点任一顶点也会暂停并把橙点定位到该顶点。点击“打开 SWF…”可切换为自己的课件。也可以用同样的 MSBuild 参数构建独立工程 `examples/flash/flash.vcxproj`，直接运行 `bin/flash64_d.exe`。[独立示例工程](../examples/flash/flash.vcxproj) · [示例课件生成器](../examples/flash/make_lesson.py)

示例的声音开关常驻舞台右上角。课件从静音开始，每次点击开关都会切换声音，保留当前的播放或暂停状态。

## 接入现有应用

应用项目引用 `flash_player.vcxproj`、`duilib` 和 `base`。可选播放器是独立静态库，WebView2 Loader 已并入其中。界面线程调用 `OleInitialize`，按常规方式运行窗口消息循环。创建承载播放器的窗口时传入 `isLayeredWindow = false`，窗口 XML 使用 `shadowattached="false"`。播放器使用原生子窗口，布局为它预留独立区域。[完整窗口入口](../examples/flash/main.cpp)

```cpp
#include "ui_components/flash_player/flash_player.h"

ui::GlobalManager::Startup(resourceRoot, nim_comp::FlashPlayer::CreateControl, false);
```

已有自定义工厂时，在工厂里调用 `FlashPlayer::CreateControl(name)`，匹配时返回控件，其他标签继续交给现有工厂。XML 的 `src` 支持绝对路径，也支持相对**应用 EXE 所在目录**的路径。

```xml
<FlashPlayer name="lesson" src="resources/themes/default/flash/lesson.swf"/>
```

也可以在控件创建后调用 `LoadFile(path)`。返回值表示加载请求是否被接受。通过 `GetPlaybackState()` 查询 `Empty`、`Loading`、`Ready`、`Error`，通过 `GetError()` 获取错误文字。再次调用 `LoadFile` 可替换课件。`Pause()` 和 `Resume()` 用于宿主控制整部影片的播放。

## 配置交互按钮

声音开关由播放器绘制，以下皮肤属性对所有课件生效。尺寸单位为 CSS 像素。

| XML 属性 | 可选值 | 默认值 |
| --- | --- | --- |
| `soundbuttonposition` | `top-right`、`top-left`、`bottom-right`、`bottom-left`、`center` | `top-right` |
| `soundbuttonstyle` | `icon` 显示状态图标，`text` 显示可执行动作 | `icon` |
| `soundbuttonsize`、`soundbuttonmargin`、`soundbuttonradius` | 尺寸 20–128、距边缘 0–256、圆角 0–128 | 36、12、18 |
| `soundbuttonbackground`、`soundbuttonforeground` | `#RGB` 或 `#RRGGBB` | `#203b36`、`#ffffff` |

例如，把开关放到左下角，用蓝色背景和文字标签显示。播放中也可从 C++ 复制 `GetSoundButtonOptions()` 的返回值，修改所需字段后交给 `SetSoundButtonOptions(options)`。非法配置返回 `false`，保留此前外观。布局更新会保留声音状态。

```xml
<FlashPlayer name="player" soundbuttonposition="bottom-left" soundbuttonstyle="text"
             soundbuttonsize="40" soundbuttonmargin="16" soundbuttonradius="8"
             soundbuttonbackground="#245580" soundbuttonforeground="#fff"/>
```

示例课件的播放键绘制在 SWF 内部。它读取 `flashvars` 中的 `transportX`、`transportY`（600 × 300 舞台上的中心坐标）、`transportScale`（百分比）、`transportColor`（底色）及 `transportIconColor`（图标色）。例如，在皮肤的 `FlashPlayer` 标签中加入下面的属性，然后重新打开示例窗口，即可使用左侧的大号蓝色播放键。无需重新生成课件。

```xml
flashvars="transportX=60&amp;transportY=240&amp;transportScale=125&amp;transportColor=0x245580&amp;transportIconColor=0xffffff"
```

对其他 SWF，可用 `flashvars` 或在 `LoadFile` 前调用 `SetFlashVars` 传入该课件作者定义的参数。已有 SWF 自己绘制的按钮，其位置和样式由该文件的代码决定。[示例皮肤](../bin/resources/themes/default/flash/flash.xml) · [示例课件源码](../examples/flash/make_lesson.py)

## 课程兼容范围

支持范围由 SWF 实际使用的 ActionScript、音视频编码及 Flash API 决定。独立 SWF 和引用本地素材的课程可以直接尝试。依赖 LMS/SCORM 成绩上报、网页 JavaScript 回调、远程服务或 DRM 的部分需要针对课程评估。本控件使用本地播放模式，关闭外部导航、脚本桥接和远程课程请求。FLA 是创作工程文件，课程导出为 SWF 后使用。[Ruffle 官方兼容说明](https://ruffle.rs/compatibility)
