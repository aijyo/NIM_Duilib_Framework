#include "stdafx.h"
#include "catalog_form.h"
#include "ui_components/advanced_controls.h"
#include <shlwapi.h>

#pragma comment(lib, "shlwapi.lib")

namespace {
struct Course {
    const wchar_t* title;
    const wchar_t* key;
    const wchar_t* subject;
    const wchar_t* startsAt;
    bool published;
    int minutes;
};
const Course courses[] = {
    { L"三角形与角度", L"math", L"数学", L"2026-12-02 09:30:00", true, 20 },
    { L"光的折射", L"science", L"自然科学", L"2026-12-04 14:00:00", true, 35 },
    { L"色彩与构图", L"design", L"设计", L"2026-12-07 13:30:00", false, 90 },
    { L"从分数到比例", L"math", L"数学", L"2026-12-09 10:00:00", true, 45 },
    { L"观察月相", L"science", L"自然科学", L"2026-12-12 19:30:00", false, 25 },
    { L"图形的对称", L"math", L"数学", L"2026-12-16 08:45:00", true, 30 },
    { L"海报版式练习", L"design", L"设计", L"2026-12-18 14:00:00", true, 120 },
    { L"身边的简单机械", L"science", L"自然科学", L"2026-12-23 15:15:00", true, 60 }
};

// Draw the editable ARGB foreground locally; different windows may use different colors.
class CatalogPreviewButton : public ui::Button {
public:
    void SetCaptionColor(DWORD color) { caption_color_ = color; Invalidate(); }
protected:
    void PaintText(ui::IRenderContext* render) override
    {
        if (!IsEnabled()) {
            ui::Button::PaintText(render);
            return;
        }
        ui::UiRect rc = GetPos();
        rc.Deflate(GetTextPadding());
        render->DrawText(rc, GetText(), caption_color_, GetFont(), GetTextStyle());
    }
private:
    DWORD caption_color_ = 0xffffffff;
};

class CatalogForm : public ui::WindowImplBase {
public:
    std::wstring GetWindowClassName() const override { return L"CatalogControls"; }
    std::wstring GetSkinFolder() override { return L"controls"; }
    std::wstring GetSkinFile() override { return L"catalog.xml"; }
    ui::Control* CreateControl(const std::wstring& name) override
    {
        if (name == L"CatalogPreviewButton") return new CatalogPreviewButton;
        return WindowImplBase::CreateControl(name);
    }

    void InitWindow() override
    {
        query_ = static_cast<ui::SearchBox*>(FindControl(L"catalog_query"));
        subjects_ = static_cast<ui::MultiSelectComboBox*>(FindControl(L"subjects"));
        dates_ = static_cast<ui::DateRangePicker*>(FindControl(L"dates"));
        cutoff_ = static_cast<ui::DateTimePicker*>(FindControl(L"course_cutoff"));
        options_ = static_cast<ui::Flyout*>(FindControl(L"view_options"));
        props_ = static_cast<ui::PropertyGrid*>(FindControl(L"properties"));
        grid_ = static_cast<ui::DataGrid*>(FindControl(L"courses"));
        duration_ = static_cast<ui::RangeSlider*>(FindControl(L"duration"));
        duration_label_ = static_cast<ui::Label*>(FindControl(L"duration_label"));
        busy_ = static_cast<ui::BusyIndicator*>(FindControl(L"course_busy"));
        duration_->AttachRangeChanging([this](ui::EventArgs*) { UpdateDurationLabel(); return true; });
        duration_->AttachValueChange([this](ui::EventArgs*) {
            UpdateDurationLabel();
            // Coalesce repeated arrow-key commits before replacing the result rows.
            if (!busy_->IsBusy()) {
                busy_->SetBusy(true);
                ui::TimerManager::GetInstance()->AddCancelableTimer(pending_filter_.GetWeakFlag(),
                    [this]() { Filter(); }, 180, 1);
            }
            return true;
        });
        auto refresh = [this](ui::EventArgs*) { Filter(); return true; };
        query_->AttachQueryChange(refresh);
        query_->AttachSubmit([this](ui::EventArgs*) {
            if (busy_->IsBusy()) Filter();
            if (grid_->GetRowCount()) { grid_->SetFocus(); grid_->SelectRow(0); }
            return true;
        });
        subjects_->AttachSelectionChange(refresh);
        dates_->AttachValueChange(refresh);
        cutoff_->AttachValueChange(refresh);

        auto open = static_cast<ui::Button*>(FindControl(L"open_options"));
        auto check = static_cast<ui::CheckBox*>(options_->FindContent(L"published_only"));
        open->AttachClick([this, open, check](ui::EventArgs*) {
            check->Selected(published_only_);
            options_->ShowAt(open);
            return true;
        });
        static_cast<ui::Button*>(options_->FindContent(L"apply_options"))->AttachClick([this, check](ui::EventArgs*) {
            published_only_ = check->IsSelected();
            options_->Close();
            Filter();
            return true;
        });
        auto reset = [this](ui::EventArgs*) {
            query_->SetText(L"", false);
            subjects_->ClearSelection(false);
            dates_->SetValue(L"", L"", false);
            cutoff_->SetValue(L"", false);
            duration_->SetValues(0, 120);
            published_only_ = false;
            Filter();
            return true;
        };
        static_cast<ui::Button*>(FindControl(L"reset_filters"))->AttachClick(reset);
        static_cast<ui::EmptyState*>(FindControl(L"no_courses"))->AttachAction(reset);
        props_->SetValidator([](const std::wstring& key, const std::wstring& value) -> std::wstring {
            if (key == L"title" && (nbase::StringTrim(value.c_str()).empty() || value.size() > 16))
                return L"请输入 1 到 16 个字符。";
            return {};
        });
        props_->AttachChange([this](const std::wstring&, const std::wstring&) { UpdatePreview(); });
        static_cast<ui::Button*>(FindControl(L"preview"))->AttachClick([this](ui::EventArgs*) {
            static_cast<ui::Label*>(FindControl(L"preview_status"))->SetText(L"已点击「" + props_->GetValue(L"title") + L"」");
            return true;
        });
        grid_->SetCellPresentation([](int, int col, const std::wstring& text) -> ui::DataGrid::CellStyle {
            if (col == 3) return text == L"已发布" ? ui::DataGrid::CellStyle{0xff175d52, 0xffdcf0e9}
                                                   : ui::DataGrid::CellStyle{0xff875519, 0xfffbefd9};
            return {};
        });
        Filter();
        UpdatePreview();
    }

private:
    void UpdateDurationLabel()
    {
        duration_label_->SetText(std::to_wstring(duration_->GetLowerValue()) + L"–" +
            std::to_wstring(duration_->GetUpperValue()) + L" 分钟");
    }

