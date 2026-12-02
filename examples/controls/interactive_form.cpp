#include "stdafx.h"
#include "interactive_form.h"
#include "task_wizard.h"
#include "ui_components/advanced_controls.h"
#include <vector>

namespace {

struct TaskItem {
    std::wstring id;
    std::wstring title;
    std::wstring hours;
    std::wstring status;
    std::wstring defaultTitle;
    std::wstring defaultHours;
    std::wstring defaultStatus;
};

const wchar_t* CheckStateText(ui::TreeCheckState state)
{
    switch (state) {
    case ui::TreeCheckState::Checked: return L"已选";
    case ui::TreeCheckState::Indeterminate: return L"半选";
    default: return L"未选";
    }
}

class InteractiveForm : public ui::WindowImplBase {
public:
    std::wstring GetSkinFolder() override { return L"controls"; }
    std::wstring GetSkinFile() override { return L"interactive.xml"; }
    std::wstring GetWindowClassName() const override { return L"InteractiveControls"; }

    void InitWindow() override
    {
        tree_ = static_cast<ui::TreeView*>(FindControl(L"module_tree"));
        tree_summary_ = static_cast<ui::Label*>(FindControl(L"tree_summary"));
        tree_detail_ = static_cast<ui::Label*>(FindControl(L"tree_state_detail"));
        spin_qty_ = static_cast<ui::SpinBox*>(FindControl(L"spin_qty"));
        spin_scale_ = static_cast<ui::SpinBox*>(FindControl(L"spin_scale"));
        spin_offset_ = static_cast<ui::SpinBox*>(FindControl(L"spin_offset"));
        spin_summary_ = static_cast<ui::Label*>(FindControl(L"spin_summary"));
        grid_ = static_cast<ui::DataGrid*>(FindControl(L"edit_grid"));
        pager_ = static_cast<ui::Pager*>(FindControl(L"grid_pager"));
        create_ = static_cast<ui::SplitButton*>(FindControl(L"grid_add_row"));
        query_ = static_cast<ui::SearchBox*>(FindControl(L"grid_query"));
        status_ = static_cast<ui::Label*>(FindControl(L"ix_status"));

        notifications_ = static_cast<ui::NotificationHost*>(FindControl(L"task_notifications"));
        dialogs_ = static_cast<ui::DialogService*>(FindControl(L"task_dialogs"));
        drawer_ = static_cast<ui::Drawer*>(FindControl(L"task_drawer"));
        static_cast<ui::Button*>(FindControl(L"details_close"))->AttachClick([this](ui::EventArgs*) {
            drawer_->Close();
            return true;
        });
        static_cast<ui::Button*>(FindControl(L"grid_details"))->AttachClick([this](ui::EventArgs*) {
            if (grid_->GetSelectedRowCount() == 1) ShowDetails(tasks_[grid_->GetFirstSelectedRow()]);
            return true;
        });

        InitTree();
        InitSpinBoxes();
        InitGrid();
        SetStatus(L"编号列已冻结。拖动表头换序，双击编辑，Shift+单击扩选，Ctrl+C 复制到 Excel。");
    }

private:
    void SetStatus(const std::wstring& message)
    {
        if (status_) status_->SetText(message);
    }

    void ShowDetails(const TaskItem& task)
    {
        static_cast<ui::Label*>(FindControl(L"detail_id"))->SetText(task.id);
        static_cast<ui::Label*>(FindControl(L"detail_title"))->SetText(task.title);
        static_cast<ui::Label*>(FindControl(L"detail_hours"))->SetText(L"工时  " + task.hours + L" h");
        static_cast<ui::Label*>(FindControl(L"detail_status"))->SetText(L"状态  " + task.status);
        drawer_->Open();
    }

    void NotifyTask(const std::wstring& message, const std::wstring& id)
    {
        notifications_->Show(message, ui::InfoBar::Severity::Success, L"查看", [this, id]() {
            for (const auto& task : tasks_) {
                if (task.id == id) {
                    ShowDetails(task);
                    return;
                }
            }
            notifications_->Show(L"该任务已删除。", ui::InfoBar::Severity::Info);
        });
    }

