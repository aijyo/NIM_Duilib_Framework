# NIM Duilib

NIM Duilib 包含了一整套桌面软件的开发部件，与其说这是一个界面库，不如说它是一个开发框架。从原有 Duilib 基础上拓展了一些新的能力，并整合了 Google base 基础类库（线程、内存、闭包等）。您完全可以直接使用这个框架来开发任何你想要的桌面应用。

![GitHub](https://img.shields.io/badge/license-MIT-green.svg)
[![Build status](https://ci.appveyor.com/api/projects/status/u29yl0j7pasopm3h?svg=true)](https://ci.appveyor.com/project/nmgwddj/nim-duilib-framework) [![Join the chat at https://gitter.im/NIM_Duilib_Framework/community](https://badges.gitter.im/NIM_Duilib_Framework/community.svg)](https://gitter.im/NIM_Duilib_Framework/community?utm_source=badge&utm_medium=badge&utm_campaign=pr-badge&utm_content=badge)

[English](README_en-US.md)

## 特色

 - Controls 演示默认使用浅色蓝和简体中文。右上角可独立切换深色石墨和 English，左侧“动画”和“异形控件”提供可操作的示例。
 - 多国语言和通用样式支持
 - 表单校验、路径选择、空结果面板、页内通知和命令工具栏可直接写进 XML。在 Controls 总演示中点击“表单与反馈”可体验五种预设。[用法与样式](docs/CONTROL-PRESETS.md)
 - DPI 缩放支持
 - GIF 动画支持
 - UI 动画可用 XML 为一组控件配置淡入、滑入和组合过渡，也可在 C++ 中按帧更新业务属性。打开 Controls 左侧功能列表的“动画”即可预览。[动画接入](ui_components/advanced_controls.md#ui-动画)
 - CEF 浏览器控件支持旧版 2623 工程和现代 CEF 158 的沙箱多进程模式。[构建与迁移](docs/CEF.md)
 - 可选的 `FlashPlayer` 控件可以在窗口中离线播放本地 SWF。打开 Controls 总演示，选择左侧的“Flash 课件”即可体验。[运行与接入](docs/FLASH.md)
 - 触控设备支持（Surface、Wacom）
 - 抽象渲染接口（为其他渲染引擎提供支持）

## 预览

![preview](docs/PREVIEW.gif)

## 开始

克隆项目到你的磁盘中

```bash
git clone https://github.com/netease-im/NIM_Duilib_Framework
```

进入 `NIM_Duilib_Framework/examples` 目录，使用 Visual Studio 2013 Update 5 以上版本 IDE 打开 `examples.sln`，按下 F7 即可编译所有示例程序

## 文档

 - [快速上手](docs/GETTING-STARTED.md)
 - [Stock SDK 股票行情子项目](stock/README.md)
 - [中文文档](docs/SUMMARY.md)
 - [AI 构建 UI 的项目技能与知识库](.agents/skills/nim-duilib-ui/SKILL.md)
 - [框架审查与回归验证](docs/FRAMEWORK-REVIEW.md)
 - [WPF 页面与 Duilib 控件对照](docs/WPF-UI.md)
 - [五线谱与简谱基础控件、简线合一多声部制谱 Demo](docs/music-score.md)
 - [通用控件与复杂控件的补充建议](docs/CONTROL-BACKLOG.md)

## 目录

├─`base` 基础类库  
├─`bin` 各个示例程序输出目录，包含预设的皮肤和语言文件以及 CEF 依赖  
├─`docs` duilib 接口的说明文档  
├─`duilib` duilib 核心代码，依赖 base 但不依赖 shared  
├─`libs` 静态库编译后的输出目录，包含预设的一些 CEF 组件静态库  
├─`examples` 各类示例程序源代码  
├─`third_party` 第三方库，目前仅有 cef_control 有依赖  
├─`ui_components` 基于 duilib 封装的常用组件库如 `msgbox`、`toast`、`cef_control` 等  

## 交流

 - 遇到问题：欢迎查看我们整理过的[中文文档](docs/SUMMARY.md)参考[示例程序](examples/README.md)来帮助你解决疑惑
 - 提交缺陷：在确保使用最新版本依然存在问题时请尽量以简洁的语言描述清楚复现该问题的步骤并提交 issue
 - 功能建议：如果你有什么好的想法或者提案，欢迎提交 issue 与我们交流

#推荐好友使用云信，即享1500元京东卡奖励# 点击参与https://yunxin.163.com/promotion/recommend?channel=github
[![main]( https://yx-web-nosdn.netease.im/quickhtml%2Fassets%2Fyunxin%2Fdefault%2F2022%2Fgithub%2F233.png)](https://yunxin.163.com/promotion/recommend?channel=github)
