#include "stdafx.h"
#include "controls_form.h"
#include "gallery_resources.h"
#include "studio_controls.h"
#include "advanced_form.h"
#include "catalog_form.h"
#include "course_gallery.h"
#include "interactive_form.h"
#include "motion_form.h"
#include "music_score_form.h"
#include "../score_studio/studio_window.h"
#include "presets_form.h"
#include "settings_gallery.h"
#include "stock_chart_form.h"
#include "wpf_workspace.h"
#include "task_wizard.h"
#include <shellapi.h>
#ifdef NIM_CONTROLS_WITH_FLASH
#include "../flash/lesson_window.h"
#endif

namespace
{
struct GalleryPage
{
    const wchar_t *title;
    unsigned glyph;
    ui::WindowImplBase *(*create)();
};

const UINT kShowGalleryPage = WM_APP + 0x39;
ui::WindowImplBase *CreateShapeGallery();
const GalleryPage kPages[] = {
    {L"基础控件", 0xeca5, CreateBasicForm},           {L"复杂控件", 0xe8fd, CreateAdvancedForm},
    {L"筛选与属性", 0xe71c, CreateCatalogForm},       {L"表单与反馈", 0xe8a1, CreatePresetsForm},
    {L"树·微调·编辑", 0xe81e, CreateInteractiveForm}, {L"动画", 0xe768, CreateMotionForm},
    {L"导航与设置", 0xe713, CreateSettingsGallery},   {L"课程资源库", 0xe8f1, CreateCourseGallery},
    {L"配置工作台", 0xe912, CreateWpfWorkspace},      {L"行情图表", 0xe9d9, CreateStockChartForm},
#ifdef NIM_CONTROLS_WITH_WEBVIEW2
    {L"WebView2 网页", 0xe774, CreateWebGallery},
#endif
#ifdef NIM_CONTROLS_WITH_FLASH
    {L"Flash 课件", 0xe714, CreateFlashLessonPage},
#endif
    {L"异形控件", 0xe91b, CreateShapeGallery},
    {L"乐谱编辑", 0xe8d6, CreateMusicScoreForm},
    {L"多声部总谱", 0xe8d6, score_studio::CreateScoreStudio},
};

class ShapeGallery : public ui::WindowImplBase
{
  public:
    std::wstring GetWindowClassName() const override
    {
        return L"ControlsShapes";
    }
    std::wstring GetSkinFolder() override
    {
        return L"controls";
    }
    std::wstring GetSkinFile() override
    {
        return L"shape_gallery.xml";
    }
    void InitWindow() override
    {
        Link(L"bubble", CreatePresetsForm);
        Link(L"guide", CreateWpfWorkspace);
        Link(L"dial", CreateBasicForm);
        Link(L"tools", CreateStockChartForm);
        auto *result = static_cast<ui::Label *>(FindControl(L"result"));
        static_cast<ui::Button *>(FindControl(L"wizard"))->AttachClick([this, result](ui::EventArgs *) {
            const auto alive = GetWeakFlag();
            ShowTaskWizard(m_hWnd, [result, alive](const TaskWizardDraft &draft) {
                if (alive.expired())
                    return false;
                result->SetText(draft.title);
                return true;
            });
            return true;
        });
    }

  private:
    void Link(const wchar_t *name, ui::WindowImplBase *(*create)())
    {
        for (size_t i = 0; i < _countof(kPages); ++i)
            if (kPages[i].create == create)
            {
                static_cast<ui::Button *>(FindControl(name))->AttachClick([this, i](ui::EventArgs *) {
                    ::PostMessage(::GetParent(m_hWnd), kShowGalleryPage, i, 0);
                    return true;
                });
                return;
            }
    }
};

ui::WindowImplBase *CreateShapeGallery()
{
    return new ShapeGallery;
}

// Each page keeps its own skin, control names, message handlers and native controls.
HWND CreateChildPage(const GalleryPage &page, HWND parent)
{
    auto *window = page.create();
    window->SetShadowAttached(false);
    const auto alive = window->GetWeakFlag();
    HWND hwnd = window->Create(parent, gallery::Caption(page.title).c_str(),
                               WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, 0, false);
    if (!hwnd)
    {
        if (!alive.expired())
            delete window;
        return nullptr;
    }

    ui::UiRect empty(0, 0, 0, 0);
    window->SetCaptionRect(empty);
    window->SetSizeBox(empty);
    window->SetRoundCorner(0, 0);
    ::SetWindowRgn(hwnd, nullptr, FALSE);
    for (auto name : {L"minbtn", L"closebtn"})
    {
        if (auto *button = window->FindControl(name))
            button->SetVisible_(false);
    }
    return hwnd;
}
} // namespace

const std::wstring ControlForm::kClassName = L"Controls";

std::wstring ControlForm::GetSkinFolder()
{
    return L"controls";
}
std::wstring ControlForm::GetSkinFile()
{
    return L"controls.xml";
}
std::wstring ControlForm::GetWindowClassName() const
{
    return kClassName;
}