    int CountLeafNodes(ui::TreeNode* node) const
    {
        int count = 0;
        for (size_t i = 0; i < node->GetChildNodeCount(); ++i) {
            ui::TreeNode* child = node->GetChildNode(i);
            if (child->GetChildNodeCount() == 0) ++count;
            else count += CountLeafNodes(child);
        }
        return count;
    }

    void UpdateTreeSummary(ui::TreeNode* changed = nullptr)
    {
        const int totalLeaves = CountLeafNodes(tree_->GetRootNode());
        const int checkedLeaves = static_cast<int>(tree_->GetCheckedNodes(true).size());
        tree_summary_->SetText(nbase::StringPrintf(L"已选 %d / %d 项", checkedLeaves, totalLeaves));

        auto* core = dynamic_cast<ui::TreeNode*>(FindControl(L"group_core"));
        auto* data = dynamic_cast<ui::TreeNode*>(FindControl(L"group_data"));
        auto* theme = dynamic_cast<ui::TreeNode*>(FindControl(L"group_theme"));
        if (core && data && theme) {
            tree_detail_->SetText(nbase::StringPrintf(
                L"分组状态：基础[%ls] · 数据[%ls] · 主题[%ls]",
                CheckStateText(core->GetCheckState()),
                CheckStateText(data->GetCheckState()),
                CheckStateText(theme->GetCheckState())));
        }
        if (changed) {
            SetStatus(nbase::StringPrintf(L"树节点“%ls”切换为【%ls】，当前已选 %d / %d 项。",
                changed->GetText().c_str(), CheckStateText(changed->GetCheckState()),
                checkedLeaves, totalLeaves));
        }
    }

    void InitTree()
    {
        tree_->AttachCheckChange([this](ui::EventArgs* args) {
            auto* node = reinterpret_cast<ui::TreeNode*>(args->lParam);
            UpdateTreeSummary(node);
            return true;
        });
        static_cast<ui::Button*>(FindControl(L"tree_check_all"))->AttachClick([this](ui::EventArgs*) {
            tree_->SetAllChecked(true);
            UpdateTreeSummary();
            SetStatus(L"已全选所有树节点。");
            return true;
        });
        static_cast<ui::Button*>(FindControl(L"tree_clear_all"))->AttachClick([this](ui::EventArgs*) {
            tree_->SetAllChecked(false);
            UpdateTreeSummary();
            SetStatus(L"已清空所有树节点勾选。");
            return true;
        });
        static_cast<ui::Button*>(FindControl(L"tree_expand_all"))->AttachClick([this](ui::EventArgs*) {
            tree_->ExpandAll(true);
            return true;
        });
        static_cast<ui::Button*>(FindControl(L"tree_collapse_all"))->AttachClick([this](ui::EventArgs*) {
            tree_->ExpandAll(false);
            return true;
        });
        UpdateTreeSummary();
    }

    void UpdateSpinSummary(bool logStatus)
    {
        std::wstring summary = nbase::StringPrintf(
            L"数量 %d 件 · 缩放 %.2fx · 偏移 %d px",
            spin_qty_->GetIntValue(), spin_scale_->GetValue(), spin_offset_->GetIntValue());
        spin_summary_->SetText(summary);
        if (logStatus) {
            SetStatus(L"微调框已更新：" + summary);
        }
    }

    void InitSpinBoxes()
    {
        auto onSpin = [this](ui::EventArgs*) {
            UpdateSpinSummary(true);
            return true;
        };
        spin_qty_->AttachValueChange(onSpin);
        spin_scale_->AttachValueChange(onSpin);
        spin_offset_->AttachValueChange(onSpin);
        UpdateSpinSummary(false);
    }

    void RefreshGrid()
    {
        grid_->SetVirtualRows(static_cast<int>(tasks_.size()), [this](int row, int col) -> std::wstring {
            const auto& item = tasks_[row];
            switch (col) {
            case 0: return item.id;
            case 1: return item.title;
            case 2: return item.hours;
            case 3: return item.status;
            default: return L"重置";
            }
        });
    }

