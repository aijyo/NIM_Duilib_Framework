#include "stdafx.h"
#include "wpf_workspace.h"
#include "studio_controls.h"
#include "ui_components/advanced_controls.h"
#include "ui_components/accessibility/accessible_window.h"

namespace {
class WpfWorkspace : public ui::WindowImplBase {
public:
    std::wstring GetWindowClassName() const override { return L"NimWpfWorkspace"; }
    std::wstring GetSkinFolder() override { return L"controls"; }
    std::wstring GetSkinFile() override { return L"wpf_workspace.xml"; }

    void InitWindow() override {
        auto grid = static_cast<ui::DataGrid*>(FindControl(L"commands"));
        auto log = static_cast<ui::LogView*>(FindControl(L"log"));
        auto status = static_cast<ui::Label*>(FindControl(L"status"));
        auto filter = static_cast<ui::RichEdit*>(FindControl(L"filter"));
        auto profile = static_cast<ui::RichEdit*>(FindControl(L"profile"));
        auto groups = static_cast<ui::CollectionEditor*>(FindControl(L"groups"));
        auto files = static_cast<ui::FileDropZone*>(FindControl(L"files"));
        auto* tour = static_cast<gallery::GuideLayer*>(FindControl(L"tour_layer"));
        auto startTour = [this, tour, grid, filter]() {
            static_cast<ui::TabView*>(FindControl(L"pages"))->SelectItem(0);
            tour->Start({{grid, L"查看可用命令"}, {filter, L"在这里筛选命令"}, {FindControl(L"save"), L"更改后保存名称"}});
        };
        static_cast<ui::Button*>(FindControl(L"tour"))->AttachClick([startTour](ui::EventArgs*) { startTour(); return true; });
        startTour();
        accessibility_.reset(new ui::AccessibleWindow(*this));
        accessibility_->Add(*FindControl(L"closebtn"), L"关闭配置工作台", ROLE_SYSTEM_PUSHBUTTON, L"关闭");
        accessibility_->Add(*FindControl(L"help"), L"编辑说明", ROLE_SYSTEM_PUSHBUTTON, L"显示说明");
        accessibility_->Add(*filter, L"筛选命令", ROLE_SYSTEM_TEXT);
        accessibility_->Add(*profile, L"方案名称", ROLE_SYSTEM_TEXT);
        accessibility_->Add(*FindControl(L"save"), L"保存方案名称", ROLE_SYSTEM_PUSHBUTTON, L"保存");
        accessibility_->Add(*FindControl(L"cancel"), L"撤销名称修改", ROLE_SYSTEM_PUSHBUTTON, L"撤销");
        auto tip = static_cast<ui::RichToolTip*>(FindControl(L"edit_tip"));
        static_cast<ui::Button*>(FindControl(L"help"))->AttachClick([tip](ui::EventArgs*) {
            tip->ShowForTarget();
            return true;
        });
        entries_.Reset({
            {L"true", L"打开工作区", L"Ctrl+O", L"工作区"},
            {L"true", L"保存当前配置", L"Ctrl+S", L"配置"},
            {L"false", L"重新载入规则", L"F5", L"配置"},
            {L"true", L"显示诊断日志", L"Ctrl+L", L"诊断"}
        });
        grid->SetVirtualRows(static_cast<int>(entries_.Items().size()), [this](int row, int col) {
            return entries_.Items().at(row).at(col);
        });
        grid->SetVirtualRowMutators([this](const ui::DataGrid::Row& row) { return entries_.Append({row}); }, {});
        static_cast<ui::Button*>(FindControl(L"add_command"))->AttachClick([grid](ui::EventArgs*) {
            grid->AppendRow({L"false", L"新命令", L"", L"工作区"});
            return true;
        });
        ui::DataGrid::CellTemplate title;
        title.icon = [this](const ui::DataGrid::CellContext&) {
            auto version = ui::GlobalManager::GetSkinVersion();
            if (!icon_ || iconVersion_ != version) {
                icon_ = ui::GlobalManager::GetImage(ui::GlobalManager::GetResourcePath() + L"controls\\logo_18x18.png");
                iconVersion_ = version;
            }
            return icon_;
        };
        title.toolTip = [this](const ui::DataGrid::CellContext& cell) {
            const auto& entry = entries_.Items().at(cell.sourceRow);
            return entry[3] + L" · " + entry[1] + L"  " + entry[2];
        };
        grid->SetColumnTemplate(1, std::move(title));
        grid->SetCellCommitCallback([this](int row, int col, const std::wstring& value) {
            if (col == 1 && value.empty()) return false;
            auto entry = entries_.Items().at(row);
            entry.at(col) = value;
            return entries_.Update(row, std::move(entry));
        });
        logUpdates_ = changes_.Subscribe(L"commands", [this, log](const ui::PageChanges::Batch& batch) {
            std::vector<ui::LogView::Entry> messages;
            for (const auto& change : batch) {
                if (change.kind == ui::PageChanges::Kind::Insert)
                    messages.push_back({ui::LogView::Level::Info, L"已添加命令 · " + std::to_wstring(change.count) + L" 项"});
                else if (change.kind == ui::PageChanges::Kind::Update)
                    messages.push_back({ui::LogView::Level::Info, L"已更新 · " + entries_.Items()[change.first][1]});
            }
            log->AppendBatch(std::move(messages));
        });
        using Binding = ui::PageTextBinding;
        filterBinding_.reset(new Binding(changes_, L"filter", *filter, Binding::Mode::Input,
            [this]() { return query_; }, [this, grid](const std::wstring& value) {
                if (!grid->SetFilterText(value)) return false;
                query_ = value;
                changes_.Notify(L"filter");
                return true;
            }));
        profileBinding_.reset(new Binding(changes_, L"profile", *profile, Binding::Mode::Explicit,
            [this]() { return profile_; }, [this, status](const std::wstring& value) {
                if (value.empty()) return false;
                profile_ = value;
                status->SetText(L"当前方案 · " + profile_);
                changes_.Notify(L"profile");
                return true;
            }, [this]() { if (save_) save_->Refresh(); }));
        save_.reset(new ui::PageCommand(changes_, [this, profile]() {
            return profileBinding_->IsDirty() && !profileBinding_->HasConflict() && !profile->GetText().empty();
        }, [this]() { profileBinding_->Commit(); }));
        save_->Bind(*static_cast<ui::Button*>(FindControl(L"save")));
        static_cast<ui::Button*>(FindControl(L"cancel"))->AttachClick([this](ui::EventArgs*) {
            profileBinding_->Cancel(); return true;
        });
        groups->Load({{{L"name", L"默认规则"}, {L"mode", L"auto"}},
                      {{L"name", L"调试规则"}, {L"mode", L"manual"}, {L"note", L"手动启用"}}});
        groups->AttachSaved([status](const ui::CollectionEditor::Records& saved) {
            status->SetText(L"已保存规则分组 · " + std::to_wstring(saved.size()) + L" 项");
        });
        files->AttachFiles([status, log](const ui::FileDropZone::Paths& paths) {
            std::vector<ui::LogView::Entry> messages;
            for (const auto& path : paths) messages.push_back({ui::LogView::Level::Info, path});
            log->AppendBatch(std::move(messages));
            status->SetText(L"已选择文件 · " + std::to_wstring(paths.size()) + L" 个");
        });
    }
private:
    ui::PageChanges changes_;
    std::unique_ptr<ui::AccessibleWindow> accessibility_;
    ui::PageList<ui::DataGrid::Row> entries_{changes_, L"commands"};
    ui::PageChanges::Subscription logUpdates_;
    std::wstring query_, profile_ = L"默认工作区";
    std::unique_ptr<ui::PageTextBinding> filterBinding_, profileBinding_;
    std::unique_ptr<ui::PageCommand> save_;
    uint64_t iconVersion_ = 0;
    std::shared_ptr<ui::ImageInfo> icon_;
};
}

ui::WindowImplBase* CreateWpfWorkspace()
{
    return new WpfWorkspace;
}