void ControlForm::InitWindow()
{
    page_host_ = static_cast<ui::Label *>(FindControl(L"page_host"));
    page_host_->AttachResize([this](ui::EventArgs *) {
        LayoutPage();
        return true;
    });

    auto *navigation = static_cast<ui::ListBox *>(FindControl(L"feature_list"));
    for (const auto &page : kPages)
    {
        auto *item = new ui::ListContainerElement;
        navigation->Add(item);
        item->SetClass(L"feature_item");
        item->SetTextId(std::wstring(L"caption.") + page.title);
        auto *icon = new ui::FontIcon;
        icon->SetCodePoint(page.glyph);
        icon->SetFixedWidth(20);
        icon->SetFixedHeight(20);
        icon->SetAttribute(L"valign", L"center");
        icon->SetAttribute(L"margin", L"14,0,0,0");
        icon->SetAttribute(L"normaltextcolor", L"workspace_muted");
        icon->SetMouseEnabled(false);
        item->Add(icon);
    }
    pages_.resize(_countof(kPages));
    navigation->AttachSelect([this, navigation](ui::EventArgs *) {
        SelectPage(navigation->GetCurSel());
        return true;
    });
    int firstPage = 0, argc = 0;
    if (auto argv = ::CommandLineToArgvW(::GetCommandLineW(), &argc))
    {
        if (argc == 2) {
            const std::wstring option = argv[1];
            for (size_t i = 0; i < _countof(kPages); ++i) {
                if ((option == L"--music-score" && kPages[i].create == CreateMusicScoreForm) ||
                    (option == L"--ensemble-score" && kPages[i].create == score_studio::CreateScoreStudio))
                    firstPage = static_cast<int>(i);
            }
        }
        ::LocalFree(argv);
    }
    navigation->SelectItem(firstPage);

    auto *settings = static_cast<ui::Button *>(FindControl(L"settings"));
    auto *flyout = static_cast<ui::Flyout *>(FindControl(L"appearance"));
    const auto refresh = [this, settings, flyout]() {
        ::SetWindowTextW(m_hWnd, gallery::Caption(L"控件工作室").c_str());
        for (auto part : {L"min", L"max", L"restore", L"close"})
        {
            if (auto *button = FindControl(std::wstring(part) + L"btn"))
                button->SetClass(std::wstring(L"studio_") + part);
        }
        const auto theme = gallery::Caption(gallery::Dark() ? L"深色石墨" : L"浅色蓝");
        settings->SetText(theme + (gallery::English() ? L"   /   English   ▾" : L"   /   简体中文   ▾"));
        const auto option = [flyout](const wchar_t *name, const std::wstring &caption, bool selected) {
            static_cast<ui::Button *>(flyout->FindContent(name))
                ->SetText((selected ? L"✓    " : L"      ") + caption);
        };
        option(L"cloud", gallery::Caption(L"浅色蓝"), !gallery::Dark());
        option(L"graphite", gallery::Caption(L"深色石墨"), gallery::Dark());
        option(L"chinese", L"简体中文", !gallery::English());
        option(L"english", L"English", gallery::English());
        for (size_t i = 0; i < pages_.size(); ++i)
            if (::IsWindow(pages_[i]))
                ::SetWindowTextW(pages_[i], gallery::Caption(kPages[i].title).c_str());
    };
    for (const std::wstring key : {L"cloud", L"graphite", L"chinese", L"english"})
    {
        auto *button = static_cast<ui::Button *>(flyout->FindContent(key));
        button->AttachClick([flyout, refresh, key](ui::EventArgs *) {
            flyout->Close();
            if (key == L"cloud" || key == L"graphite")
                gallery::SetDark(key == L"graphite");
            else if (gallery::SetEnglish(key == L"english"))
                ui::GlobalManager::RefreshWindows();
            refresh();
            return true;
        });
    }
    refresh();
    settings->AttachClick([settings, flyout](ui::EventArgs *) {
        flyout->ShowAt(settings);
        return true;
    });
}

void ControlForm::SelectPage(int index)
{
    if (index < 0 || index >= static_cast<int>(pages_.size()))
        return;
    HWND &page = pages_[index];
    if (page && page == active_page_ && ::IsWindow(page))
        return;
    if (active_page_)
        ::ShowWindow(active_page_, SW_HIDE);

    if (!::IsWindow(page))
        page = CreateChildPage(kPages[index], m_hWnd);
    active_page_ = page;
    page_host_->SetText(page ? L"" : L"页面加载失败，请重新选择。");
    LayoutPage();
}

void ControlForm::LayoutPage()
{
    if (!active_page_)
        return;
    const auto rect = page_host_->GetPos();
    if (rect.IsRectEmpty())
        return;
    ::SetWindowPos(active_page_, nullptr, rect.left, rect.top, rect.GetWidth(), rect.GetHeight(),
                   SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

LRESULT ControlForm::HandleMessage(UINT message, WPARAM w, LPARAM l)
{
    if (message == kShowGalleryPage && w < _countof(kPages))
    {
        static_cast<ui::ListBox *>(FindControl(L"feature_list"))->SelectItem(static_cast<int>(w));
        return 0;
    }
    return WindowImplBase::HandleMessage(message, w, l);
}

LRESULT ControlForm::OnClose(UINT msg, WPARAM wParam, LPARAM lParam, BOOL &handled)
{
    PostQuitMessage(0);
    return __super::OnClose(msg, wParam, lParam, handled);
}