    void UpdateGridCommands()
    {
        const auto selected = grid_->GetSelectedRowCount();
        create_->SetCommandEnabled(L"duplicate", selected == 1);
        FindControl(L"grid_total_hours")->SetEnabled(!tasks_.empty());
        FindControl(L"grid_details")->SetEnabled(selected == 1);
        FindControl(L"grid_edit_row")->SetEnabled(selected == 1);
        FindControl(L"grid_delete_rows")->SetEnabled(selected > 0);
        FindControl(L"grid_copy")->SetEnabled(selected > 0);
        auto empty = static_cast<ui::Label*>(FindControl(L"grid_empty"));
        empty->SetVisible(grid_->GetRowCount() == 0);
        const int total = grid_->GetSourceRowCount(), matched = grid_->GetFilteredRowCount();
        if (matched == 0) empty->SetText(total ? L"没有符合条件的任务" : L"暂无任务，点击“新增”创建");
        static_cast<ui::Label*>(FindControl(L"grid_count"))->SetText(grid_->GetFilterText().empty()
            ? nbase::StringPrintf(L"共 %d 项", total)
            : nbase::StringPrintf(L"匹配 %d / %d 项", matched, total));
        pager_->SetState(matched, grid_->GetPage(), grid_->GetPageSize());
    }

    bool AddTask(const TaskWizardDraft& draft, bool editTitle)
    {
        const std::wstring id = nbase::StringPrintf(L"E-%03d", next_id_);
        const int source = grid_->AppendRow({id, draft.title, draft.hours, draft.status});
        if (source < 0) return false;
        ++next_id_;
        NotifyTask(L"已新增 " + id, id);
        if (!grid_->ShowSourceRow(source)) {
            query_->Clear();
            grid_->ShowSourceRow(source);
        }
        const int display = grid_->GetDisplayRow(source);
        grid_->SelectRow(display);
        if (editTitle) grid_->BeginEdit(display, 1);
        UpdateGridCommands();
        SetStatus(nbase::StringPrintf(L"已新增 %ls，位于第 %d 页。", id.c_str(), grid_->GetPage()));
        return true;
    }

    void ConfirmDelete()
    {
        // Source indices shift after deletion. Keep the identities that the user confirmed.
        std::set<std::wstring> ids;
        for (size_t row = 0; row < tasks_.size(); ++row)
            if (grid_->IsSourceRowSelected(static_cast<int>(row))) ids.insert(tasks_[row].id);
        if (ids.empty()) return;
        const std::wstring prompt = L"删除选中的 " + std::to_wstring(ids.size()) + L" 项任务？";
        dialogs_->Confirm(L"删除任务", prompt, [this, ids](bool confirmed) {
            if (!confirmed) return;
            std::set<int> rows;
            for (size_t row = 0; row < tasks_.size(); ++row) {
                if (ids.count(tasks_[row].id)) rows.insert(static_cast<int>(row));
            }
            if (!rows.empty() && grid_->RemoveRows(rows)) {
                UpdateGridCommands();
                const std::wstring message = L"已删除 " + std::to_wstring(rows.size()) + L" 项任务。";
                notifications_->Show(message, ui::InfoBar::Severity::Success);
                SetStatus(message);
            }
        });
    }

    void CreateNamedTask()
    {
        dialogs_->Input(L"新建任务", L"任务名称", L"", [this](bool accepted, const std::wstring& title) {
            if (accepted) AddTask({nbase::StringTrim(title.c_str()), L"2.0", L"待处理"}, false);
        }, TaskWizardDraft::ValidateTitle);
    }

    void TotalHours()
    {
        if (stats_timer_.HasUsed() || tasks_.empty()) return;
        if (grid_->IsEditing() && !grid_->CommitEdit()) return;

        stats_row_ = 0;
        total_hours_ = 0;
        const auto pending = stats_timer_.GetWeakFlag();
        const auto id = dialogs_->Progress(L"统计工时", L"正在汇总所有任务的工时…", [this](bool completed) {
            stats_timer_.Cancel();
            if (completed) {
                const auto message = nbase::StringPrintf(L"%u 项任务，合计 %.1f 小时。",
                    static_cast<unsigned>(stats_row_), total_hours_);
                notifications_->Show(message);
                SetStatus(message);
            } else {
                SetStatus(L"已取消工时统计。");
            }
        });
        if (pending.expired()) return;
        if (!id) {
            stats_timer_.Cancel();
            return;
        }
        // Read a bounded batch per tick, leaving the UI thread available for cancellation.
        ui::TimerManager::GetInstance()->AddCancelableTimer(pending, [this, id]() {
            const size_t end = (std::min)(tasks_.size(), stats_row_ + 128);
            while (stats_row_ < end) {
                total_hours_ += wcstod(tasks_[stats_row_].hours.c_str(), nullptr);
                ++stats_row_;
            }
            if (stats_row_ >= tasks_.size()) dialogs_->CompleteProgress(id);
            else dialogs_->UpdateProgress(id, static_cast<int>(100.0 * stats_row_ / tasks_.size()));
        }, 16, ui::TimerManager::REPEAT_FOREVER);
    }

