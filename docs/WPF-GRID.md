# WPF 模板列迁移到 DataGrid

| WPF 用法 | Duilib 实现 |
| --- | --- |
| DataGridCheckBoxColumn | XML `check`，点击方框或聚焦后按空格、回车切换 |
| 快捷键模板列 | XML `hotkey`，双击或 F2 打开 HotKeyBox |
| 图标、文字、逐格提示 | 列的 `icon` 和 `toolTip` 回调，沿用网格文字样式 |
| 只读绘制、行内命令 | `paint`、`hitTest`、`invoke`，按可见区域绘制 |
| 自定义编辑模板 | `createEditor`、`writeEditor`、`readEditor` 成组设置 |

```xml
<DataGrid name="bindings" columns="Command,180;Enabled,80;Shortcut,140;Comment,160"
          editors="1:check;2:hotkey" editable="true" />
```

复选框识别 `1` 和大小写不敏感的 `true`，向提交回调写入 `true` 或 `false`。快捷键按 HotKeyBox 的显示格式提交，例如 `Ctrl+Shift+K`。空白快捷键可编辑。原始值无法解析时，网格保留原值。已有 `SetCellCanEditCallback`、验证和提交回调同样适用。虚拟复选框需要 `SetCellCommitCallback` 将新值保存到数据源。

```cpp
ui::DataGrid::CellTemplate name;
name.icon = [icon](const ui::DataGrid::CellContext&) { return icon; };
name.toolTip = [](const ui::DataGrid::CellContext& c) { return c.text; };
grid->SetColumnTemplate(0, std::move(name));
```

示例中的 `icon` 是宿主持有的 `std::shared_ptr<ui::ImageInfo>`，可用 `GlobalManager::GetImage` 加载资源后按类型复用。图标在 16 个逻辑像素内等比绘制第一帧，空指针表示只显示文字。自绘回调接收 `IRenderContext*` 和当前单元格的矩形、源行、源列、文本、焦点、选中和按压状态。绘制裁剪在单元格内。`hitTest` 的点和 `bounds` 使用同一坐标系，设置 `invoke` 后可限定点击区域，键盘空格和回车也可执行当前格命令。

```cpp
ui::DataGrid::CellTemplate edit;
edit.createEditor = [](const ui::DataGrid::CellContext&) -> ui::Control* {
    return new ui::RichEdit;
};
edit.writeEditor = [](ui::Control* control, const std::wstring& value) {
    static_cast<ui::RichEdit*>(control)->SetText(value);
};
edit.readEditor = [](ui::Control* control) {
    return static_cast<ui::RichEdit*>(control)->GetText();
};
grid->SetColumnTemplate(3, std::move(edit));
```

工厂交付一个新建、可获得焦点的控件，网格接管生命周期。整张表同时最多保留一个活动编辑器，可见行绘制时也不会创建编辑器。工具提示、绘制、命中、编辑器读写回调仅查询或设置该控件。业务命令和数据提交分别放在 `invoke` 和 `SetCellCommitCallback`。Enter 提交，Esc 取消，Tab/Shift+Tab 移到相邻可编辑格。未通过验证的 Enter 提交可继续修改。移出视口导致编辑器失焦时按既有网格离格规则提交或取消。

所有回调使用源行、源列。业务主键可通过源行从模型读取。页面上的显示行通过 `GetSourceRow` 映射。`MoveColumn` 和滚动不会更换写入对象。`SetRows`、`SetVirtualRows` 重新绑定时会取消未提交编辑，提交回调内替换整个模型也会取消网格对旧单元格的后续写入。完整实窗用例见 `tests/wpf_grid.cpp`。
