# Duilib 窗口的辅助功能与换肤

## 给图标按钮提供可访问名称

同一个 HWND 上绘制多个按钮时，宿主可用 `ui::AccessibleWindow` 为读屏软件公开这些命令。它实现 Windows Microsoft Active Accessibility 客户端区域接口，支持名称、角色、已聚焦/禁用/隐藏/复选状态、屏幕位置、命中测试、焦点移动和默认操作。每个已登记控件占一个子元素。窗口只有在创建适配器后才处理这项请求。[Microsoft 的 WM_GETOBJECT 接入说明](https://learn.microsoft.com/en-us/windows/win32/winauto/how-to-handle-wm-getobject)

在窗口类声明一个成员 `std::unique_ptr<ui::AccessibleWindow> accessibility_;`，并在 XML 初始化完成后按界面当前语言登记名称和动作。

```cpp
#include "ui_components/accessibility/accessible_window.h"

// WindowImplBase::InitWindow()
accessibility_.reset(new ui::AccessibleWindow(*this));
if (auto* close = FindControl(L"closebtn")) {
    accessibility_->Add(*close, L"关闭", ROLE_SYSTEM_PUSHBUTTON, L"按下");
}
```

应用可在 UI 线程调用 `Add` 和 `Remove`。提供默认操作名称时，辅助工具会通过 `Control::Activate()` 执行既有按钮逻辑。省略动作标签可公开只读控件。每个窗口使用一个适配器。名称和默认动作采用宿主当前语言，替换 UI 语言后可重新登记。弱引用和树成员检查使已销毁或脱离窗口的控件停止响应。客户端可以保留 COM 引用，窗口销毁后查询会返回失败。布局和模型仍由宿主管理。

以 `ROLE_SYSTEM_TEXT` 登记 RichEdit 后，客户端可以读取其当前文本与只读状态。密码框设置 `STATE_SYSTEM_PROTECTED`，取值会在访问文本前返回 `E_ACCESSDENIED`。[Windows 辅助功能返回值](https://learn.microsoft.com/en-us/windows/win32/winauto/return-values)

回归使用 Windows 的 `AccessibleObjectFromWindow`、`AccessibleChildren` 和 `IAccessible` 获取真实窗口的数据。它检查按钮命名、命中、键盘焦点、激活次数、禁用状态、移除控件和窗口关闭后的查询。覆盖范围是显式登记的 Duilib 控件，表格内部的虚拟行和单元格需由业务另行提供语义。[Windows 子元素枚举约定](https://learn.microsoft.com/en-us/windows/win32/winauto/how-servers-implement-child-ids)

## 表格和弹窗同步主题

为 DataGrid 的 `headercolor`、`editorbkcolor`、`dropbkcolor` 提供皮肤中的颜色名称。调用 `GlobalManager::ReloadSkin` 后，已打开的表格、编辑控件和原生下拉窗会解析新主题，并保留当前编辑值。例如用同一名称绑定三个背景。

```xml
<DataGrid columns="Mode,185" editors="0:combo(One|Two)"
          headercolor="workspace_panel"
          editorbkcolor="workspace_panel"
          dropbkcolor="workspace_panel" />
```

`tests/wpf_accessibility.cpp` 对换肤前后两种配色进行离屏取色。它分别读取自绘表头、行内编辑器和原生列表项背景，检查弹窗 HWND 及选中的值仍有效。组件原有单测还验证了皮肤替换后的列表字体、重绘消息和选择状态。
