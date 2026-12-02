# 用 Duilib 迁移 WPF 的配置表单、集合编辑器与文件拖入区

页面能通过 XML 声明字段，或从已有配置描述逐项调用 `AddField`。字段的 `key` 是持久化键，`label` 是界面文字。字段实际使用 PropertyGrid 的输入控件，包括 SpinBox、SearchComboBox、路径与日期选择器。

## 单条记录

```xml
<SchemaForm name="connection" labelwidth="100">
    <SchemaField key="mode" label="连接方式" type="enum"
                 options="local=本地|remote=远程" defaultvalue="local"/>
    <SchemaField key="endpoint" label="服务地址" required="true" visiblewhen="mode=remote"/>
    <SchemaField key="retries" label="重试次数" type="number"
                 min="0" max="10" step="1" defaultvalue="3" readonlywhen="mode=local"/>
</SchemaForm>
```

- `type` 支持 `text`、`bool`、`number`、`enum`、`color`、`file`（别名 `path`）、`folder`、`date`、`time`、`datetime`、`daterange`、`hotkey`。数值字段也可指定 `decimals`。同一 `group` 的字段会用 Expander 分组。
- `options` 用 `|` 分隔，以第一个 `=` 分开稳定键和显示值。键应唯一。显示文字可翻译。需要包含 `|` 的选项可用 C++ 的 `FieldDescriptor::options` 直接传入键、标题对。
- `visiblewhen` 和 `readonlywhen` 均使用 `字段键=存储值` 的精确比较，可以引用后面声明的字段。`readonly="true"` 表示始终只读。隐藏的字段保留之前的值，保存时跳过必填和业务校验。
- `Load` 先检查整条记录的类型。缺少的字段使用描述中的默认值，输入记录里额外的键随记录往返。`GetDraft` 读取当前控件的值，`GetSaved` 返回上次载入或成功保存的值。`Cancel` 可撤销本轮编辑。
- 自带保存、取消按钮。宿主有命令栏时可设 `showactions="false"`，自行调用 `Save()` 和 `Cancel()`。`SetValidator` 接收字段描述与整条记录，可检查多个字段，返回错误文字或空字符串。校验器应只读取参数。`AttachSaved` 在保存成功后收到快照，宿主可在此序列化文件或更新模型。

```cpp
auto* form = dynamic_cast<ui::SchemaForm*>(window->FindControl(L"connection"));
if (!form || !form->Load({{L"mode", L"remote"}, {L"endpoint", L"service.local"}}))
    return;
form->SetValidator([](const ui::FieldDescriptor& field, const ui::FormRecord& record) {
    if (field.key == L"endpoint" && record.at(L"endpoint").find(L' ') != std::wstring::npos)
        return std::wstring(L"地址不能包含空格");
    return std::wstring();
});
form->AttachSaved([this](const ui::FormRecord& values) { SaveConnection(values); });
```

## 多条记录

```xml
<CollectionEditor name="servers" displayfield="name">
    <SchemaField key="name" label="名称" required="true"/>
    <SchemaField key="enabled" label="启用" type="bool" defaultvalue="true"/>
    <SchemaField key="kind" label="类型" type="enum" options="primary=主机|backup=备机"/>
</CollectionEditor>
```

`CollectionEditor::Load` 接受 `std::vector<ui::FormRecord>`。`displayfield` 决定切换记录时显示的名字，允许重名。缺少名字的行显示序号。工具栏可新增、复制、删除、上移、下移。对应 API 是 `AddRecord`、`DuplicateRecord`、`RemoveRecord`、`MoveRecord(偏移量)`。宿主也可调用 `SelectRecord(从零开始的下标)`。

切换行会暂存编辑。复制保留原行全部字段，包括宿主添加的额外键。如果记录需要唯一业务 ID，应在保存前分配或通过校验检查。集合的 `Save` 检查所有行，遇到第一条错误时切换到该行并显示原因。成功后整体提交并触发 `AttachSaved`。`Cancel` 同时还原顺序、增删与字段编辑。可通过 `GetForm()->SetValidator(...)` 注册记录校验器。

## 文件拖入与浏览

```xml
<FileDropZone name="importFiles" extensions=".json;.xml" maxfiles="8" buttontext="选择配置文件"/>
```

```cpp
auto* drop = dynamic_cast<ui::FileDropZone*>(window->FindControl(L"importFiles"));
if (drop) {
    drop->AttachFiles([this](const ui::FileDropZone::Paths& files) { ImportFiles(files); });
}
```

拖入区在所属 HWND 上注册 Windows OLE `IDropTarget`。同一窗口的多个拖入区共享注册，根据窗口实际命中的控件及其祖先决定接收区。进入时预览文件数量或拒绝原因，离开时恢复先前提示。接收 CF_HDROP 的 Unicode 文件路径并报告复制语义。控件只通知宿主所选文件，文件内容由宿主读取。

浏览按钮调用原生多文件对话框。`maxfiles="1"` 改用单选，默认 `0` 表示无数量上限。`extensions` 按分号分隔，忽略大小写，留空表示接受任意扩展名。浏览、OLE 拖入和程序调用 `SubmitPaths` 共用整批验证。遇到目录、缺失文件、类型或数量不符时保留上次成功的文件，`GetFeedback` 提供原因。每次成功提交触发一次 `AttachFiles`。

Windows 每个 HWND 只能注册一个 OLE 目标。已经自行调用 `RegisterDragDrop` 的宿主可在自己的 IDropTarget 实现中，通过 `AcquireWindowDropTarget()` 取得共享目标，把 DragEnter、DragOver、DragLeave、Drop 的数据对象、屏幕坐标和效果转发给它。按 COM 约定在用完时调用 `Release()`。`IsDropRegistered()` 可检查自动注册是否成功。拖放与 UI 控件须在 OLE STA 界面线程使用。

## 验证

`tests/wpf_editors.cpp` 从 XML 创建真实窗口，覆盖稳定键、条件字段、整批保存与取消、两个拖入区的 OLE 路由、过滤及销毁后的 COM 生命周期。设置 `NIM_TEST_PICKER_DIALOGS=1` 后还会在测试桌面检查原生文件对话框的确认和取消。
