# WPF 页面中的布局、富提示与快捷键

这些扩展通过 `nim_comp::CreateAdvancedControl` 所在的现有扩展工厂注册。宿主沿用仓库示例的控件工厂注册方式即可在皮肤 XML 中使用。运行 Controls，进入“配置工作台”可以看到组合实例。

## 顺序停靠与等分布局

```xml
<DockPanel padding="6,6,6,6" childmargin="4" lastchildfill="true">
  <DockPane dock="top" height="36"><Label text="规则配置"/></DockPane>
  <DockPane dock="bottom" height="26"><Label text="已就绪"/></DockPane>
  <DockPane dock="left" width="160"><TreeView name="sections"/></DockPane>
  <UniformGrid columns="2" childmargin="8" padding="4,4,4,4">
    <Button text="新增"/><Button text="复制"/><Button text="移除"/>
  </UniformGrid>
</DockPanel>
```

- `DockPanel` 按 XML 顺序分配剩余矩形。用 `DockPane dock="left|top|right|bottom"` 声明停靠方向，直接子控件默认靠左。左右栏以期望宽度作为厚度，上下栏以期望高度作为厚度。固定尺寸适合侧栏和工具栏，内容决定厚度时用 `width="auto"` 或 `height="auto"`。
- `lastchildfill` 默认为 `true`，最后一个可见、非浮动子项取得剩余空间。子项自身的固定尺寸、边距和对齐方式仍生效。普通可拉伸容器用作末项可铺满。设为 `false` 时末项也按自己的方向停靠。
- `UniformGrid rows="0" columns="0"` 按可见子项数建立接近正方形的方格，先横后纵排列。只设列数时自动算行数，只设行数时自动算列数。两者都设时保留指定列数，数量超出容量后追加行。整数像素余数分布在网格内，最后一格与内容边缘对齐。
- 两种容器共用 `padding`、`childmargin`、子项 `margin` 和 Duilib 的 DPI 缩放。隐藏子项不占格。浮动子项以容器内容区域为参考，和其他格子独立定位。`width="auto"`、`height="auto"` 通过子项期望尺寸计算，等分网格使用最大的子项外部尺寸作为单格。
- C++ 可调用 `DockPane::SetDock(ui::DockSide::Right)`、`DockPanel::SetLastChildFill(false)`、`UniformGrid::SetDimensions(rows, columns)` 在运行时重新布局。

## 富内容提示

```xml
<Button name="edit_help" text="编辑说明"/>
<RichToolTip target="edit_help" delay="400" popupwidth="240" popupheight="76" showondisabled="true">
  <VBox padding="10,6,10,6">
    <Label name="caption" text="编辑规则" height="22"/>
    <Label name="detail" text="双击单元格可以修改。" height="24"/>
  </VBox>
</RichToolTip>
```

提示声明自身不参与布局。鼠标进入目标后显示一个无激活、可透传鼠标的窗口。默认延迟 450 毫秒，`delay="0"` 可立即显示。焦点在目标或其子控件时按 F1 可立即显示，Esc、鼠标离开或窗口失焦会关闭。普通目标默认须已启用，`showondisabled="true"` 允许用悬停解释禁用原因。多字段内容使用普通 XML 子控件进行布局，尺寸单位与现有 Flyout 一致。

动态列表可持有一个提示，用 `SetTarget(rowControl)` 指定可视行。目标通过弱生命周期标记跟踪。`SetContentBinder` 在实际显示时填写内容，目标复用后调用 `Refresh()` 可立即更新已打开的提示。目标名称先在声明所在父容器内查找，然后在窗口索引中查找。重复名称的虚拟列表优先使用 C++ 目标引用。

```cpp
tip->SetTarget(rowControl);
tip->SetContentBinder([tip, readCurrentDetail](ui::Control& row, ui::VBox&) {
    auto detail = static_cast<ui::Label*>(tip->FindContent(L"detail"));
    detail->SetText(readCurrentDetail(row));
});
// 宿主将同一个可视行绑定到另一条记录之后
tip->Refresh();
```

## 快捷键配置互通

```xml
<HotKeyBox name="toggle" capturemouse="true" storagevalue="CTRL+SHIFT+XBUTTON1"/>
```

- 输入框获得焦点后记录键盘组合。`capturemouse="true"` 同时记录框内的中键和两个侧键，默认关闭。Tab 仍用于焦点导航，Esc 取消预览，单独按 Delete 或 Backspace 清空。
- `GetValue()` 返回显示格式，例如 `Ctrl+Shift+XButton1`。`GetStorageValue()` 返回适合写入配置的规范化格式，例如 `CTRL+SHIFT+XBUTTON1`、`ALT+NUMPAD3` 或 `EQUAL`。可用 `SetStorageValue(text, notify)` 读回。该入口也能载入只读展示的鼠标绑定。常规 `SetValue` 和键盘捕获沿用默认键盘范围，开启 `capturemouse` 后可用 `SetValue` 设置鼠标组合。空字符串表示清除，非法输入返回 `false` 并保留原值。
- 修饰键持久化顺序为 CTRL、SHIFT、ALT、WIN。鼠标对应 MIDDLE、XBUTTON1、XBUTTON2。数字小键盘和常用 OEM 键按 WPF 配置别名编码。键值与修饰键也可通过 `GetVirtualKey()`、`GetModifiers()` 读取。游戏绑定中区分左右修饰键的格式由宿主单独处理。
- `AttachValueChange` 接收实际变更。宿主可在确认保存时读取存储格式，应用级快捷键注册和冲突检测由宿主负责。

回归入口在 `tests/wpf_basics.cpp` 的 `RunWpfBasicTests()`，覆盖真实 XML 工厂、布局边界、窗口悬停、F1/Esc、虚拟行提示更新和鼠标快捷键读写。
