# 表单与反馈预设

打开 Controls 主窗口，选择左侧功能列表中的“表单与反馈”。在资料清单中可以添加文件或文件夹，尝试提交空字段，按名称或路径筛选，选中一行后将它移出清单。修改示例皮肤并重启 Controls，即可检查新样式。[示例皮肤](../bin/resources/themes/default/controls/presets.xml) · [交互代码](../examples/controls/presets_form.cpp)

## 在自己的窗口使用

链接 `ui_components`，在 UI 线程初始化资源时传入 `nim_comp::CreateAdvancedControl`。已有自定义工厂的应用可以在工厂中调用它并返回命中的控件。Controls 已经注册了这个工厂。[工厂注册示例](../ui_components/advanced_controls.md)

以下片段放在窗口布局中。路径和校验字段可以单独使用，也可以嵌套。外层标签接受常规布局和外观属性。内部按钮、文字和编辑器可通过各自的类属性引用窗口或主题中定义的 `Class`。在使用普通 `class` 的节点上，将它写为第一个属性，后续属性可覆盖该类的设置。

```xml
<ValidationField name="source_field" label="源文件" required="true"
                 help="可直接输入路径，也可以浏览。"
                 requiredmessage="请选择源文件">
  <PathPicker name="source" mode="open" filter="课件|*.swf|所有文件|*.*"
              title="选择源文件" browsebuttontext="浏览…"/>
</ValidationField>

<EmptyState name="no_matches" kind="nomatch" visible="false"
            title="没有匹配的资料" description="试试其他关键词。"
            actiontext="清除筛选"/>
<InfoBar name="notice" severity="warning" text="源文件已移动。"
         actiontext="重试" closable="true"/>
<CommandBar>
  <Button class="preset_command" name="add" text="添加"/>
  <Control class="preset_command_separator"/>
  <Button class="preset_command" name="remove" text="移除" enabled="false"/>
  <Control class="preset_command_spacer"/>
  <Button class="preset_command_icon" name="refresh" text="↻" tooltiptext="刷新"/>
</CommandBar>
```

| 控件 | 可配置的部件与行为 |
| --- | --- |
| `ValidationField` | 用 `labelclass`、`helpclass`、`errorclass` 设置各行外观。嵌入一个输入控件。文本、日期、数值、范围、复选、搜索和多选等控件会自动取值，自定义控件可设置 `SetValueReader` 和 `SetFocusAction`。`SetValidator` 接受业务校验回调，返回空字符串表示通过，否则将返回值显示为错误。`ValidateAll(form)` 校验该容器中的可见、启用字段，并把焦点移到第一个出错的编辑器。 |
| `PathPicker` | `mode` 可选 `open`、`save`、`folder`。`filter` 以竖线分隔显示名和匹配模式，`defaultext="swf"` 设置默认扩展名。手输或选中路径后可通过 `AttachPathChange` 读取 `GetPath()`。取消选择会保留原值。 |
| `EmptyState` | `kind="empty"` 表示尚无数据，`kind="nomatch"` 表示筛选无结果。`titleclass`、`descriptionclass`、`actionclass` 控制各部件。数据变化时由宿主设置可见性，按钮通过 `AttachAction` 绑定添加、清除筛选等动作。 |
| `InfoBar` | `severity` 支持 `info`、`success`、`warning`、`error`。用 `infoclass`、`successclass`、`warningclass`、`errorclass` 配置各状态的背景等属性。徽标、正文、操作、关闭按钮分别支持 `badgeclass`、`textclass`、`actionclass`、`closeclass`。`AttachAction` 可绑定重试。`closable="true"` 允许关闭并折叠该行，再次提示时调用 `SetVisible(true)`。 |
| `CommandBar` | 子项按 XML 顺序排列。可直接放文字按钮、图标按钮、分隔线、弹性空位和其他控件。用 `childmargin` 调整间距，每个按钮使用原生的 `AttachClick`、`SetEnabled` 和状态样式。用 `overflowbutton` 指定“更多”按钮名，`secondarycommands` 以逗号按优先级排列可收纳的按钮，末项最先收起。宿主快捷键可调用 `InvokeCommand(name)`。 |

## 路径框的显示与样式

路径过长时，输入框在失焦后省略中段，优先显示文件名。悬停可查看完整路径，点击或通过 Tab 进入输入区即可编辑原文。`GetPath()` 和变更事件始终提供完整值。

路径框的 `class` 控制整体边框、底色和内边距，`focusbordercolor` 控制焦点边框颜色。`editclass` 控制编辑区，`buttonclass` 控制浏览按钮的尺寸、字体和各个交互状态。下例保留文件夹图标并隐藏按钮文字，适合宽度有限的侧栏。要使用纯文字按钮，设 `showbrowseicon="false"` 并填写 `browsebuttontext`。[示例完整样式](../bin/resources/themes/default/controls/presets.xml)

```xml
<!-- 在 Window 中声明样式 -->
<Class name="source_browse" width="34" height="30" valign="center" borderround="5,5"/>
<!-- 在布局中使用 -->
<PathPicker mode="folder" prompttext="选择文件夹"
            buttonclass="source_browse" showbrowseicon="true" browsebuttontext=""/>
```
