---
name: nim-duilib-ui
description: 使用 NIM_Duilib_Framework 的 Windows C++ 框架构建或修改程序 UI。适用于用这个分支的 XML 皮肤、WindowImplBase 窗口、控件事件、列表和主题资源完成界面与交互，以及排查对应的构建和资源加载问题。
---

# 用 NIM Duilib 构建 UI

先定位目标窗口类及其 `GetSkinFolder()`、`GetSkinFile()`。已有程序沿用其 `GlobalManager::Startup` 配置和资源分发方式。新程序可从 `examples/basic` 的 UI 线程、工程引用、窗口类和同名皮肤入手。知识库里的源码链接按本仓库布局解析。

| 要做的事 | 阅读入口 |
| --- | --- |
| 启动桌面程序、配置 MSBuild、定位主题和 Release 资源、诊断加载失败 | [构建与资源](references/build-resources.md) |
| 把 UI 需求映射成布局、属性、样式、普通或虚拟列表、自定义控件 | [皮肤与控件](references/skin-controls.md) |
| 迁移 WPF 页面、使用高级输入、表格、日志、分栏或页签 | [迁移选型、交互与验收](../../../docs/WPF-UI.md) · [扩展工厂和控件接口](../../../ui_components/advanced_controls.md) |
| 添加浏览器控件、选择 CEF 工具链、部署并验证浏览器运行时 | [CEF 构建和验收](../../../docs/CEF.md) |
| 绑定按钮和输入框、管理窗口和异步回调、验证一个最小交互窗口 | [窗口与事件实作](references/window-events.md) |

生成皮肤时，从相近的示例选出根容器、布局方向和需要在 C++ 访问的 `name`。先查本分支的 `WindowBuilder::CreateControlByClass` 和自定义工厂，再查对应类型及其基类的 `SetAttribute`。定义了 `class` 的节点将它放在首个属性，实例覆盖项写在后面。C++ 在 `InitWindow()` 按相同的名称和类型取控件并绑定业务事件。

皮肤写好后，从仓库根目录运行 `py -3 tools/validate_skin.py 皮肤路径`。注册了公共扩展工厂的宿主传 `--advanced`。自定义标签、宿主图片目录和严格检查的用法见[皮肤与控件](references/skin-controls.md)。再用目标配置编译并启动，确认窗口实际读取修改过的皮肤，操作一遍需求中的动作并观察控件状态，再关闭窗口。涉及资源打包时也用发布配置检查。记录实际验证的目标、平台和交互结果。

可直接提出任务，如“用 `$nim-duilib-ui` 给现有窗口增加昵称设置区，支持回车确认，沿用项目皮肤并验证点击结果”。
