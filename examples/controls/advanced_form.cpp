#include "stdafx.h"
#include "advanced_form.h"
#include "studio_controls.h"

namespace {
const int kTaskCount = 10000;
const wchar_t* const kTaskTitles[] = {
    L"梳理登录与账号恢复流程", L"调整消息中心的未读提示", L"核对本期发布清单",
    L"更新设置页交互规范", L"完善离线数据同步", L"补充报表导出选项",
    L"校对快捷键与菜单文案", L"优化附件上传进度", L"复核成员权限设置",
    L"适配高分屏图标", L"整理通知分组规则", L"验证数据迁移流程"
};
const wchar_t* const kStates[] = { L"进行中", L"待处理", L"已完成" };

class AdvancedForm : public ui::WindowImplBase {
public:
    std::wstring GetSkinFolder() override { return L"controls"; }
    std::wstring GetSkinFile() override { return L"advanced.xml"; }
    std::wstring GetWindowClassName() const override { return L"AdvancedControls"; }

    void InitWindow() override
    {
        grid_ = static_cast<ui::DataGrid*>(FindControl(L"tasks"));
        project_ = static_cast<ui::SearchComboBox*>(FindControl(L"project"));
        date_ = static_cast<ui::DatePicker*>(FindControl(L"deadline"));
        calendar_ = static_cast<ui::Calendar*>(FindControl(L"calendar"));
        InitDiagnostics();
        gallery::BindFilterFold(this,L"fold_filters",L"form",137,filter_motion_);
        auto reset = static_cast<ui::Button*>(FindControl(L"reset_filters"));

        SYSTEMTIME now;
        ::GetLocalTime(&now);
        for (int day = 1; day <= 28; ++day)
            dates_.push_back(nbase::StringPrintf(L"%04d-%02d-%02d", now.wYear, now.wMonth, day));
        date_->SetValue(dates_.back(), false);
        calendar_->SetValue(date_->GetValue(), false);
        static_cast<ui::DatePicker*>(FindControl(L"reminder"))->SetValue(
            nbase::StringPrintf(L"%04d-%02d-%02d 09:30:00", now.wYear, now.wMonth, now.wDay), false);

        grid_->SetCellPresentation([](int, int column, const std::wstring& text) -> ui::DataGrid::CellStyle {
            if (column == 0 || column == 2) return {0xff657771, 0};
            if (column != 3) return {};
            if (text == kStates[0]) return {0xff175d52, 0xffdcf0e9};
            if (text == kStates[1]) return {0xff875519, 0xfffbefd9};
            return {0xff53666e, 0xffe9eef0};
        });
        project_->AttachSelect([this](ui::EventArgs*) { RefreshTasks(); return true; });
        date_->AttachValueChange([this](ui::EventArgs*) {
            calendar_->SetValue(date_->GetValue(), false);
            RefreshTasks();
            return true;
        });
        calendar_->AttachSelect([this](ui::EventArgs*) {
            date_->SetValue(calendar_->GetValue());
            return true;
        });
        reset->AttachClick([this](ui::EventArgs*) {
            project_->SelectItem(0, false);
            date_->SetValue(L"", false);
            calendar_->SetValue(dates_.back(), false);
            calendar_->SetValue(L"", false);
            RefreshTasks();
            return true;
        });
        RefreshTasks();
    }

private:
    void InitDiagnostics()
    {
        auto* tree = static_cast<ui::TreeGrid*>(FindControl(L"inspect_tree"));
        auto* log = static_cast<ui::LogView*>(FindControl(L"inspect_log"));
        tree->SetNodes({
            {L"workspace", L"", {L"任务工作台", L"运行中"}, true},
            {L"source", L"workspace", {L"数据源", L"就绪"}, false},
            {L"view", L"workspace", {L"视图", L"就绪"}, false}
        });
        log->AppendBatch({{ui::LogView::Level::Info, L"任务工作台已就绪"}});
        static_cast<ui::RichTextBlock*>(FindControl(L"inspect_hint"))->SetLinkCallback(
            [tree](const std::wstring& key) { tree->SelectNode(key); });
        static_cast<ui::Button*>(FindControl(L"inspect_refresh"))->AttachClick([tree, log](ui::EventArgs*) {
            tree->SetExpanded(L"workspace", true);
            log->AppendBatch({{ui::LogView::Level::Info, L"数据源就绪"}, {ui::LogView::Level::Info, L"视图就绪"}});
            return true;
        });
        static_cast<ui::Button*>(FindControl(L"inspect_copy"))->AttachClick([log](ui::EventArgs*) { return log->CopyAllToClipboard(); });
        static_cast<ui::Button*>(FindControl(L"inspect_clear"))->AttachClick([log](ui::EventArgs*) { log->Clear(); return true; });
    }

    const std::wstring& DueDate(int task) const { return dates_[task % dates_.size()]; }

    void RefreshTasks()
    {
        int project = project_->GetCurSel();
        const std::wstring cutoff = date_->GetValue();
        visible_.clear();
        for (int task = 0; task < kTaskCount; ++task) {
            if (project > 0 && task % 3 + 1 != project) continue;
            if (cutoff.empty() || DueDate(task) <= cutoff) visible_.push_back(task);
        }
        grid_->SetVirtualRows(static_cast<int>(visible_.size()), [this](int row, int column) -> std::wstring {
            int task = visible_[row];
            switch (column) {
            case 0: return nbase::StringPrintf(L"T-%05d", task + 1);
            case 1: return kTaskTitles[task % _countof(kTaskTitles)];
            case 2: return DueDate(task);
            default: return kStates[(task % 5 + task / 5) % _countof(kStates)];
            }
        });
        const auto& projects = project_->GetItems();
        static_cast<ui::Label*>(FindControl(L"project_title"))->SetText(projects[project > 0 ? project : 0]);
        std::wstring count = std::to_wstring(visible_.size());
        if (count.size() > 3) count.insert(count.size() - 3, L",");
        static_cast<ui::Label*>(FindControl(L"task_count"))->SetText(count + L" 项任务");
        FindControl(L"empty_tasks")->SetVisible(visible_.empty());
        FindControl(L"reset_filters")->SetEnabled(project > 0 || !cutoff.empty());
    }

    ui::MotionTimeline filter_motion_;
    ui::DataGrid* grid_;
    ui::SearchComboBox* project_;
    ui::DatePicker* date_;
    ui::Calendar* calendar_;
    std::vector<std::wstring> dates_;
    std::vector<int> visible_;
};
}

ui::WindowImplBase* CreateAdvancedForm()
{
    return new AdvancedForm;
}
