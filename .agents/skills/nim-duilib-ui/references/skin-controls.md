# XML 皮肤与控件

## 由界面需求选组件

已链接 `ui_components` 的应用可在 `GlobalManager::Startup` 注册 `nim_comp::CreateAdvancedControl`。先按 [扩展组件接口](../../../../ui_components/advanced_controls.md) 选择 `PasswordBox`、`MultiSelectComboBox`、`ValidationField`、`NavigationView` 和 `DataGrid`。WPF 的 WrapPanel、行内文字、层级表格、运行日志，以及快捷键和表单值绑定，见 [WPF 页面映射与 XML 示例](../../../../docs/WPF-UI.md)。下表适用于只链接核心库或需要组合基础控件的窗口。

| 界面需求 | 这个分支的写法 | 参考 |
| --- | --- | --- |
| 标题栏、表单、左右分栏 | 用 `VBox` 排行，`HBox` 排列，`Box` 让子项在同一区域叠放。标题栏用 `Window.caption` 指定可拖区域 | [基础窗口](../../../../bin/resources/themes/default/basic/basic.xml) · [登录表单](../../../../bin/resources/themes/default/layouts/login.xml) |
| 普通输入、密码、数字 | `RichEdit class="simple prompt"` 加 `prompttext`，密码加 `password="true"`。需要数值编辑时查 `NumberEdit` 的接口 | [输入框皮肤](../../../../bin/resources/themes/default/layouts/login.xml) · [数值编辑实现](../../../../duilib/Control/NumberEdit.cpp) |
| 选择状态和页面切换 | `CheckBox` 表示独立开关，`Option` 用相同的 `group` 互斥。导航按钮可以用 `AttachSelect` 调 `TabBox::SelectItem` 选择页索引或页名 | [单选行为](../../../../duilib/Control/Option.h) · [页面接口](../../../../duilib/Box/TabBox.h) |
| 文本按钮、带图标或多行子项的按钮 | 文字与状态图片使用 `Button`。要加入子控件，选择 `ButtonBox`，确认装饰元素的 `mouse` 设置以便按钮接收点击 | [按钮类型](../../../../duilib/Control/Button.h) · [控件属性](../../../../duilib/Core/Control.cpp) |
| 横向、纵向或网格列表 | `HListBox`、`VListBox`、`TileListBox` 都创建 `ui::ListBox`，由不同 Layout 排列。纵向滚动可用 `VListBox class="list"`，行用 `ListContainerElement`。网格项的 `itemsize`、`columns` 由 `TileLayout` 处理 | [列表皮肤](../../../../bin/resources/themes/default/richlist/richlist.xml) · [内建工厂](../../../../duilib/Core/WindowBuilder.cpp) · [网格布局](../../../../duilib/Box/TileBox.cpp) |
| 下拉框、树、进度、滑块 | 查 `Combo`、`TreeView`、`Progress`、`CircleProgress`、`Slider`。Combo 用 `Add` 添加列表项，树从 `GetRootNode()->AddChildNode` 建层级 | [控件组合](../../../../bin/resources/themes/default/controls/controls.xml) · [初始化代码](../../../../examples/controls/controls_form.cpp) |

## 写出可解析的皮肤

- 窗口文件使用 UTF-8，外层 `<Window>`，其中放一个由 `Box` 派生的视觉根。`Window` 还可包含局部 `Class`。内建标签按大小写精确匹配。XML 外层属性值要用双引号，自定义解析器在 `CMarkup::_ParseAttributes` 中检查引号。[解析器](../../../../duilib/Core/Markup.cpp) · [工厂与根节点处理](../../../../duilib/Core/WindowBuilder.cpp)
- `name` 是 C++ 查找键。`class` 是按空格分隔的样式名，必须位于该控件的首个属性。`SetClass` 从左到右应用，先查全局再查窗口局部定义。局部 `Class` 使用独立名称以免与全局冲突，实例自己的属性随后覆盖样式值。[样式读取](../../../../duilib/Core/Control.cpp) · [现成字体、颜色和 Class](../../../../bin/resources/themes/default/global.xml)
- `width`、`height` 可用整数、`auto`、`stretch`。`auto` 依赖内容测量，`stretch` 由父布局分配剩余空间。`margin` 用于控件外边距，`padding` 用于容器内容区，`textpadding` 用于文字。四边按左、上、右、下写全，如 `padding="12,8,12,8"`。`childmargin` 接受一个整数。`halign`、`valign` 控制子控件摆放，文本对齐参见控件自身属性。[横向布局](../../../../duilib/Box/HBox.cpp) · [纵向布局](../../../../duilib/Box/VBox.cpp) · [容器属性](../../../../duilib/Core/Box.cpp) · [文本属性](../../../../duilib/Control/Label.h)
- 全局 `TextColor` 以名称引用，用 `#AARRGGBB` 定义颜色。`Font` 用 `id` 定义，用 `font` 引用。普通背景用 `bkcolor` 或 `bkimage`，状态图用 `normalimage`、`hotimage`、`pushedimage` 等。单张图片直接写文件名，九宫格可用 `bkimage="file='../public/bk/bk_shadow.png' corner='30,30,30,30'"`。路径基准见[构建与资源](build-resources.md)。
- 在容器中用 `Include` 插入片段时，`source` 相对于主题根，`count` 控制重复次数。片段可在包装根内放多个同级控件，构建器会逐个加入宿主容器。验证这种片段时传包含它的窗口 XML，校验器会沿引用使用宿主的图片目录、局部样式及控件工厂。[Include 解析](../../../../duilib/Core/WindowBuilder.cpp)
- `ChildBox` 的 `xmlfile` 也相对于主题根。它通过 `CreateBoxWithCache` 先构造一个独立的容器根，再加入宿主。其控件初始化期间只可依赖全局样式和全局自定义工厂。`ChildBox` 的 `xmlfile` 也可由它应用的样式提供。[ChildBox 实现](../../../../duilib/Box/ChildBox.cpp) · [模板缓存](../../../../duilib/Core/GlobalManager.cpp)

