#include "stdafx.h"
#include "expander.h"
#include "../input_popup.h"

namespace ui {
namespace {

class ExpanderHeader : public Button {
public:
    explicit ExpanderHeader(Expander* owner) : owner_(owner) {}
    void HandleMessage(EventArgs& event) override {
        if (event.Type == kEventKeyDown && IsEnabled() && IsKeyboardEnabled() &&
            (event.chKey == VK_LEFT || event.chKey == VK_RIGHT)) {
            owner_->SetExpanded(event.chKey == VK_RIGHT);
            return;
        }
        Button::HandleMessage(event);
    }
    void PaintText(IRenderContext* render) override {
        input_detail::EnsurePalette();
        Button::PaintText(render);
        UiRect r = GetPos();
        const int x = r.left + input_detail::Scaled(13), y = (r.top + r.bottom) / 2;
        const int d = input_detail::Scaled(4);
        const DWORD color = GlobalManager::GetTextColor(GetStateTextColor(
            IsEnabled() ? kControlStateNormal : kControlStateDisabled));
        if (owner_->IsExpanded()) {
            render->DrawLine(UiRect(x-d,y-d/2,x,y+d/2), input_detail::Scaled(2), color);
            render->DrawLine(UiRect(x,y+d/2,x+d,y-d/2), input_detail::Scaled(2), color);
        } else {
            render->DrawLine(UiRect(x-d/2,y-d,x+d/2,y), input_detail::Scaled(2), color);
            render->DrawLine(UiRect(x+d/2,y,x-d/2,y+d), input_detail::Scaled(2), color);
        }
    }
private:
    Expander* owner_;
};

} // namespace

Expander::Expander() : header_(new ExpanderHeader(this)), content_(new VBox)
{
    SetFixedHeight(DUI_LENGTH_AUTO, false);
    header_->SetFixedWidth(DUI_LENGTH_STRETCH);
    header_->SetFixedHeight(36);
    header_->SetTextStyle(DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    header_->SetAttribute(L"textpadding", L"28,0,8,0");
    header_->SetStateTextColor(kControlStateNormal, input_detail::SkinColor(input_detail::kInk));
    header_->SetStateTextColor(kControlStateDisabled, input_detail::SkinColor(input_detail::kMuted));
    header_->SetStateColor(kControlStateHot, input_detail::SkinColor(input_detail::kMist));
    header_->SetBorderRound(CSize(4,4));
    content_->SetFixedHeight(DUI_LENGTH_AUTO, false);
    VBox::Add(header_);
    VBox::Add(content_);
    header_->AttachClick([this](EventArgs*) { SetExpanded(!expanded_); return true; });
}

void Expander::SetExpanded(bool expanded, bool notify)
{
    if (expanded_ == expanded) return;
    expanded_ = expanded;
    if (!expanded && GetWindow()) {
        for (Control* focus = GetWindow()->GetFocus(); focus; focus = focus->GetParent()) {
            if (focus == content_) {
                auto weak = GetWeakFlag();
                header_->SetFocus();
                if (weak.expired() || expanded_) return;
                break;
            }
        }
    }
    content_->SetVisible(expanded);
    header_->Invalidate();
    ArrangeAncestor();
    if (notify && GetWindow()) GetWindow()->SendNotify(this, kEventValueChange, expanded ? 1 : 0);
}

CSize Expander::EstimateSize(CSize available)
{
    CSize size = VBox::EstimateSize(available);
    if (!expanded_) {
        UiRect pad = GetLayout()->GetPadding(), margin = header_->GetMargin();
        size.cy = header_->EstimateSize(available).cy + margin.top + margin.bottom + pad.top + pad.bottom;
    }
    return size;
}

void Expander::SetAttribute(const std::wstring& name, const std::wstring& value)
{
    if (name == L"title" || name == L"text") SetTitle(value);
    else if (name == L"titleid") header_->SetTextId(value);
    else if (name == L"expanded") SetExpanded(value == L"true", false);
    else if (name == L"headerheight") header_->SetFixedHeight((std::max)(1, _wtoi(value.c_str())));
    else if (name == L"headerclass") input_detail::SetPartClass(header_, this, value);
    else if (name == L"contentclass") input_detail::SetPartClass(content_, this, value);
    else if (name == L"height") {
        VBox::SetAttribute(name, value);
        if (content_->GetFixedHeight() == DUI_LENGTH_AUTO || content_->GetFixedHeight() == DUI_LENGTH_STRETCH)
            content_->SetFixedHeight(GetFixedHeight() == DUI_LENGTH_AUTO ? DUI_LENGTH_AUTO : DUI_LENGTH_STRETCH, false);
    }
    else VBox::SetAttribute(name, value);
}

} // namespace ui
