#include "stdafx.h"
#include "presets_form.h"
#include "studio_controls.h"
#include "ui_components/presets/feedback.h"
#include "ui_components/presets/path_picker.h"
#include "ui_components/presets/validation_field.h"

#include <shlwapi.h>

#pragma comment(lib, "shlwapi.lib")

namespace {

struct Resource {
    std::wstring name;
    std::wstring path;
    bool folder;
};

std::wstring FullPath(const std::wstring& value)
{
    const std::wstring path = nbase::StringTrim(value.c_str());
    DWORD size = ::GetFullPathNameW(path.c_str(), 0, nullptr, nullptr);
    if (path.empty() || !size) return {};
    std::wstring result(size, L'\0');
    const DWORD length = ::GetFullPathNameW(path.c_str(), size, &result[0], nullptr);
    if (!length || length >= size) return {};
    result.resize(length);
    while (result.back() == L'\\' && !::PathIsRootW(result.c_str()))
        result.pop_back();
    return result;
}

class PresetsForm : public ui::WindowImplBase {
public:
    std::wstring GetSkinFolder() override { return L"controls"; }
    std::wstring GetSkinFile() override { return L"presets.xml"; }
    std::wstring GetWindowClassName() const override { return L"PresetControls"; }

    void InitWindow() override
    {
        form_ = static_cast<ui::Box*>(FindControl(L"resource_form"));
        name_field_ = static_cast<ui::ValidationField*>(FindControl(L"name_field"));
        path_field_ = static_cast<ui::ValidationField*>(FindControl(L"path_field"));
        name_ = static_cast<ui::RichEdit*>(FindControl(L"resource_name"));
        picker_ = static_cast<ui::PathPicker*>(FindControl(L"resource_path"));
        search_ = static_cast<ui::RichEdit*>(FindControl(L"resource_search"));
        grid_ = static_cast<ui::DataGrid*>(FindControl(L"resource_list"));
        empty_ = static_cast<ui::EmptyState*>(FindControl(L"resource_empty"));
        notice_ = static_cast<ui::InfoBar*>(FindControl(L"resource_notice"));

        name_field_->SetValidator([](const std::wstring& text) -> std::wstring {
            return nbase::StringTrim(text.c_str()).size() > 48 ? L"名称最多可输入 48 个字符。" : L"";
        });
        path_field_->SetValidator([this](const std::wstring& text) -> std::wstring {
            const std::wstring path = FullPath(text);
            const DWORD attributes = path.empty() ? INVALID_FILE_ATTRIBUTES : ::GetFileAttributesW(path.c_str());
            if (attributes == INVALID_FILE_ATTRIBUTES) return L"路径不存在或无法访问。";
            if (((attributes & FILE_ATTRIBUTE_DIRECTORY) != 0) != folder_)
                return folder_ ? L"请选择一个文件夹。" : L"请选择一个文件。";
            return {};
        });
        static_cast<ui::Option*>(FindControl(L"file_mode"))->AttachSelect([this](ui::EventArgs*) {
            SetFolderMode(false); return true;
        });
        static_cast<ui::Option*>(FindControl(L"folder_mode"))->AttachSelect([this](ui::EventArgs*) {
            SetFolderMode(true); return true;
        });
        static_cast<ui::Button*>(FindControl(L"add_resource"))->AttachClick([this](ui::EventArgs*) {
            AddResource(); return true;
        });
        static_cast<ui::Button*>(FindControl(L"reset_form"))->AttachClick([this](ui::EventArgs*) {
            ResetForm(); name_field_->FocusEditor(); return true;
        });
        static_cast<ui::Button*>(FindControl(L"clear_search"))->AttachClick([this](ui::EventArgs*) {
            search_->SetText(L""); search_->SetFocus(); return true;
        });
        static_cast<ui::Button*>(FindControl(L"remove_resources"))->AttachClick([this](ui::EventArgs*) {
            RemoveSelected(); return true;
        });
        bubble_ = static_cast<gallery::ValidationBubble*>(FindControl(L"validation_bubble"));
        name_->AttachTextChange([this](ui::EventArgs*) { bubble_->Dismiss(); UpdateResetButton(); return true; });
        picker_->AttachPathChange([this](ui::EventArgs*) { bubble_->Dismiss(); UpdateResetButton(); return true; });
        search_->AttachTextChange([this](ui::EventArgs*) { RefreshList(); return true; });
        grid_->AttachSelect([this](ui::EventArgs*) { UpdateSelection(); return true; });
        empty_->AttachAction([this](ui::EventArgs*) {
            if (!search_->GetText().empty()) {
                search_->SetText(L"");
                search_->SetFocus();
            } else {
                name_field_->FocusEditor();
            }
            return true;
        });
        notice_->AttachAction([this](ui::EventArgs*) { AddResource(); return true; });

        app_dir_ = nbase::win32::GetCurrentModuleDirectory();
        const std::wstring theme = ui::GlobalManager::GetResourcePath();
        const Resource samples[] = {
            { L"三角形互动课件", theme + L"flash\\lesson.swf", false },
            { L"工作台布局", theme + L"controls\\advanced.xml", false },
            { L"默认主题", FullPath(theme), true },
            { L"中文界面文案", app_dir_ + L"resources\\lang\\zh_CN\\gdstrings.ini", false }
        };
        for (const auto& sample : samples) {
            if (::GetFileAttributesW(sample.path.c_str()) != INVALID_FILE_ATTRIBUTES)
                resources_.push_back(sample);
        }
        grid_->SetCellPresentation([](int, int column, const std::wstring& value) -> ui::DataGrid::CellStyle {
            if (column == 1) return value == L"文件夹" ? ui::DataGrid::CellStyle{0xff855820, 0xfff9efd9}
                                                       : ui::DataGrid::CellStyle{0xff24614d, 0xffe1f1e7};
            return column == 2 ? ui::DataGrid::CellStyle{0xff657771, 0} : ui::DataGrid::CellStyle{};
        });
        UpdateResetButton();
        RefreshList();
    }

private:
    void SetFolderMode(bool folder)
    {
        if (bubble_) bubble_->Dismiss();
        folder_ = folder;
        picker_->SetAttribute(L"mode", folder ? L"folder" : L"open");
        picker_->SetAttribute(L"title", folder ? L"选择资料文件夹" : L"选择资料文件");
        picker_->SetAttribute(L"prompttext", folder ? L"选择或粘贴文件夹路径" : L"选择或粘贴文件路径");
        path_field_->ClearError();
        UpdateResetButton();
    }

