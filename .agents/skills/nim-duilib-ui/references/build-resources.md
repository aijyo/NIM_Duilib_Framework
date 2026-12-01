# 构建与资源

## 从仓库启动 basic

在安装了相应 C++ 工具集与 Windows SDK 的 Visual Studio Developer PowerShell 中，以仓库根目录执行。`basic.vcxproj` 引用 `base` 和 `duilib`，示例工程使用 Unicode，Debug 使用 `/MTd`，Release 使用 `/MT`。窗口所需框架头文件已由 `stdafx.h` 引入。[工程文件](../../../../examples/basic/basic.vcxproj) · [预编译头](../../../../examples/basic/stdafx.h)

```powershell
MSBuild .\examples\basic\basic.vcxproj /m /p:Configuration=Debug /p:Platform=x64
.\bin\basic64_d.exe
```

`basic.vcxproj` 声明了 `v120_xp` 和 SDK `10.0.17763.0`。本机另已用以下命令成功构建 `basic` 的 x64 Debug 配置。命令行参数把工具集和 SDK 同步传给项目引用，适用于装有这两个具体版本的开发环境。

```powershell
MSBuild .\examples\basic\basic.vcxproj /m /p:Configuration=Debug /p:Platform=x64 /p:PlatformToolset=v145 /p:WindowsTargetPlatformVersion=10.0.26100.0
```

IDE 可打开 `examples/examples.sln`，设置 `basic` 为启动项目。按默认目标名，Win32 Debug 输出 `bin/basic_d.exe`，x64 Debug 输出 `bin/basic64_d.exe`。用到菜单、消息框或 CEF 时，再按相应示例引入 `ui_components` 和所需运行文件。[解决方案](../../../../examples/examples.sln) · [菜单和消息框用例](../../../../examples/controls/controls_form.cpp) · [CEF 启动流程](../../../../examples/cef/main.cpp)

### 链接到自己的应用

在应用工程中按使用的功能加入项目引用，可让 MSBuild 选择同平台、同配置的产物。若手工链接，Win32 在 `libs/`，x64 在 `libs/x64/`。`base`、`duilib` 和 `ui_components` 都由本仓库源码构建。Debug 对应 `base_d.lib`、`duilib_d.lib`、`ui_components_d.lib` 和静态调试 CRT（`/MTd`）。Release 对应 `base.lib`、`duilib.lib`、`ui_components.lib` 和静态发布 CRT（`/MT`）。[基础库配置](../../../../base/base.vcxproj) · [UI 库配置](../../../../duilib/duilib.vcxproj) · [组件库输出](../../../../ui_components/ui_components.vcxproj)

选择现代 CEF 的工具链、运行目录和验收命令时，先按对应的浏览器构建说明操作。[CEF 构建与运行](../../../../docs/CEF.md)

历史工程配置中的 `nim_libcef_d.lib` 和 `nim_libcef.lib` 是仓库按架构附带的导入库，运行时 DLL 与资源在 `bin/cef/` 或 `bin/cef_x64/`。组件工程还会从源码编译 `libcef_dll_wrapper_d.lib` 或 `libcef_dll_wrapper.lib`。浏览器应用另需在初始化前安排 DLL 搜索路径，`cef` 示例配置了 `nim_libcef.dll` 延迟加载。[封装库工程](../../../../third_party/cef_wrapper/libcef_dll_wrapper.vcxproj) · [示例链接配置](../../../../examples/cef/cef.vcxproj) · [运行时初始化](../../../../examples/cef/main.cpp)

## 窗口如何找到文件

以 `BasicForm` 为例，注册 UI 线程后在 `MainThread::Init` 中初始化全局资源，随后 `Create`、`CenterWindow`、`ShowWindow`。`Startup` 的第一个实参和主题、语言子目录直接拼接，因此根目录实参要带末尾的路径分隔符。第三个实参控制框架的 DPI 自适应，`basic` 传 `false`。主题和语言的默认值是 `themes\default` 与 `lang\zh_CN`。[程序入口](../../../../examples/basic/main.cpp) · [路径和 DPI 设置](../../../../duilib/Core/GlobalManager.cpp) · [默认参数](../../../../duilib/Core/GlobalManager.h)

