# 用 Duilib 接替 WPF 页面

在应用的 `GlobalManager::Startup` 注册 `nim_comp::CreateAdvancedControl`。已有工厂可转调它，未命中时继续分派宿主标签。布局、命令和数据可分别迁移，在窗口的 `InitWindow()` 中把稳定的 XML 名称连接到现有业务接口。[注册示例](../examples/controls/main.cpp) · [公共工厂](../ui_components/advanced_controls.cpp)

在自己的资源目录验证时，执行 `py -3 tools/validate_skin.py --theme 主题目录 --advanced --strict 窗口.xml`。只有注册了公共扩展工厂的宿主才传 `--advanced`。

## 选择控件

| WPF 页面用法 | Duilib 控件与接入方式 |
| --- | --- |
| Grid / StackPanel / WrapPanel | `FormGrid` 和 `GridCell` 支持固定、auto、星号尺寸和跨格。横纵排列用 `HBox`/`VBox`。长短不同的按钮或标签用 `WrapPanel`，自动按视口换行，`childmargin` 同时控制行列间距。固定列数的等宽卡片可用 `TileBox`。 |
| TextBlock 内的 Run、超链接 | `RichTextBlock` 可包含多个 `RichTextRun`。用 `text`、`bold`、`color`、`highlight`、`link` 设置片段，`SetLinkCallback` 接收链接键，由宿主执行相应操作。支持文本选择和复制。Tab 聚焦整段，左右键选择链接，Enter 或空格激活。 |
| 可空布尔值、部分选中 | 普通 `CheckBox` 可设 `tristate="true"` 和 `checkstate="indeterminate"`。读取三态用 `GetCheckState()`。旧代码的 `IsSelected()` 用于判断已选，普通二态和互斥 `Option` 沿用原交互。 |
| 表单错误、属性编辑 | 单字段用 `ValidationField`，调用 `ValidateAll(form)` 校验并定位错误。在自定义组合控件上提供 `SetValueReader`、`SetFocusAction`。属性页用 `PropertyGrid` 和稳定的 `PropertyItem.key`，通过 `SetValidator`、`AttachChange` 接业务端。 |
| DataGrid、层级树表 | 平面数据用 `DataGrid`，用虚拟读取器、列编辑器、校验回调和操作列绑定数据。层级多列用 `TreeGrid::SetNodes`，每节点包含唯一键、父键、单元格和初始展开状态。空父键表示根，错误父键、重复键和环会拒绝整批。排序限于同级，选中项按键保留。 |
| 持续更新的只读日志 | UI 线程用 `LogView::AppendBatch` 批量送入级别和文字。用 `headertext` 命名表头，设置 `capacity` 控制保留条数，`SetFilter` 设置最低级别和文字。启用尾随时，上翻暂停，滚回底部恢复。支持选中行、选行内文字、复制全部和清空。日志文件和跨线程队列由宿主维护。 |
| ToolBar、TabControl、GridSplitter | `CommandBar` 可把次要命令收入“更多”。`TabView reorderable="true"` 允许用标题拖动页签，保留当前页。`SplitView persistkey="work.sidebar"` 在完成拖动时将逻辑像素位置按进程文件名和键写入 HKCU，再次打开时按两侧最小尺寸约束恢复。 |

## XML 和宿主接线

以下片段可以作为一个窗口视觉根。应用在字段容器上调用 `ValidateAll`，在 `RichTextBlock` 上注册链接回调，在 UI 线程更新日志。运行 Controls，在“复杂控件 → 诊断”中可操作树表、链接和日志。[完整皮肤](../bin/resources/themes/default/controls/advanced.xml) · [C++ 事件与数据](../examples/controls/advanced_form.cpp)

```xml
<VBox>
  <ValidationField label="生效日期" required="true">
    <DatePicker name="effective_date"/>
  </ValidationField>
  <WrapPanel childmargin="8">
    <CheckBox name="select_all" text="全选" width="72" height="28"
              tristate="true" checkstate="indeterminate"/>
    <Button name="apply" text="应用设置" width="90" height="28"/>
  </WrapPanel>
  <RichTextBlock name="details" height="auto">
    <RichTextRun text="诊断日志  " bold="true"/>
    <RichTextRun text="定位首条错误" link="first_error"/>
  </RichTextBlock>
  <LogView name="log" capacity="5000" followtail="true"/>
</VBox>
```

`PropertyItem.type` 除文本、布尔、数字、枚举和颜色外，支持 `file`（别名 `path`）、`folder`、`date`、`time`、`datetime`、`daterange` 和 `hotkey`。日期为 `YYYY-MM-DD`，区间为 `开始日期/结束日期`，设置时间或快捷键时从 `GetValue` 取规范化后的值。设置 `defaultvalue` 后可调用 `ResetValue(key)` 还原。[表单回归用例](../tests/migration_forms.cpp)

`CommandBar` 使用命名直接子按钮。用 `overflowbutton` 指定显示菜单的按钮，用 `secondarycommands="copy,export"` 指定可折叠项，后面的项优先进入菜单。溢出菜单读取原按钮的启用、选中和文本状态，宿主快捷键用 `InvokeCommand(name)` 走相同的激活动作。[资料清单工具栏](../bin/resources/themes/default/controls/presets.xml)

## 迁移后如何验证

- 先迁移只读列表或日志。对相同输入核对可见顺序、选中复制、筛选、清空后追加，以及翻阅历史时的视口位置。
- 迁移设置页时，在宿主保存草稿、稳定键和提交时机。将 WPF 的双向绑定拆成初始化赋值、用户更改、校验和模型回写。切换页、关闭弹窗或销毁窗口后解除订阅。在异步回调进入 UI 线程前后校验窗口生命周期。
- 给表格分配有限视口，分别测试大量数据、冻结或重排列、键盘选择、失焦提交。复合模板列、文件拖入和富内容提示的候选范围见[控件清单](CONTROL-BACKLOG.md)。
- 以最小窗口尺寸和实际部署 DPI 操作一次。检查长文案和换行、窄栏命令、Tab 焦点、恢复分栏后两侧最小尺寸，以及切换主题后的文字可读性。