    void UpdateResetButton()
    {
        FindControl(L"reset_form")->SetEnabled(folder_ || !name_->GetText().empty() ||
                                              !picker_->GetPath().empty() || !name_field_->GetError().empty() ||
                                              !path_field_->GetError().empty());
    }

    void ResetForm()
    {
        name_->SetText(L"");
        picker_->SetPath(L"", false);
        static_cast<ui::Option*>(FindControl(L"file_mode"))->Selected(true);
        name_field_->ClearError();
        SetFolderMode(false);
    }

    void Notify(ui::InfoBar::Severity severity, const std::wstring& message, bool retry = false)
    {
        notice_->SetSeverity(severity);
        notice_->SetText(message);
        notice_->SetActionText(retry ? L"重试" : L"");
        notice_->SetVisible(true);
    }

    void AddResource()
    {
        if (!ui::ValidationField::ValidateAll(form_)) {
            auto* field = name_field_->GetError().empty() ? path_field_ : name_field_;
            bubble_->Show(field == name_field_ ? static_cast<ui::Control*>(name_) : picker_, field->GetError());
            const bool pathError = name_field_->GetError().empty() &&
                !nbase::StringTrim(picker_->GetPath().c_str()).empty();
            Notify(pathError ? ui::InfoBar::Severity::Error : ui::InfoBar::Severity::Warning,
                   pathError ? L"无法添加该路径。请检查路径和资料类型，然后重试。" : L"请先修正表单中标出的字段。",
                   pathError);
            UpdateResetButton();
            return;
        }
        const std::wstring path = FullPath(picker_->GetPath());
        for (const auto& resource : resources_) {
            if (_wcsicmp(resource.path.c_str(), path.c_str()) == 0) {
                Notify(ui::InfoBar::Severity::Warning, L"这个路径已在清单中。");
                picker_->GetEditor()->SetFocus();
                return;
            }
        }
        const std::wstring name = nbase::StringTrim(name_->GetText().c_str());
        resources_.push_back({name, path, folder_});
        ResetForm();
        RefreshList();
        const bool shown = !visible_.empty() && visible_.back() == resources_.size() - 1;
        if (shown) {
            const int row = static_cast<int>(visible_.size()) - 1;
            grid_->SelectRow(row);
            grid_->EnsureRowVisible(row);
        }
        Notify(ui::InfoBar::Severity::Success, L"已添加“" + name + (shown ? L"”。" : L"”。清除筛选可查看。"));
    }