    void InitGrid()
    {
        const struct { const wchar_t* title; const wchar_t* hours; const wchar_t* status; } seeds[] = {
            { L"三态树勾选与半选联动", L"6.0", L"进行中" },
            { L"数值微调框精度与长按", L"4.5", L"已完成" },
            { L"表格单元格行内文本编辑", L"8.0", L"进行中" },
            { L"表格下拉选项与状态胶囊", L"5.0", L"待处理" },
            { L"表格输入校验与错误提示", L"3.5", L"进行中" },
            { L"XML 主题皮肤热校验", L"2.0", L"已完成" },
            { L"高分屏矢量图标渲染", L"4.0", L"已暂停" },
            { L"键盘导航与 Tab 切格", L"3.0", L"待处理" },
        };
        for (size_t i = 0; i < _countof(seeds); ++i) {
            tasks_.push_back({
                nbase::StringPrintf(L"E-%03d", static_cast<int>(i + 1)),
                seeds[i].title, seeds[i].hours, seeds[i].status,
                seeds[i].title, seeds[i].hours, seeds[i].status
            });
        }

        grid_->SetCellPresentation([](int, int col, const std::wstring& text) -> ui::DataGrid::CellStyle {
            if (col == 0 || col == 2) return { 0xff657771, 0 };
            if (col != 3) return {};
            if (text == L"进行中") return { 0xff175d52, 0xffdcf0e9 };
            if (text == L"待处理") return { 0xff875519, 0xfffbefd9 };
            if (text == L"已完成") return { 0xff25598b, 0xffeaf2fc };
            return { 0xff973d31, 0xfffbeae7 };
        });

        grid_->SetCellValidator([](int, int col, const std::wstring& value) -> std::wstring {
            if (col == 1) return TaskWizardDraft::ValidateTitle(value);
            if (col == 2) return TaskWizardDraft::ValidateHours(value);
            return {};
        });

        grid_->SetCellCommitCallback([this](int sourceRow, int col, const std::wstring& newValue) -> bool {
            if (sourceRow < 0 || sourceRow >= static_cast<int>(tasks_.size())) return false;
            auto& item = tasks_[sourceRow];
            if (col == 1) {
                item.title = nbase::StringTrim(newValue.c_str());
            }
            else if (col == 2) {
                const double h = wcstod(newValue.c_str(), nullptr);
                item.hours = nbase::StringPrintf(L"%.1f", h);
            }
            else if (col == 3) {
                item.status = newValue;
            }
            NotifyTask(L"已更新 " + item.id, item.id);
            SetStatus(nbase::StringPrintf(L"已更新 %ls：任务“%ls”，工时 %ls h，状态【%ls】。",
                item.id.c_str(), item.title.c_str(), item.hours.c_str(), item.status.c_str()));
            return true;
        });

        grid_->SetCellActionCallback([this](int sourceRow, int) {
            if (sourceRow < 0 || sourceRow >= static_cast<int>(tasks_.size())) return;
            auto& item = tasks_[sourceRow];
            item.title = item.defaultTitle;
            item.hours = item.defaultHours;
            item.status = item.defaultStatus;
            grid_->RefreshView();
            UpdateGridCommands();
            NotifyTask(L"已重置 " + item.id, item.id);
            SetStatus(nbase::StringPrintf(L"已重置 %ls 为默认内容。", item.id.c_str()));
        });

        RefreshGrid();
        grid_->SetPage(1, pager_->GetPageSize());
        next_id_ = static_cast<int>(tasks_.size()) + 1;
        grid_->SetVirtualRowMutators([this](const ui::DataGrid::Row& row) {
            if (row.size() != 4) return false;
            tasks_.push_back({row[0], row[1], row[2], row[3], row[1], row[2], row[3]});
            return true;
        }, [this](const std::set<int>& rows) {
            for (auto it = rows.rbegin(); it != rows.rend(); ++it) tasks_.erase(tasks_.begin() + *it);
            return true;
        });
        query_->AttachQueryChange([this](ui::EventArgs*) {
            if (!grid_->SetFilterText(query_->GetText())) query_->SetText(grid_->GetFilterText(), false);
            UpdateGridCommands();
            return true;
        });
        pager_->SetPageRequest([this](int page, int pageSize) {
            const bool changed = grid_->SetPage(page, pageSize);
            UpdateGridCommands();
            return changed;
        });
        grid_->AttachSort([this](int, bool) { UpdateGridCommands(); });
        grid_->AttachSelect([this](ui::EventArgs*) { UpdateGridCommands(); return true; });
        grid_->AttachCellEdit([this](ui::EventArgs*) { UpdateGridCommands(); return true; });
        create_->AttachClick([this](ui::EventArgs*) {
            AddTask({nbase::StringPrintf(L"新建配置项 %d", next_id_), L"2.0", L"待处理"}, true);
            return true;
        });
        create_->SetCommandCallback([this](const std::wstring& key) {
            if (key == L"named") {
                CreateNamedTask();
            } else if (key == L"wizard") {
                const auto alive = GetWeakFlag();
                ShowTaskWizard(m_hWnd, [this, alive](const TaskWizardDraft& draft) {
                    return !alive.expired() && AddTask(draft, false);
                });
            } else if (key == L"duplicate" && grid_->GetSelectedRowCount() == 1) {
                const auto& item = tasks_[grid_->GetFirstSelectedRow()];
                AddTask({item.title, item.hours, item.status}, true);
            }
        });
        static_cast<ui::Button*>(FindControl(L"grid_copy"))->AttachClick([this](ui::EventArgs*) {
            if (grid_->IsEditing() && !grid_->CommitEdit()) {
                grid_->GetActiveEditor()->SetFocus();
                SetStatus(L"请先修正当前单元格，再复制选区。");
            } else if (grid_->CopySelectionToClipboard()) {
                SetStatus(L"已复制选区，可在 Excel 中按 Ctrl+V 粘贴。");
            } else {
                SetStatus(L"复制未完成，请检查选区后重试。");
            }
            return true;
        });
        static_cast<ui::Button*>(FindControl(L"grid_edit_row"))->AttachClick([this](ui::EventArgs*) {
            if (grid_->GetSelectedRowCount() == 1)
                grid_->BeginEdit(grid_->GetDisplayRow(grid_->GetFirstSelectedRow()), 1);
            return true;
        });
        static_cast<ui::Button*>(FindControl(L"grid_delete_rows"))->AttachClick([this](ui::EventArgs*) {
            ConfirmDelete();
            return true;
        });
        static_cast<ui::Button*>(FindControl(L"grid_total_hours"))->AttachClick([this](ui::EventArgs*) {
            TotalHours();
            return true;
        });
        UpdateGridCommands();
    }

