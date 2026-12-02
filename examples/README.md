# Samples

该目录下包含了一些示例程序，你可以参考这些示例程序来完善你的应用程序。

 - `basic` 一个基础的窗口示例程序，带有最小化、最大化、还原和关闭按钮
 - `cef` 演示如何在 duilib 中使用 CEF 控件，包含 C++ 与 JavaScript 交互
 - `flash` 可打开本地 SWF 课件。右上角可开关声音，点击示例的顶点可听到提示音。播放/暂停按钮默认在右下角，可在示例皮肤的 `flashvars` 中修改位置、缩放和配色。[示例皮肤](../bin/resources/themes/default/flash/flash.xml) · [构建与运行](../docs/FLASH.md) · [课件生成源码](flash/make_lesson.py)
 - `controls` 是控件总演示。“树·微调·编辑”提供三态树、数值微调和可分页的任务表格，展开“新增”箭头可使用三步任务向导。“筛选与属性”展示课程组合筛选和可实时编辑的属性面板。“表单与反馈”展示校验字段、路径选择、空结果面板、页内通知和命令工具栏。“Flash 课件”可打开本地 SWF，“复杂控件”展示表格、分栏、搜索下拉、日期、页签和表单网格。[筛选与属性示例](../bin/resources/themes/default/controls/catalog.xml) · [表单与反馈](../docs/CONTROL-PRESETS.md) · [Flash 构建说明](../docs/FLASH.md) · [复杂控件](../ui_components/advanced_controls.md)
 - `layouts` 包含一个登录窗口和一个模拟微信 PC 聊天布局的窗口示例
 - `multi_browser` 基于 CEF 的自定义多标签可拖曳浏览器示例
 - `richlist` 演示了一个列表控件中插入自定义列表项的用法
 - `virtualbox` 演示了多列虚拟列表的使用
 - `stock_chart` 演示分时、日 K 和年 K，支持 CPU、Direct2D、底部范围选择和鼠标锚点缩放。[运行与压测](stock_chart/README.md)

## Demos

以下项目界面均基于 NIM Duilib 开发，想看看更成熟的方案，请参考这些项目

 - [NetEase IM Demo](https://github.com/netease-im/NIM_PC_Demo)
 - [NetEase Interact Live Demo](https://yx-web-nosdn.netease.im/package/1542889389/NIM_InteractLive_PC_Demo_v2.9.0.zip?download=NIM_InteractLive_PC_Demo_v2.9.0.zip)
 - [NetEase Education Demo](https://yx-web-nosdn.netease.im/package/1537445692/NIM_Education_PC_Demo_v2.3.0.zip?download=NIM_Education_PC_Demo_v2.3.0.zip)
