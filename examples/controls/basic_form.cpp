#include "stdafx.h"
#include "controls_form.h"
#include "studio_controls.h"
#include "base/file/file_util.h"

namespace {
class BasicForm : public ui::WindowImplBase {
public:
    std::wstring GetSkinFolder() override { return L"controls"; }
    std::wstring GetSkinFile() override { return L"basic_controls.xml"; }
    std::wstring GetWindowClassName() const override { return L"BasicControlsPage"; }

    void InitWindow() override;
};

void BasicForm::InitWindow()
{
    /* Initialize ListBox data */
    ui::ListBox* list = dynamic_cast<ui::ListBox*>(FindControl(L"list"));
    for (auto i = 0; i < 30; i++)
    {
        ui::ListContainerElement* element = new ui::ListContainerElement;
        element->SetText(nbase::StringPrintf(L"列表项 %d", i + 1));
        element->SetClass(L"listitem");
        element->SetFixedHeight(20);
        list->Add(element);
    }

    /* Initialize TreeView data */
    ui::TreeView* tree = dynamic_cast<ui::TreeView*>(FindControl(L"tree"));
    ui::TreeNode* parent_node = nullptr;
    for (auto j = 0; j < 8; j++)
    {
        ui::TreeNode* node = new ui::TreeNode;
        node->SetClass(L"listitem");
        node->SetFixedHeight(20);
        if (parent_node)
        {
            node->SetText(nbase::StringPrintf(L"子节点 %d", j));
            node->SetMargin({ 10, 0, 0, 0 });
            parent_node->AddChildNode(node);
        }
        else
        {
            node->SetText(L"根节点");
            tree->GetRootNode()->AddChildNode(node);
            parent_node = node;
        }
    }

    /* Initialize ComboBox data */
    ui::Combo* combo = dynamic_cast<ui::Combo*>(FindControl(L"combo"));
    for (auto i = 0; i < 10; i++)
    {
        ui::ListContainerElement* element = new ui::ListContainerElement;
        element->SetClass(L"listitem");
        element->SetFixedHeight(30);
        element->SetBkColor(L"white");
        element->SetTextPadding({ 6,0,6,0 });
        element->SetText(nbase::StringPrintf(L"选项 %d", i + 1));
        combo->Add(element);
    }

    combo->SelectItem(0);

    auto* dial = static_cast<gallery::VolumeDial*>(FindControl(L"volume"));
    auto* slider = static_cast<ui::Slider*>(FindControl(L"volume_slider"));
    dial->changed = [slider](int v) { slider->SetValue(v); };
    slider->AttachValueChange([slider, dial](ui::EventArgs*) {
        dial->SetValue(static_cast<int>(slider->GetValue()));
        return true;
    });

    auto* edit = static_cast<ui::RichEdit*>(FindControl(L"edit"));
    auto loaded = edit->ToWeakCallback([edit](const std::wstring& xml) {
        edit->SetText(xml);
        edit->HomeUp();
    });
    const auto path = ui::GlobalManager::GetResourcePath() + GetWindowResourcePath() + GetSkinFile();
    nbase::ThreadManager::PostTask(kThreadGlobalMisc, [path, loaded]() {
        std::string bytes;
        if (nbase::ReadFileToString(path, bytes)) {
            const auto xml = nbase::UTF8ToUTF16(bytes);
            nbase::ThreadManager::PostTask(kThreadUI, [loaded, xml]() { loaded(xml); });
        }
    });

    auto* progress = static_cast<ui::Progress*>(FindControl(L"progress"));
    auto* circle = static_cast<ui::CircleProgress*>(FindControl(L"circleprogress"));
    StdClosure tick = [this, progress, circle]() {
        if (!::IsWindowVisible(m_hWnd)) return;
        const int value = (static_cast<int>(progress->GetValue()) + 1) % 101;
        progress->SetValue(value);
        circle->SetValue(value);
        circle->SetText(std::to_wstring(value) + L"%");
    };
    nbase::ThreadManager::PostRepeatedTask(kThreadUI, ToWeakCallback(tick), nbase::TimeDelta::FromMilliseconds(200));
}
} // namespace

ui::WindowImplBase* CreateBasicForm()
{
    return new BasicForm;
}
