# 控件补充建议

本地已经有虚拟列表、可编辑虚拟表格、三态树、数值微调、搜索下拉、日期时间输入、分栏、页签和表单网格。[内建 XML 控件工厂](../duilib/Core/WindowBuilder.cpp#L442) · [扩展控件工厂](../ui_components/advanced_controls.cpp) · [扩展控件接口](../ui_components/advanced_controls.md)

## 已实现的五个预设

Controls 总演示标题栏的“表单与反馈”将五种预设放在同一个资料清单中。表单字段支持校验和定位错误，路径输入框支持打开文件、另存和选择目录。空结果面板区分空清单和无匹配，通知条提供四种严重程度，命令工具栏可以直接排列 XML 按钮。业务回调由宿主绑定。[XML 接入与样式](CONTROL-PRESETS.md) · [示例皮肤](../bin/resources/themes/default/controls/presets.xml)

## 已实现的通用交互控件

Controls 标题栏的“树·微调·编辑”演示窗口集成了三态勾选树、数值微调框和可编辑虚拟表格，样式均通过 XML 配置。[示例皮肤](../bin/resources/themes/default/controls/interactive.xml) · [交互代码](../examples/controls/interactive_form.cpp)

- **TreeView 勾选与半选**：支持 XML 嵌套 `<TreeNode>`、独立展开箭头与复选框区域、父子节点级联勾选与自动半选、Space/方向键操作以及颜色/图片/尺寸 XML 样式。[树实现](../duilib/Control/TreeView.cpp)
- **数值微调框 SpinBox**：复用 `NumberEdit`，支持范围、步长、精度、循环、前后缀、堆叠/两侧按钮布局、上下键/滚轮/长按加减以及子部件 XML `Class` 配置。[微调框实现](../ui_components/spin_box/spin_box.cpp)
- **可编辑 DataGrid**：保留虚拟行与状态胶囊，支持文本/数字/下拉行内编辑器、校验错误浮条、操作按钮列、Tab 切格以及完整的编辑器/错误/按钮 XML 样式。[表格实现](../ui_components/data_grid/data_grid.cpp)

## 筛选与属性

多选搜索框、日期区间、属性面板、自由搜索框、锚定浮层和折叠区块已进入 Controls 的“筛选与属性”。“树·微调·编辑”中的表格可新增、修改、删除和查询任务。[课程目录皮肤](../bin/resources/themes/default/controls/catalog.xml) · [接入说明](../ui_components/advanced_controls.md)

Controls 的“动画”提供独立的入场和退场预览。新控件可以直接用 `MotionBox` 包裹要移动或淡化的内容，也可以用 `MotionTimeline` 驱动自绘属性。[动画用法](../ui_components/advanced_controls.md#ui-动画)

## 分页、分裂按钮与分步向导

“树·微调·编辑”中的可编辑任务表格已接入 `Pager`。用 `SplitButton` 主按钮快速新增，展开箭头可选择分步新建或复制当前任务。`Wizard` 在最后一步确认后才写入表格，并定位到新记录所在页。[表格皮肤](../bin/resources/themes/default/controls/interactive.xml) · [向导皮肤](../bin/resources/themes/default/controls/task_wizard.xml) · [公共接口与样式](../ui_components/advanced_controls.md#分页与任务创建)

课程筛选已接入双端滑块和局部加载指示器。任务管理已接入窗内堆叠通知和贴边详情抽屉。[四个控件的配置与接口](../ui_components/advanced_controls.md#区间筛选加载状态与任务反馈)

## 建议新增的基础控件

| 优先级 | 候选 | 适用场景与首版交互 | 可复用的实现 |
| --- | --- | --- | --- |
| 中 | 面包屑 BreadcrumbBar | 在多级课程目录中显示当前位置，点击祖先直接返回。窄窗口将较早层级收入省略菜单，保留当前项。 | [TreeNode 层级](../duilib/Control/TreeView.h) · [Flyout](../ui_components/flyout/flyout.h) · [Windows 面包屑](https://learn.microsoft.com/en-us/windows/apps/develop/ui/controls/breadcrumbbar) |
| 中 | 轻量富文本标签 | 在 XML 中直接声明强调文字和链接，适合条款、帮助提示和搜索高亮。支持自动换行、按链接键通知宿主。现有 RichEdit 已提供可编程插入链接和富文本编辑。 | [Label](../duilib/Control/Label.h) · [RichEdit](../duilib/Control/RichEdit.h) · [上游 CTextUI](https://raw.githubusercontent.com/duilib/duilib/85658d47036445626f5a24d5287f348fff871604/DuiLib/Control/UIText.h) |

## 建议新增的高级控件

| 优先级 | 候选 | 适用场景与首版交互 | 可复用的实现 |
| --- | --- | --- | --- |
| 中 | 自适应导航 NavigationView | 在多页面桌面程序中以稳定键关联菜单和页面，支持分组、选中高亮。宽窗口常驻侧栏，窄窗口收成图标或展开浮层，切换宽度保留当前页。 | [现有侧栏布局](../bin/resources/themes/default/layouts/wechat.xml) · [TabBox](../duilib/Box/TabBox.h) · [Windows 导航视图](https://learn.microsoft.com/en-us/windows/apps/develop/ui/controls/navigationview) |
| 中 | 树形表格 TreeGrid | 同屏展示“项目 → 任务”的层级、工时和状态。首列支持展开，其余列显示数据；排序限于同级，折叠再展开保留节点选中状态。 | [TreeNode](../duilib/Control/TreeView.h) · [DataGrid 虚拟行与列](../ui_components/data_grid/data_grid.h) |
| 按场景 | 停靠面板 DockPanel | 多文档工作台可把页签移入另一个分组或拆成浮窗。支持保存和恢复布局，并在浮窗关闭后恢复焦点。 | [SplitView](../ui_components/split_view/split_view.h) · [TabView](../ui_components/tab_view/tab_view.h) |
| 按场景 | 媒体时间轴 | 课程回放可显示时间刻度、章节标记和拖动预览。接入前需要播放器提供时长、位置及跳转接口，目前 FlashPlayer 的公开接口提供装载、暂停和继续。 | [Slider](../duilib/Control/Slider.h) · [FlashPlayer 接口](../ui_components/flash_player/flash_player.h) |

上游的复杂控件还包括通用 ActiveX 宿主。本次课程播放需求已经有独立的 `FlashPlayer`。将来有嵌入其他 COM 文档或设备组件的具体场景时，再评估单独提供通用宿主。[上游 ActiveX 接口](https://github.com/duilib/duilib/blob/85658d47036445626f5a24d5287f348fff871604/DuiLib/Control/UIActiveX.h#L43) · [本地 FlashPlayer](FLASH.md)