    ui::TreeView* tree_ = nullptr;
    ui::Label* tree_summary_ = nullptr;
    ui::Label* tree_detail_ = nullptr;
    ui::SpinBox* spin_qty_ = nullptr;
    ui::SpinBox* spin_scale_ = nullptr;
    ui::SpinBox* spin_offset_ = nullptr;
    ui::Label* spin_summary_ = nullptr;
    ui::NotificationHost* notifications_ = nullptr;
    ui::DialogService* dialogs_ = nullptr;
    nbase::WeakCallbackFlag stats_timer_;
    size_t stats_row_ = 0;
    double total_hours_ = 0;
    ui::Drawer* drawer_ = nullptr;
    ui::DataGrid* grid_ = nullptr;
    ui::Pager* pager_ = nullptr;
    ui::SplitButton* create_ = nullptr;
    ui::SearchBox* query_ = nullptr;
    ui::Label* status_ = nullptr;
    std::vector<TaskItem> tasks_;
    int next_id_ = 1;
};

} // namespace

void ShowInteractiveForm(HWND parent)
{
    auto* window = new InteractiveForm;
    if (window->Create(parent, L"树勾选 · 数值微调 · 可编辑表格", WS_OVERLAPPEDWINDOW, 0)) {
        window->CenterWindow();
        window->ShowWindow();
    }
}