## 在启动窗口前验证皮肤

在仓库根目录使用 Python 3.8 或更高版本。第一条验证默认主题下所有 XML，第二条用于隔离验证一个窗口，第三条给出独立主题调用方式。`--window-dir` 接受实际目录路径，`--custom-tag` 可以重复传入宿主已注册的标签。[校验器](../../../../tools/validate_skin.py) · [回归用例](../../../../tests/test_validate_skin.py)

```powershell
py -3 tools/validate_skin.py --strict
py -3 tools/validate_skin.py bin/resources/themes/default/layouts/login.xml
py -3 tools/validate_skin.py ./MyTheme/parts/row.xml --theme ./MyTheme --window-dir ./MyTheme/settings --custom-tag StatusCard
```

按 `文件:行号` 定位诊断。校验器从本分支 C++ 工厂与 `StringToEnum` 提取内建标签及 XML 事件名称，检查属性引号、`class` 和事件的属性顺序、容器根和包含关系。它按窗口所在目录解析最终生效的样式图片，并检查字体、颜色、事件接收者和语言 ID。主题位于 `resources/themes/<主题名>` 时，默认语言表位于 `resources/lang/zh_CN/gdstrings.ini`，也可通过 `--lang 路径` 显式指定。

无法静态确认的符号会标为 warning，包括运行时注册的样式、动态创建的事件接收者。可用 `--custom-tag` 说明已注册的应用控件。退出码 0 表示没有错误，1 表示发现错误或严格模式下有警告，2 表示命令参数或工具配置有误。通过校验后仍需在目标窗口确认呈现与实际交互。

## 编辑数值和拖动滑块

`NumberEdit` 通过 `intonly` 与 `allownegative` 控制整数和负号输入。输入与粘贴会考虑当前选区以外的符号。`RichEdit number="true"` 用于仅接受数字的键盘输入。为表单测试替换选区、Ctrl+V、Shift+Insert、撤销、只读字段与长度限制。[数字框实现](../../../../duilib/Control/NumberEdit.cpp) · [输入处理](../../../../duilib/Control/RichEdit.cpp)

`Slider` 通过 `min`、`max`、`value` 定义取值范围和初值，C++ 可通过 `AttachValueChange` 接收用户操作并读取 `GetValue()`。放入可滚动容器时，滚动后验证滑块两端和中点，分别覆盖鼠标和触控的移动与释放路径。[滑块实现](../../../../duilib/Control/Slider.cpp) · [控件回归](../../../../tests/controls.cpp)

## 重复行、大数据与自定义标签

**复杂行**可继承 `ui::ListContainerElement`，用 `GlobalManager::FillBoxWithCache(item, L"richlist/item.xml")` 填入 XML 结构。缓存复用已解析的模板，每行各有自己的控件。将行加入有窗口的列表后，在当前行上 `FindSubControl(L"label_title")`，即可限定在该行查找。列表的 `AttachSelect` 回调读 `wParam` 为当前索引、`lParam` 为上一个索引。[行模板](../../../../bin/resources/themes/default/richlist/item.xml) · [行和列表用例](../../../../examples/richlist/richlist_form.cpp) · [局部查找](../../../../duilib/Core/Box.cpp)

**内建虚拟纵向列表**用 `VirtualListBox` 搭配 `ui::VirtualListInterface`。实现 `CreateElement()`、`FillElement(Control*, int)`、`GetElementtCount()`，注意最后一个方法名有两个连续的 `t`。在窗口初始化时依次设置数据提供者、正的行高与实例池大小（`SetDataProvider`、`SetElementHeight`、`InitElement`），池大小应覆盖可视行与滚动余量。数据变化后调用 `Refresh()`。列表持有提供者的裸指针，需让提供者在列表使用期间有效。`FillElement` 会反复填充同一个控件，应刷新该行依赖数据的全部可见状态，点击处理读取当前绑定的数据。[接口](../../../../duilib/Control/VirtualListBox.h) · [复用与刷新实现](../../../../duilib/Control/VirtualListBox.cpp)

**自定义虚拟网格**可参考 `examples/virtualbox`。它的 `VirtualTileBox`、`VirtualTileInterface`、`EmitCountChanged` 和 `EmitDataChanged` 属于示例扩展。其标签由传给 `Startup` 的 `MyCreateControlCallback` 注册。一般自定义标签也可由窗口覆写 `CreateControl(const std::wstring&)` 返回实例。工厂处理顺序是内建类型、全局回调、窗口回调，无法识别的名称会触发断言。修改 XML 前先确认目标窗口或宿主已注册相应工厂。[示例注册](../../../../examples/virtualbox/main.cpp) · [自定义接口](../../../../examples/virtualbox/VirtualTileBox.h) · [分派顺序](../../../../duilib/Core/WindowBuilder.cpp)
