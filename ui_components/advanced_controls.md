# 复杂控件接入

应用链接现有的 `ui_components`、`duilib` 和 `base` 工程后，将组件工厂传入原有的启动调用。保留应用现有的资源路径、DPI、主题和语言参数。

```cpp
#include "ui_components/advanced_controls.h"

ui::GlobalManager::Startup(resourcePath, nim_comp::CreateAdvancedControl, adaptDpi);
```

已有应用工厂时，可在工厂里先调用 `nim_comp::CreateAdvancedControl(name)`。命中标签就返回控件，返回空指针时继续分派应用自己的标签。[公共工厂](advanced_controls.cpp)

Controls 的“配置工作台”将停靠与等分布局、模板列、数据绑定、文件拖入及动态集合编辑器连成一页。各接口和迁移场景见[配置页对照](../docs/WPF-UI.md#复合配置页)。配合 Windows 辅助工具的接入见[辅助功能](../docs/WPF-ACCESSIBILITY.md)。

可变宽换行、富文本片段、层级表格、日志和工作区增强见 [WPF 页面与 Duilib 控件对照](../docs/WPF-UI.md)。在 Controls 的“复杂控件”中切换到“诊断”页，可以操作层级、追加日志和复制。

## 多声部总谱

`EnsembleScore` 将声部名称、五线谱或简谱、对齐的小节和分行编辑放在同一个控件中。用 `SetVoices` 装入各声部，`AttachValueChange` 订阅编辑结果。[接入示例](../docs/music-score.md#在其他窗口使用多声部总谱) · [公共接口](ensemble_score/ensemble_score.h)

## 课程资源库

在 Controls 主窗口点击「课程资源库」，可用 5,000 门示例课程测试下面五个控件。输入编号后选中建议可定位课程，输入分类并按 Enter 可筛选目录。清空输入框可恢复全部课程。[窗口 XML](../bin/resources/themes/default/controls/course_gallery.xml) · [卡片 XML](../bin/resources/themes/default/controls/course_card.xml) · [数据绑定](../examples/controls/course_gallery.cpp)

| 控件 | XML 配置 | 程序接口与操作 |
| --- | --- | --- |
| `Badge` | `value="120" max="99"` 显示 99+，`showzero="true"` 显示零，`dot="true" dotsize="8"` 显示圆点。颜色、字体、圆角与内边距可覆盖。 | `SetValue` 更新计数。可在 Box 中叠放到其他控件的角落。 |
| `FontIcon` | `codepoint="E8B7"` 或 `glyph="★"`。默认主题使用 Segoe MDL2 Assets，`font` 可指定主题中注册的其他字体。 | `SetCodePoint` 接受 Unicode 标量，`SetGlyph` 接受已有字形字符串。 |
| `TimePicker` | `value="09:30"`，用 `showseconds="true"` 显示秒。输入区、下拉按钮、列表项和确认按钮分别可配 `editclass`、`buttonclass`、`itemclass`、`confirmclass`。 | 手输时间或用 F4 打开选择面板，Esc 取消。用 `GetValue`、`SetValue` 和 `AttachValueChange` 读写与订阅。 |
| `AutoSuggestBox` | `minquerylength` 控制起始字数，`itemheight`、`maxvisible`、`itemclass` 和 `popupclass` 控制候选面板。 | 用 `SetQueryCallback` 接收查询，向 `SetSuggestions` 回传同一请求编号和候选项。异步结果回到 UI 线程提交。方向键和 Enter 选中建议，`SetSubmitCallback` 提供文本和稳定的键，自由提交时键为空。 |
| `VirtualizingGridView` | `itemtemplate="course_card.xml"` 指向窗口皮肤目录下的卡片模板，`itemwidth` 为最小卡宽，`itemheight`、`gap`、`selectioncolor` 配置行高、间距和选中描边。 | `SetItems(count, bind)` 按视口复用卡片，在绑定回调中更新各字段。点击整张卡片触发选择。用方向键、Page Up/Down、Home/End 浏览，或用 `SelectItem`、`EnsureVisible` 定位。 |

## 导航与设置

Controls 主窗口的“导航与设置”演示以下控件。可以直接从[设置页皮肤](../bin/resources/themes/default/controls/settings_gallery.xml)复制局部 `Class` 和控件节点，或参考[交互绑定](../examples/controls/settings_gallery.cpp)。

| 标签 | XML 配置与交互 |
| --- | --- |
| `ToggleSwitch` | `text` 和 `selected` 指定标签与初值。可配置 `oncolor`、`offcolor`、`thumbcolor`、`trackwidth`、`trackheight`、`duration`。鼠标和空格键均能切换，沿用 `CheckBox` 的选中与取消选中事件。 |
| `BreadcrumbBar` | `items="home=课程空间\|settings=学习偏好"` 从根排到当前位置。可配置 `itemclass`、`currentclass`、`separatorclass`、`overflowclass`、`menuitemclass`。点击祖先或溢出菜单触发 `SetNavigateCallback` 注册的回调，宿主按键导航后调用 `SetItems` 更新路径。 |
| `NavigationView` | 子节点 `NavigationPage` 以 `title`、`icon` 声明入口，内部放页面 XML。可配置 `selectedindex`、`compactthreshold`、`compactwidth`、`panewidth`、`paneclass` 和 `itemclass`。切换保留页面状态，返回按钮使用导航历史。 |
| `ContentDialogHost` | 放在铺满窗口的 `Box` 中，作为最后一个子项；其内部 XML 是对话框正文。可配置 `title`、`primarytext`、`closetext`、`panelwidth`、`panelheight` 和各部件的 `class`（如 `panelclass`、`primarybuttonclass`）。`Show(callback)` 打开，结果为 `Primary` 或 `Close`。 |
| `HotKeyBox` | `value="Ctrl+Shift+P"` 设置初始组合，`prompttext` 设置空值提示，`focusbordercolor` 设置焦点边框。录入时单按修饰键只预览，Delete 或 Backspace 清空，Tab 切换焦点。用 `AttachValueChange` 订阅已提交的更改，窗口可用 `MatchesKey` 匹配按键。[快捷键接口](hot_key_box/hot_key_box.h) |
| `PasswordBox` | 默认遮罩输入。点击显隐按钮或在输入时按 Alt+F8 切换，离开输入框时恢复遮罩。`prompttext`、`maxlength`、`editclass`、`buttonclass`、`buttonwidth` 分别设置提示、长度上限和部件样式、尺寸。支持 `GetText`、`SetText` 和 `AttachTextChange`。[密码框接口](password_box/password_box.h) |

`NavigationView` 的 `transition` 可选 `none`（默认，立即切页）、`fade`（淡入）、`slide`（横向滑入）和 `fade-slide`（淡入并横向滑入）。两种滑入效果在前往其他页面时从右侧进入，使用返回按钮时从左侧进入。`transitionduration` 接受非负整数，单位为毫秒，默认 `200`。首次选页、时长为 `0` 或 Windows 关闭客户端区域动画时，页面立即显示。

“学习偏好”页的快捷键在本设置窗口内打开“播放设置”。在快捷键框、密码框中输入或打开恢复设置对话框时，窗口暂停这个快捷操作。密码供本次窗口试填，点击“清空”后焦点回到输入框。[设置页皮肤](../bin/resources/themes/default/controls/settings_gallery.xml) · [窗口接线](../examples/controls/settings_gallery.cpp)

## 可选的 WebView2 网页

使用普通非分层窗口及 STA 界面线程，单独引用 [webview2.vcxproj](webview2/webview2.vcxproj)，在窗口的 `CreateControl` 中调用 `nim_comp::WebView2::CreateControl(name)`。例如 `<WebView2 src="web/palette.html" zoom="1" contextmenu="false"/>`。相对路径基于该窗口的磁盘皮肤目录，也可以填入 HTTPS 地址。`bkcolor`、`padding` 和 `statusclass` 可调整外观。导航结果通过 `AttachNavigationCompleted` 获取。[网页窗口代码](../examples/controls/web_gallery.cpp) · [网页皮肤](../bin/resources/themes/default/controls/web_gallery.xml)

Controls Demo 在现代工具集下默认启用“WebView2 网页”，构建时可用 `/p:NimControlsWithWebView2=false` 关闭。已有 Flash 入口由独立开关 `/p:NimControlsWithFlash=false` 控制。两项都关闭时 Demo 可在没有 WebView2 SDK 的环境下构建。启用时需准备项目 [packages.config](webview2/packages.config) 声明的 SDK，也可用 `/p:WebView2SdkDir=解包目录` 指定路径。播放网页需要 Microsoft Edge WebView2 Runtime。[本地 HTML 示例](../bin/resources/themes/default/controls/web/palette.html)

## UI 动画

要给一组控件添加入场效果，把原布局放进 `MotionBox`。`duration` 以毫秒计，`offsetx`、`offsety` 是相对于最终位置的起始偏移，以 96 DPI 逻辑像素计。下面的卡片从下方 24 像素处淡入归位，点击“重播”会从头播放。Controls 左侧功能列表中的“动画”可直接比较各项效果。[演示皮肤](../bin/resources/themes/default/controls/motion.xml)

```xml
<VBox>
  <MotionBox name="card" height="96" effect="fade-slide" duration="320"
             easing="ease-out" offsetx="0" offsety="24" autoplay="true">
    <VBox padding="12,8,12,8">
      <Label text="课程资料" height="32"/>
      <Button text="打开课程" width="80" height="32"/>
    </VBox>
  </MotionBox>
  <Button text="重播" width="80" height="32">
    <Event type="click" receiver="card" applyattribute="motionaction=&quot;play&quot;"/>
  </Button>
</VBox>
```

| XML 设置 | 可选值与行为 |
| --- | --- |
| `effect` | `fade` 透明度、`slide` 平移、`fade-slide` 同时改变透明度与位置。退场沿相反方向播放。 |
| `easing` | `linear` 匀速、`ease-in` 加速、`ease-out` 减速、`ease-in-out` 两端缓动。 |
| `motionaction` | `play` 显示并从起点重播，`hide` 退场并在结束时隐藏、释放布局空间，`stop` 中止播放并恢复静态外观。C++ 对应 `Play()`、`PlayOut()`、`Stop()`，用 `SetCompleteCallback` 订阅完成。 |
| `motionenabled` | 设为 `false` 时直接呈现最终状态。默认也尊重 Windows 的客户端区域动画设置。`respectsystemanimations="false"` 可用于需要固定动效的演示。 |

`MotionBox` 自身的背景和边框构成固定预览区域。需要随内容淡入、移动的卡片背景应放在子布局上。透明度作用于 Duilib 绘制的内容。FlashPlayer、原生 CEF 等独立 HWND 由 Windows 单独绘制，适合使用位移效果。

需要双拍提醒时使用 `AttentionButton`。C++ 可调用 `button->SetAttention(true)`，XML 可写 `<AttentionButton attention="true"/>`。按钮可见且可用时，首次绘制会启动提醒。每组约 600 毫秒，两组起点相隔 2600 毫秒，最多三组。重复传入 `true` 会保持当前进度，播完后也不会重播。传入 `false` 后可再次触发。激活按钮会取消提醒，已经开始的提醒也会在按钮隐藏或禁用时取消。系统关闭客户端动画时显示静态描边。皮肤可通过 `button_attention` 指定光晕颜色，在按钮四周留出 5 个逻辑像素可完整显示光晕。任务向导在名称和工时均有效时这样提示「下一步」。

要让已有控件的某个值连续变化，可让窗口或控件持有 `ui::MotionTimeline` 成员。以下示例在 300 毫秒内将进度条从当前值过渡到目标值。回调在 UI 线程执行，`Cancel()` 停止后续回调，重新 `Play()` 会替换本次播放。目标控件若可单独移除，在移除前取消对应时间线。[公开接口](motion/motion.h)

```cpp
// progress_ 是窗口中的 ui::Progress*，progressMotion_ 是 ui::MotionTimeline 成员。
const double from = progress_->GetValue();
progressMotion_.Play(300, ui::MotionEasing::EaseOut, [this, from, target](double t) {
    progress_->SetValue(from + (target - from) * t);
});
```

## 行情图表

`StockChart` 在一个控件内绘制分时或 K 线、成交量与时间导航。拖动底部选区平移，拖动其边界或转动滚轮缩放。`renderer="cpu"` 使用 CPU DUI，`renderer="d2d"` 使用 Direct2D 共享位图，`renderer="d2d-gpu"` 显式请求物理显卡。[数据与控件接口](chart/stock_chart.h) · [示例与百万根实测](../examples/stock_chart/README.md)

## 筛选与属性

Controls 左侧功能列表中的“筛选与属性”打开课程目录。名称、学科和开课日期一起参与筛选。“显示选项”可以切换是否只看已发布课程。右侧属性直接更新预览按钮，收起分组后仍保留设置。[示例 XML](../bin/resources/themes/default/controls/catalog.xml) · [事件绑定](../examples/controls/catalog_form.cpp)

| XML 标签 | 用法 |
| --- | --- |
| `SearchBox` | 用 `prompttext` 设置提示，`editclass` 和 `clearbuttonclass` 设置部件样式。自由文本变化触发 `AttachQueryChange`，回车触发 `AttachSubmit`，中文输入法组词完成后发布查询。 |
| `MultiSelectComboBox` | `items="math=数学\|design=设计"` 使用稳定键，`selectedkeys="math\|design"` 指定初始选择。可筛选候选项、跨关键词勾选或取消、清空全部。用 `GetSelectedKeys()` 和 `AttachSelectionChange` 读取选择。摘要文字、附加数量、选项、按钮可分别通过 `summaryclass`、`countclass`、`itemclass`、`buttonclass` 换肤。 |
| `DateRangePicker` | `mindate`、`maxdate` 限制范围，`startdate`、`enddate` 设置已选区间，格式为 `yyyy-MM-dd`。在弹层点选两天或清空后，点确认才提交，取消会保留上次的值。`AttachValueChange` 通知一次，可读取 `GetStartDate()`、`GetEndDate()`。`promptcolor` 设置提示色，`buttonclass` 设置底部按钮，`applybuttonclass` 定制确认按钮。 |
| `PropertyGrid`、`PropertyItem` | 每项用 `key`、`group`、`label` 标识字段，用 `type="text\|bool\|number\|enum\|color\|file\|folder\|date\|time\|datetime\|daterange\|hotkey"` 选择编辑器。数值支持范围和步长，枚举用 `items` 提供候选值。`defaultvalue` 用于单项还原，`readonly` 用于只读字段。`SetValidator` 校验键和值，`AttachChange` 接收提交后的值。 |
| `Flyout` | 子布局可以包含输入框、按钮等 XML 控件。使用 `FindContent(name)` 绑定事件，`ShowAt(anchor)` 在锚点旁显示，`popupwidth`、`popupheight` 控制弹层尺寸。支持外部点击或 Esc 关闭。 |
| `Expander` | 用 `title` 和 `expanded` 设置标题与初始状态，子项可为普通控件或布局。`headerclass`、`contentclass` 控制两部分外观。用鼠标或聚焦标题后按空格、回车切换，折叠后释放布局高度。 |

独立的 `Tag` 用 `text` 设置标签文字，`selectable` 与 `selected` 控制是否可选及初始选中状态。配置 `closable="true"` 后，点击关闭按钮或在标签获得焦点时按 Delete 都会隐藏标签并触发 `AttachClose`。用 `closebuttonclass` 配置关闭按钮。[标签接口](tag/tag.h)

课程学科多选框使用 `showtags="true"`。移除标签会同步取消对应勾选并刷新课程结果。宽度不足时以 `+N` 表示其余已选项，打开下拉框即可查看。`tagwidth` 设置每个标签的逻辑宽度，`tagclass` 指定样式。现有 XML 默认保留文字摘要。[课程筛选皮肤](../bin/resources/themes/default/controls/catalog.xml)

```xml
<MultiSelectComboBox items="cpp=C++|design=设计" selectedkeys="cpp|design"
                     showtags="true" tagwidth="76"/>
<HotKeyBox value="Ctrl+Shift+P" prompttext="按下快捷键"/>
<PasswordBox prompttext="输入密码" maxlength="128" buttonwidth="54"/>
```

## 区间筛选、加载状态与任务反馈

课程目录按分钟筛选时长。拖动滑块只更新区间文字，松开后筛选。连续按方向键时，示例每 180 毫秒最多提交一次筛选，等待期间在结果区显示加载环。任务表的“任务详情”打开右侧抽屉。新增、修改、重置或删除任务会产生窗内通知。[课程 XML](../bin/resources/themes/default/controls/catalog.xml) · [任务 XML](../bin/resources/themes/default/controls/interactive.xml)

| XML 标签 | 配置与接口 |
| --- | --- |
| `RangeSlider` | `min`、`max`、`lower`、`upper`、`step` 为整数。可配置 `trackcolor`、`selectedcolor`、`thumbcolor`、`thumbsize` 和 `trackheight`。空格切换活动端，方向键按步长调整，Home/End 移到允许的边界。`AttachRangeChanging` 订阅拖动预览，`AttachValueChange` 订阅提交，用 `GetLowerValue()` 和 `GetUpperValue()` 读取区间。 |
| `BusyIndicator` | 作为结果区 `Box` 的末项。用 `busy` 或 `SetBusy(bool)` 切换，`ringsize`、`ringcolor` 和 `bkcolor` 控制外观。`blockinput="true"` 临时拦截区域交互，`false` 允许穿透。 |
| `NotificationHost` | 作为窗口内容 `Box` 的覆盖层，通过 `halign`、`valign` 和 `margin` 定位。`maxvisible` 默认 3，`duration` 默认 4500 毫秒，0 表示手动关闭。`itemclass` 配置通知条外观。调用 `Show(text, severity, actionText, action)`，后两项可省略。达到上限时最老的一行复用于新通知。 |
| `Drawer` | 作为内容 `Box` 的末项，子 XML 是面板内容。用 `placement="left"` 或 `"right"`、`panelwidth`、`panelclass`、`modal`、`scrimcolor` 和 `duration` 配置。用 `Open()`、`Close()` 控制，`open="true"` 可指定初始打开。模态抽屉支持点击遮罩或按 Esc 关闭，关闭后将焦点还给打开前的控件。 |

## 课程截止时间、颜色属性与窗内对话框

课程目录的“最晚开课”按本地日期时间筛选，包含边界时刻。也可以用“开课日期”限制整天的范围。右侧“文字颜色”在确认后更新预览按钮，点属性行的重置按钮可恢复默认色。[课程皮肤](../bin/resources/themes/default/controls/catalog.xml) · [事件绑定](../examples/controls/catalog_form.cpp)

~~~xml
<DateTimePicker name="cutoff" mindatetime="2026-12-01 00:00:00"
                maxdatetime="2026-12-31 23:59:59" prompttext="不限截止时间"/>
<ColorPicker name="accent" value="#FF186653" palette="#186653|#FF25598B|#80000000"/>
<PropertyGrid>
  <PropertyItem key="foreground" label="文字颜色" type="color"
                value="#FFFFFFFF" defaultvalue="#FFFFFFFF"/>
</PropertyGrid>
~~~

- `DateTimePicker` 接受 `yyyy-MM-dd HH:mm` 或 `yyyy-MM-dd HH:mm:ss`，`GetValue()` 返回精确到秒的字符串或空值。可以直接输入并按 Enter，也可以按 F4 打开日历，选日期并调时、分、秒。弹层里的修改和清空在确认时一起提交，按 Esc 取消。`SetRange` 配置含端点的上下限，`AttachValueChange` 订阅提交。用 `editclass`、`buttonclass`、`calendarclass` 指定部件样式。[日期时间接口](date_time_picker/date_time_picker.h)
- `ColorPicker` 支持预设色、HEX 和 0–255 的不透明度。`#RRGGBB` 表示不透明色，`#AARRGGBB` 的前两位表示透明通道。`GetColor()` 返回 ARGB，属性表按大写 `#AARRGGBB` 保存。用 `popupclass` 定制弹层、`buttonclass` 定制确认和取消按钮，属性行可用 `editorclass` 配置选择器。[颜色接口](color_picker/color_picker.h) · [属性表](property_grid/property_grid.h)

在任务管理中，“新增”菜单的“按名称新建…”打开带名称校验的输入框，“删除选中”显示确认框，“统计工时”跨页汇总任务，可在统计期间取消。三个操作共用一个 `DialogService`。将它放在窗口内容 `Box` 的末项，可沿用 `ContentDialogHost` 的 `panelclass`、`primarybuttonclass` 等配置，并用 `messageclass`、`inputclass`、`errorclass`、`progressclass` 设置服务生成的部件。[任务皮肤](../bin/resources/themes/default/controls/interactive.xml) · [三种调用示例](../examples/controls/interactive_form.cpp)

~~~xml
<DialogService name="task_dialogs" panelwidth="392" panelheight="236"
               primarytext="确定" closetext="取消"/>
~~~

在 UI 线程调用 `Confirm`、`Input` 或 `Progress`。同一服务按请求顺序显示。用请求编号调用 `UpdateProgress(id, percent)`、`CompleteProgress(id)` 或 `Cancel(id)`。取消进度时，调用方应在完成回调中停止自己的工作。输入校验器返回错误文本时保留对话框和输入焦点。窗口销毁时服务释放未完成请求和回调。[服务接口](dialog_service/dialog_service.h)

## DataGrid 的增删改查

Controls 的“树·微调·编辑”页将编号列固定在左侧。横向滚动其余列，拖动表头可在同一区域内调整顺序，单击表头排序，拖动列边缘调整宽度。分页、筛选、行内编辑和删除使用同一份数据。[示例皮肤](../bin/resources/themes/default/controls/interactive.xml)

```xml
<DataGrid columns="编号,88;任务名称,326;工时,116;状态,154"
          frozencolumns="0,3" reorderable="true" editors="1:text;2:number"/>
```

`frozencolumns` 按从零开始的源列索引配置。上例将“编号”和“状态”依次固定在左侧，空列表表示全部可滚动。窗口太窄时，控件会临时缩短冻结区域，让其余列仍可滚到。`reorderable` 默认为 `false`。编辑器、排序和数据回调使用原来的源列索引，`GetColumnOrder()` 给出当前显示顺序。

单击选中一格，拖选、Shift+单击或 Shift+方向键扩展选区。Ctrl+单击可选择多个整行。在表格上按 Ctrl+C 或点击 Demo 的“复制选区”，即可在 Excel 内粘贴。复制遵循当前页、行排序和屏幕列序；整行复制跳过操作按钮列。行内文本编辑器获得焦点时，Ctrl+C 复制其选中的文字。宿主可通过 `GetSelectionText()` 读取制表符分列的文本，或调用 `CopySelectionToClipboard()` 写入剪贴板。

在“树·微调·编辑”中，输入编号、名称、工时或状态可以查询。点击“新增”后可直接输入名称，双击单元格可修改，选中行后可用“删除选中”批量删除。该示例使用内存中的虚拟数据源，重新打开窗口会恢复示例任务。[表格接口](data_grid/data_grid.h) · [示例数据源](../examples/controls/interactive_form.cpp)

应用通过 `AppendRow(row)` 新增一行，返回新行的源索引，失败返回 -1。`RemoveRows(sourceIndices)` 接受源索引集合，可直接传入 `GetSelectedRows()`。`SetFilterText(query)` 对数据列进行不区分大小写的子串查询，空字符串清除条件。排序和筛选后用 `GetSourceRow(displayRow)` 与 `GetDisplayRow(sourceRow)` 转换行号。编辑仍用 `BeginEdit`、`CommitEdit`、`CancelEdit` 及校验回调。

用 `SetRows` 供数时，控件自行存储记录。用 `SetVirtualRows` 供数时，在它之后注册 `SetVirtualRowMutators(append, remove)`，两个回调分别将新行追加到源列表、按源索引移除整批记录。返回 true 表示整笔变更成功，返回 false 时源数据应保留原状。行删除后后续源索引会前移，需要跨操作保存身份的应用可用自己的记录 ID。编辑虚拟单元格用 `SetCellCommitCallback` 写回源数据。

## 分页与任务创建

打开 Controls 的“树·微调·编辑”，任务表格初始每页 4 条。点击“新增”立即创建并编辑，点击右侧箭头可打开任务向导、复制选中记录，或按名称新建任务。向导中的输入在返回上一步时保留，完成后才追加到表格，取消会丢弃草稿。筛选、排序、翻页和编辑共用同一份任务数据。[表格皮肤](../bin/resources/themes/default/controls/interactive.xml) · [向导皮肤](../bin/resources/themes/default/controls/task_wizard.xml)

| XML 控件 | 配置与宿主接入 |
| --- | --- |
| `Pager` | `pagesize="4" pagesizes="4,8,16"` 配置默认条数和候选值。`buttonclass`、`summaryclass`、`sizeclass`、`itemclass` 分别配置翻页按钮、页码文字、每页条数选择器和选项。通过 `SetPageRequest` 接收目标页和条数，`SetState(total, page, pageSize)` 同步状态。 |
| `SplitButton` | `text` 设置主动作，`items="wizard=分步新建任务…\|duplicate=复制选中任务"` 为菜单提供稳定的命令键。`primaryclass`、`arrowclass`、`menuclass`、`itemclass` 可分别换肤。主动作绑定 `AttachClick`，菜单通过 `SetCommandCallback` 接收键，`SetCommandEnabled` 设置某项能否执行。 |
| `Wizard` / `WizardPage` | 每个 `WizardPage` 可放任意布局，用 `title` 定义步骤名。`headerclass`、`stepclass`、`contentclass`、`footerclass` 以及各按钮的 class 用于换肤。`SetStepValidator` 负责校验，`AttachStepChange` 可更新确认页，`SetFinishCallback` 返回成功才标记为已完成。 |

本地数据可在现有 DataGrid 上调用 `SetPage(page, pageSize)`。行号从 0 开始，页码从 1 开始，空结果的页码为 0。`GetRowCount()` 给出本页行数，`GetFilteredRowCount()` 给出所有匹配记录数，`GetSourceRowCount()` 给出完整数据源大小。先对全部记录筛选和排序，再取当前页。使用 `ShowSourceRow(sourceIndex)` 可跳到一条匹配记录所在的页，随后用 `GetDisplayRow(sourceIndex)` 取得页内行号。独立的 Pager 也能向业务数据源发出按页取数请求。[表格接线示例](../examples/controls/interactive_form.cpp) · [向导提交示例](../examples/controls/task_wizard.cpp)

在 `examples/controls` 示例窗口点击“复杂控件”打开任务工作台，点击“树·微调·编辑”打开三态树、数值微调框与可编辑表格演示窗口。[工作台皮肤](../bin/resources/themes/default/controls/advanced.xml) · [交互演示皮肤](../bin/resources/themes/default/controls/interactive.xml) · [交互演示代码](../examples/controls/interactive_form.cpp)

**月历导航**　点击顶部标题，按日 → 月 → 年 → 日循环。两侧箭头随视图分别翻一个月、一年或十年。点某个年份可查看该年的 12 个月，点月份可展开具体日期，点某一天才提交。在年视图再次点击标题时，月历会回到上次点选的年份，并沿用最近浏览的月日。如果从未点选年份，就定位到今天。遇到闰日或可选范围边界，月历会定位到最近的可选日期。独立月历和日期输入框的弹层操作相同。

| 控件 | XML 配置 | 数据与事件 |
| --- | --- | --- |
| [DataGrid](data_grid/data_grid.h) | `columns="编号,100;任务,240"`，`stretchcolumn="1"`，`verticalgridlines="false"`；支持 `editable="true"`、`edittrigger="doubleclick\|singleclick"`、`editors="1:text;2:number;3:combo(A\|B);4:action(重置)"` 及 `editorclass`、`editorbordercolor`、`editorerrorbordercolor`、`actionbkcolor` 等样式属性 | `SetRows` 或 `SetVirtualRows` 供数，`SetCellPresentation` 绘制状态胶囊。支持文本、数字、下拉行内编辑与行内操作按钮，`SetCellValidator`、`SetCellCommitCallback`、`SetCellActionCallback` 负责校验、提交与动作；Enter/失焦提交、Esc 取消、Tab 切格。 |
| [SpinBox](spin_box/spin_box.h) | `min`、`max`、`step`、`decimals`、`value`、`wrap`、`prefix`、`suffix`、`buttonlayout="stacked\|sides"`、`buttonwidth`；支持 `focusbordercolor`、`editclass`、`buttonclass`、`upbuttonclass`、`downbuttonclass`、`prefixclass`、`suffixclass` | `GetValue`、`GetIntValue`、`SetValue`、`SetRange`、`SetStep`、`SetDecimals`、`StepBy`、`CommitEdit` 与 `AttachValueChange`。复用 `NumberEdit`，支持上下键、Shift/PageUp 10倍步进、滚轮与长按连续加减。 |
| [TreeView](../duilib/Control/TreeView.h) | 支持 XML 直接嵌套 `<TreeNode>`，支持 `checkable`、`cascadecheck`、`showexpandicon`、`indent`、`checkboxsize`、`checkboxgap`、`checkboxradius`、`nodeclass` 及复选框/展开图标的颜色与图片属性 | `TreeNode::GetCheckState` / `SetCheckState` / `ToggleCheck` 支持未选、已选、半选三态联动；`TreeView::GetCheckedNodes`、`SetAllChecked`、`ExpandAll`、`AttachCheckChange`，键盘支持 Space 勾选与方向键展开折叠。 |
| [SplitView](split_view/split_view.h) | 两个直接子控件。用 `orientation="horizontal"` 左右分栏，`vertical` 上下分栏。`firstmin`、`secondmin` 约束两侧尺寸 | `GetPosition()`、`SetPosition()` 以 96 DPI 逻辑像素读写第一栏的尺寸。`AttachDragEnd` 在拖动结束时通知，可用来保存位置。 |
| [SearchComboBox](search_combo/search_combo.h) | `items="桌面客户端\|移动客户端\|管理工具"`，支持 `prompttext`、`selectedindex`，无结果提示可用 `emptytext` 或语言键 `emptytextid` 设置 | `SetItems` 接受字符串数组。键入后按子串过滤，方向键移动，Enter 提交，Esc 恢复。用 `AttachSelect` 和 `GetCurSel()` 获取原始选项索引。 |
| [Calendar、DatePicker](date_picker/date_picker.h) | 可单独放置月历，或用 `DatePicker` 打开弹出月历。`mindate`、`maxdate` 使用 `yyyy-MM-dd`，含两个端点。`showtime="true"` 增加 24 小时时间输入 | `SetValue`、`GetValue`、`SetRange` 和 `AttachValueChange` 管理值。日期可清空，时间格式为 `yyyy-MM-dd HH:mm:ss`。Enter 或移出输入框提交，非法输入恢复为已提交值。 |
| [TabView、TabPage](tab_view/tab_view.h) | `TabView` 中每个 `TabPage` 包含一页布局，`title` 设置页签标题，`closable="false"` 固定该页，`selectedindex` 设置初始页 | `Add`、`SelectItem`、`ClosePage`、`GetCurSel` 和 `AttachSelect` 支持动态页签。关闭当前页后优先选中右邻页。页签溢出可水平滚动。 |
| [FormGrid、GridCell](form_grid/form_grid.h) | `columns="auto,*,2*"`、`rows="32,auto"`。整数为固定逻辑像素，`auto` 根据内容测量，星号按权重分配剩余空间。用 `childmargin` 设置间距 | `GridCell` 用从 0 开始的 `row`、`column` 和可选的 `rowspan`、`colspan` 定位。普通子控件依次填入剩余格子。C++ 可用 `SetColumns`、`SetRows`、`GridCell::SetPlacement` 调整布局。 |

`TabView` 的 `transition` 可选 `none`（默认，立即切页）、`fade`（淡入）、`slide`（横向滑入）和 `fade-slide`（淡入并横向滑入）。两种滑入效果都按页签索引决定方向，从较小索引切到较大索引时由右侧进入，反向切换时由左侧进入。`transitionduration` 为非负整数毫秒，默认 `200`。首次选页、时长为 `0` 或 Windows 关闭客户端区域动画时，页面立即显示。[页签示例](../bin/resources/themes/default/controls/advanced.xml)