| 资源 | 在 basic 的磁盘模式中如何定位 |
| --- | --- |
| 全局颜色、字体、样式 | `bin/resources/themes/default/global.xml` |
| 窗口 XML | 主题根 + `GetSkinFolder()` + `GetSkinFile()`，这里得到 `bin/resources/themes/default/basic/basic.xml` |
| 控件的相对图片路径 | 主题根 + **所属窗口的皮肤目录** + 图片名。`../public/button/...` 从 `basic` 目录到共享图片目录。可复用子模板里的图片也按所属窗口解析 |
| 本地化文案 | `bin/resources/lang/zh_CN/gdstrings.ini`，条目用 `ID = 文案`，在 Label 上以 `textid="ID"` 引用。已有非空 `text` 时 Label 优先显示该文字 |

对应实现和资源示例可从这里核对。[原始皮肤](../../../../bin/resources/themes/default/basic/basic.xml) · [全局样式](../../../../bin/resources/themes/default/global.xml) · [图片解析](../../../../duilib/Core/Control.cpp) · [语言表](../../../../bin/resources/lang/zh_CN/gdstrings.ini) · [Label 取值](../../../../duilib/Control/Label.h)

## 改动怎样进入发布版

`basic` 的 Debug 从 EXE 旁的 `resources\` 读取散文件。Release 先用 `OpenResZip(MAKEINTRESOURCE(IDR_THEME), L"THEME", "")` 打开内嵌 ZIP，再用 `Startup(L"resources\\", ...)` 按包内路径读取。该工程的 `.rc` 指向 `bin/resources.zip`。皮肤变更需要同步进 ZIP，保留顶层 `resources/` 及其下 `themes/default/...`、`lang/...` 路径，重新编译并链接资源后再运行 Release。在其他示例或宿主项目中，以其启动代码选取文件源。[资源声明](../../../../examples/basic/basic.rc) · [启动分支](../../../../examples/basic/main.cpp)

仓库随 `basic` 交付的 `resources.zip` 含基础窗口、全局样式、共享资源和语言表。其他示例可有自己的磁盘皮肤，向某个应用的 Release 资源包新增页面时应显式纳入对应条目。发布前可用 `py -3 -m zipfile -l bin/resources.zip` 核对包内路径，并在磁盘主题上运行 `py -3 tools/validate_skin.py --strict`。[主题校验](skin-controls.md)

## 从症状找入口

| 症状 | 优先核对 |
| --- | --- |
| MSBuild 报工具集或 SDK 无法找到 | 对照应用和依赖的 `.vcxproj`，在 VS 开发者终端确认已安装版本，选择对应工具集和 SDK 后重试 |
| 启动提示 `Failed to load xml file` | 求出实际主题根、窗口子目录和文件名，核对 Debug 磁盘或 Release 包内路径与 UTF-8 编码。调试解析失败可在 `WindowBuilder` 查看 `GetLastErrorMessage`、`GetLastErrorLocation` |
| 只有部分控件空白或样式失效 | 核对实际加载的 `global.xml`、`class` 的顺序与名称、颜色和字体 ID 以及相对图片路径。缩小为单个带固定宽高的控件进一步检查 |
| 修改只在一种配置生效 | 对照目标 EXE 与 Debug/Release 的资源来源。重复使用 `CreateBoxWithCache`、`FillBoxWithCache` 的模板可重启进程验证最新 XML |

[资源解析器](../../../../duilib/Core/Markup.cpp) · [窗口建立流程](../../../../duilib/Utils/WinImplBase.cpp) · [模板缓存](../../../../duilib/Core/GlobalManager.cpp)