    void RefreshList()
    {
        const std::wstring query = nbase::StringTrim(search_->GetText().c_str());
        std::vector<ui::DataGrid::Row> rows;
        visible_.clear();
        for (size_t i = 0; i < resources_.size(); ++i) {
            const auto& resource = resources_[i];
            if (!query.empty() && !::StrStrIW(resource.name.c_str(), query.c_str()) &&
                !::StrStrIW(resource.path.c_str(), query.c_str())) continue;
            visible_.push_back(i);
            std::wstring path = resource.path;
            if (_wcsnicmp(path.c_str(), app_dir_.c_str(), app_dir_.size()) == 0)
                path.erase(0, app_dir_.size());
            rows.push_back({resource.name, resource.folder ? L"文件夹" : L"文件", path});
        }
        grid_->SetRows(std::move(rows));
        grid_->SetVisible(!visible_.empty());
        empty_->SetVisible(visible_.empty());
        if (visible_.empty()) {
            const bool filtered = !query.empty();
            empty_->SetKind(filtered ? ui::EmptyState::Kind::NoMatch : ui::EmptyState::Kind::Empty);
            empty_->SetTitle(filtered ? L"没有匹配的资料" : L"清单还是空的");
            empty_->SetDescription(filtered ? L"试试其他名称或路径。" : L"输入资料名称和路径，即可加入清单。");
            empty_->SetActionText(filtered ? L"清除筛选" : L"添加第一项");
        }
        const auto count = std::to_wstring(visible_.size());
        static_cast<ui::Label*>(FindControl(L"resource_count"))->SetText(
            query.empty() ? count + L" 项" : count + L" / " + std::to_wstring(resources_.size()) + L" 项");
        FindControl(L"clear_search")->SetEnabled(!search_->GetText().empty());
        UpdateSelection();
    }

    void UpdateSelection()
    {
        const size_t count = grid_->GetSelectedRowCount();
        FindControl(L"remove_resources")->SetEnabled(count != 0);
        auto* detail = static_cast<ui::Label*>(FindControl(L"selection_detail"));
        std::wstring text;
        if (count == 1) text = resources_[visible_[grid_->GetFirstSelectedRow()]].path;
        else if (count) text = L"已选中 " + std::to_wstring(count) + L" 项";
        detail->SetText(text);
        detail->SetToolTipText(text);
    }

    void RemoveSelected()
    {
        const size_t count = grid_->GetSelectedRowCount();
        if (!count) return;
        for (size_t i = visible_.size(); i > 0; --i)
            if (grid_->IsSourceRowSelected(static_cast<int>(i - 1)))
                resources_.erase(resources_.begin() + visible_[i - 1]);
        RefreshList();
        Notify(ui::InfoBar::Severity::Success, L"已从清单移除 " + std::to_wstring(count) + L" 项。");
    }

    gallery::ValidationBubble* bubble_ = nullptr;
    ui::Box* form_;
    ui::ValidationField *name_field_, *path_field_;
    ui::RichEdit *name_, *search_;
    ui::PathPicker* picker_;
    ui::DataGrid* grid_;
    ui::EmptyState* empty_;
    ui::InfoBar* notice_;
    bool folder_ = false;
    std::wstring app_dir_;
    std::vector<Resource> resources_;
    std::vector<size_t> visible_;
};
}  // namespace

ui::WindowImplBase* CreatePresetsForm()
{
    return new PresetsForm;
}