    void Filter()
    {
        pending_filter_.Cancel();
        UpdateDurationLabel();
        const int lower = duration_->GetLowerValue(), upper = duration_->GetUpperValue();
        const auto text = nbase::StringTrim(query_->GetText().c_str());
        const auto subjects = subjects_->GetSelectedKeys();
        const auto start = dates_->GetStartDate(), end = dates_->GetEndDate();
        std::vector<ui::DataGrid::Row> rows;
        for (const auto& course : courses) {
            if (!text.empty() && !::StrStrIW(course.title, text.c_str())) continue;
            if (!subjects.empty() && std::find(subjects.begin(), subjects.end(), course.key) == subjects.end()) continue;
            if ((!start.empty() && wcsncmp(course.startsAt, start.c_str(), 10) < 0) ||
                (!end.empty() && wcsncmp(course.startsAt, end.c_str(), 10) > 0)) continue;
            if (!cutoff_->GetValue().empty() && cutoff_->GetValue() < course.startsAt) continue;
            if (published_only_ && !course.published) continue;
            if (course.minutes < lower || course.minutes > upper) continue;
            rows.push_back({course.title, course.subject, std::wstring(course.startsAt, 16), course.published ? L"已发布" : L"草稿",
                std::to_wstring(course.minutes)});
        }
        const int count = static_cast<int>(rows.size());
        grid_->SetRows(std::move(rows));
        grid_->SetVisible(count > 0);
        FindControl(L"no_courses")->SetVisible(count == 0);
        static_cast<ui::Label*>(FindControl(L"course_count"))->SetText(std::to_wstring(count) + L" 门");
        FindControl(L"reset_filters")->SetEnabled(!text.empty() || !subjects.empty() || !start.empty() ||
            !cutoff_->GetValue().empty() || published_only_ || lower != 0 || upper != 120);
        busy_->SetBusy(false);
    }

    void UpdatePreview()
    {
        auto preview = static_cast<CatalogPreviewButton*>(FindControl(L"preview"));
        auto foreground = props_->FindProperty(L"foreground");
        auto picker = static_cast<ui::ColorPicker*>(foreground->GetEditor());
        preview->SetCaptionColor(picker->GetColor());
        preview->SetText(props_->GetValue(L"title"));
        preview->SetFixedHeight(_wtoi(props_->GetValue(L"height").c_str()));
        const auto theme = props_->GetValue(L"theme");
        const std::wstring color = theme == L"海蓝" ? L"preset_info_ink" :
                                   theme == L"琥珀" ? L"preset_warning_ink" : L"workspace_accent";
        preview->SetStateColor(ui::kControlStateNormal, color);
        preview->SetEnabled(props_->GetValue(L"enabled") == L"true");
        static_cast<ui::Label*>(FindControl(L"preview_status"))->SetText(L"");
    }

    ui::SearchBox* query_ = nullptr;
    ui::MultiSelectComboBox* subjects_ = nullptr;
    ui::DateRangePicker* dates_ = nullptr;
    ui::DateTimePicker* cutoff_ = nullptr;
    ui::Flyout* options_ = nullptr;
    ui::PropertyGrid* props_ = nullptr;
    ui::DataGrid* grid_ = nullptr;
    ui::RangeSlider* duration_ = nullptr;
    ui::Label* duration_label_ = nullptr;
    ui::BusyIndicator* busy_ = nullptr;
    nbase::WeakCallbackFlag pending_filter_;
    bool published_only_ = false;
};
}

void ShowCatalogForm(HWND owner)
{
    auto window = new CatalogForm;
    if (window->Create(owner, L"课程目录 · 筛选与属性", WS_OVERLAPPEDWINDOW, 0)) {
        window->CenterWindow();
        window->ShowWindow();
    }
}
