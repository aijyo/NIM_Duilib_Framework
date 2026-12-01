# XML 皮肤与控件

## 由界面需求选组件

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
- 把已有皮肤作为子树插入时，`Include` 的 `source` 使用相对主题根的路径，其可选 `count` 控制重复次数。复用独立容器也可配 `ChildBox` 的 `xmlfile`。嵌入用的 XML 同样采用包装根和实际子容器。[Include 解析](../../../../duilib/Core/WindowBuilder.cpp) · [ChildBox 实现](../../../../duilib/Box/ChildBox.cpp)

## 重复行、大数据与自定义标签

**复杂行**可继承 `ui::ListContainerElement`，用 `GlobalManager::FillBoxWithCache(item, L"richlist/item.xml")` 填入 XML 结构。缓存复用已解析的模板，每行各有自己的控件。将行加入有窗口的列表后，在当前行上 `FindSubControl(L"label_title")`，即可限定在该行查找。列表的 `AttachSelect` 回调读 `wParam` 为当前索引、`lParam` 为上一个索引。[行模板](../../../../bin/resources/themes/default/richlist/item.xml) · [行和列表用例](../../../../examples/richlist/richlist_form.cpp) · [局部查找](../../../../duilib/Core/Box.cpp)

**内建虚拟纵向列表**用 `VirtualListBox` 搭配 `ui::VirtualListInterface`。实现 `CreateElement()`、`FillElement(Control*, int)`、`GetElementtCount()`，注意最后一个方法名有两个连续的 `t`。在窗口初始化时依次设置数据提供者、正的行高与实例池大小（`SetDataProvider`、`SetElementHeight`、`InitElement`），池大小应覆盖可视行与滚动余量。数据变化后调用 `Refresh()`。列表持有提供者的裸指针，需让提供者在列表使用期间有效。`FillElement` 会反复填充同一个控件，应刷新该行依赖数据的全部可见状态，点击处理读取当前绑定的数据。[接口](../../../../duilib/Control/VirtualListBox.h) · [复用与刷新实现](../../../../duilib/Control/VirtualListBox.cpp)

**自定义虚拟网格**可参考 `examples/virtualbox`。它的 `VirtualTileBox`、`VirtualTileInterface`、`EmitCountChanged` 和 `EmitDataChanged` 属于示例扩展。其标签由传给 `Startup` 的 `MyCreateControlCallback` 注册。一般自定义标签也可由窗口覆写 `CreateControl(const std::wstring&)` 返回实例。工厂处理顺序是内建类型、全局回调、窗口回调，无法识别的名称会触发断言。修改 XML 前先确认目标窗口或宿主已注册相应工厂。[示例注册](../../../../examples/virtualbox/main.cpp) · [自定义接口](../../../../examples/virtualbox/VirtualTileBox.h) · [分派顺序](../../../../duilib/Core/WindowBuilder.cpp)
