# 页面值、集合与命令

在窗口的 `InitWindow()` 中创建绑定，把 `PageChanges`、页面数据、各绑定和命令依次声明为窗口成员。C++ 按声明的逆序析构成员，关闭页面时即可解除订阅。工作线程收集数据后由宿主切换到 UI 线程再更新。Controls 的“配置工作台”把虚拟表格的一次提交同时反映到记录和日志。[完整页面](../examples/controls/wpf_workspace.cpp) · [接口](../ui_components/page_binding/page_binding.h)

| WPF 用法 | Duilib 写法 | 时机 |
| --- | --- | --- |
| 属性变化 | 模型成功写入后调用 `changes.Notify(L"name")`。订阅者可持有 `changes.Subscribe(key, callback)` 返回的 token | 空键接收整个批次，指定键仅接收匹配的变化。释放 token 解除订阅 |
| TextBox 双向绑定 | 构造 `PageTextBinding(changes, key, edit, mode, read, write)`，读函数返回字符串，写函数成功后返回 true | `Input` 随文字变化提交，`LostFocus` 失焦提交，`Explicit` 等待调用 `Commit()` |
| ObservableCollection | `PageList<T>::Append(batch)`、`Update(index, value)`、`Erase(first, count)`、`Reset(items)` | 每次操作在底层数据写入后发送一次带类型、起始索引和数量的通知 |
| 已有数据模型 | 模型直接调用 `PageChanges::Publish({{key, kind, first, count}, ...})` | 同一批按顺序交付。处理期间发布的下一批在当前批交付完后再通知 |
| ICommand | `PageCommand(changes, canExecute, execute)`，用 `Bind(button)` 共享按钮状态，宿主快捷键调用 `TryExecute()` | 模型变化会重算按钮启用状态。执行前再次检查条件，执行期间阻止重入 |

```cpp
// 窗口类成员，按此顺序声明。
ui::PageChanges changes_;
std::wstring modelName_;
std::unique_ptr<ui::PageTextBinding> name_;
std::unique_ptr<ui::PageCommand> save_;

void InitWindow() override {
    auto* edit = static_cast<ui::RichEdit*>(FindControl(L"name"));
    auto* button = static_cast<ui::Button*>(FindControl(L"save"));
    name_.reset(new ui::PageTextBinding(changes_, L"name", *edit,
        ui::PageTextBinding::Mode::Explicit, [this] { return modelName_; },
        [this](const std::wstring& draft) {
            if (draft.empty()) return false;
            modelName_ = draft;
            changes_.Notify(L"name");
            return true;
        }, [this] { if (save_) save_->Refresh(); }));
    save_.reset(new ui::PageCommand(changes_,
        [this, edit] { return name_->IsDirty() && !name_->HasConflict() && !edit->GetText().empty(); },
        [this] { name_->Commit(); }));
    save_->Bind(*button);
}
```

保存成功后，绑定重新读取模型的规范值。失败时保留草稿供用户修正。未提交期间发生外部修改时，`HasConflict()` 和 `Commit()` 的返回值可用于显示冲突。`Cancel()` 丢弃草稿并重新读取当前模型。需要随输入更新“保存”按钮时，在构造绑定时提供 `draftChanged` 回调，在其中调用命令的 `Refresh()`。

集合的索引代表变化发生时的源顺序。通知交付期间 PageList 的写操作返回 false，让同批所有订阅者都能读取同一源范围。需要继续改动集合时，将后续写入投递到下一次 UI 消息。表格排序、筛选和换列后应使用 `CellContext::sourceRow` 和源列编号。业务异步更新或删除记录时，使用业务稳定键重新定位。多个发布者共用页面时，将关联更新整合成一批，再刷新受影响的视图。[绑定回归](../tests/wpf_binding.cpp) · [虚拟表格模板](WPF-GRID.md)
