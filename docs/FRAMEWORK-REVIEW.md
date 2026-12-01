# 框架审查与回归验证

本次从示例解决方案出发，检查了静态库编译与链接、窗口和控件名称表、XML 装载、常用容器的交互和数字框键盘粘贴。后续用 AI 编写界面，可以从项目技能进入相应的源码、皮肤和可运行示例。[UI 技能与知识库](../.agents/skills/nim-duilib-ui/SKILL.md)

## 修复记录

| 用户可观察到的问题 | 修改与验证位置 |
| --- | --- |
| 组件库的 Debug 和 Release 产物会互相覆盖。多个项目使用消息循环头文件会报 LNK2005，新版 MSVC 编译模态窗口时找不到私有 STL 类型 | 为 Debug 组件库加上 `_d` 后缀，修正头文件显式特化的链接属性及模态线程的所有权处理。CEF wrapper 的产物路径改为相对工程目录。[组件工程](../ui_components/ui_components.vcxproj) · [消息循环](../base/framework/message_loop_proxy.h) · [模态线程](../ui_components/modal_wnd/async_modal_runner.cpp) |
| x64 浏览器示例的字符集和 Debug 运行库与依赖不一致。通过基类指针释放两个工厂时，派生类析构函数可能被跳过 | 浏览器工程统一使用 Unicode 和对应的静态 CRT，并显式包含区域设置头文件。渲染工厂与自定义消息循环工厂均支持通过基类销毁。[浏览器工程](../examples/multi_browser/multi_browser.vcxproj) · [渲染接口](../duilib/Render/IRender.h) · [线程接口](../base/thread/framework_thread.h) |
| 同一解析器多次加载皮肤或遇到紧凑自闭合标签时会生成错误的控件树。空文件加载失败后无法立即独占打开，UTF-16 大端数据无法原样重用 | 重置解析状态，修复自闭合标签、无根文档和 UTF-16 解码，文件句柄随作用域释放。[解析器](../duilib/Core/Markup.cpp) · [解析回归](../tests/core.cpp) |
| 动态控件改名后仍按旧名称查找。延迟销毁旧控件或关闭旧窗口时，会误删同名替代项 | 同步更新已注册控件的名称，注销时校验实例，覆盖跨窗口迁移和同名窗口替换。[控件命名](../duilib/Core/Placeholder.cpp) · [窗口名称表](../duilib/Core/Window.cpp) · [组件窗口管理](../ui_components/windows_manager/windows_manager.cpp) |
| 在选中页前插入新页、切页动画中删除页面，可能使错误的页面接收输入。虚拟列表在缓存行少于视口时重排越界，混合高度网格的下一行可能与上一行重叠 | 按实际页对象处理可见性和输入状态，限制虚拟行的绑定范围，逐格测量行高。虚拟网格示例同步修复首条记录改名、非法删除和数据源生命周期。[控件回归](../tests/controls.cpp) · [示例数据源](../examples/virtualbox/provider.cpp) |
| 数字框粘贴会改写系统剪贴板，部分选区替换会产生重复小数点或负号 | 依据选区之外保留的文本过滤粘贴内容，替换选区并保留撤销能力。覆盖 NumberEdit、数字模式 RichEdit、只读输入和普通文本框。[数字框](../duilib/Control/NumberEdit.cpp) · [粘贴处理](../duilib/Control/RichEdit.cpp) |

升级源码后请一并重编应用和静态库，确保头文件中的类布局、虚函数表、目标架构和运行库与链接的产物一致。手工链接 Debug 组件库的项目请使用 `ui_components_d.lib`。各个库的来源和路径列在[构建与资源](../.agents/skills/nim-duilib-ui/references/build-resources.md)。

## 复核命令

以下命令在仓库根目录的 Visual Studio Developer PowerShell 运行。本次使用 MSVC v145 和 Windows SDK 10.0.26100.0。工程保留原有 v120_xp 默认设置。

```powershell
$props = '/p:Platform=x64', '/p:Configuration=Debug', '/p:PlatformToolset=v145', '/p:WindowsTargetPlatformVersion=10.0.26100.0'
MSBuild .\examples\examples.sln /m @props
MSBuild .\tests\regressions.vcxproj /m @props
$skins = (Get-ChildItem .\bin\resources -Recurse -Filter *.xml).FullName
& .\tmp\x64\regressions\Debug\regressions.exe @skins
```

将命令中的 x64、Debug 和输出路径对应改为 Win32 或 Release，可验证其他组合。示例解决方案中 virtualbox 只配置了 Win32。CEF 和 multi_browser 的验收范围是编译链接。运行时冒烟覆盖 basic、layouts、controls、richlist 和 Win32 virtualbox 的 18 个可执行文件，逐一检查主窗口创建、消息响应及关闭退出。本次验证使用现代 Windows，范围限于上述框架与示例路径。

四种配置的回归程序均通过，每种配置都解析了仓库中全部 18 份 XML。另在 x64 Debug 的真实窗口中用内存剪贴板替身分派 Ctrl+V 和 Shift+Insert，检查了小数点、负号、选区、长度限制、只读和撤销。普通文本框仍将快捷键交给原生 RichEdit 处理。

知识库中的昵称预览示例经过编译和交互验证。独立验收还按技能在 `basic` 中加入一个设置项，验证了主题皮肤加载、勾选、点击应用、状态文字更新和窗口关闭。
