#pragma once
#include "duilib/UIlib.h"

namespace ui {

// XML children are hosted in GetContent(), preserving their state across collapse.
class Expander : public VBox {
public:
    Expander();
    void SetTitle(const std::wstring& title) { header_->SetText(title); }
    std::wstring GetTitle() const { return header_->GetText(); }
    void SetExpanded(bool expanded, bool notify = true);
    bool IsExpanded() const { return expanded_; }
    Button* GetHeaderButton() const { return header_; }
    VBox* GetContent() const { return content_; }
    void AttachExpanded(const EventCallback& callback) { OnEvent[kEventValueChange] += callback; }
    bool Add(Control* child) override { return content_->Add(child); }
    bool AddAt(Control* child, std::size_t index) override { return content_->AddAt(child, index); }
    bool Remove(Control* child) override { return content_->Remove(child); }
    bool RemoveAt(std::size_t index) override { return content_->RemoveAt(index); }
    void RemoveAll() override { content_->RemoveAll(); }
    int GetCount() const override { return content_->GetCount(); }
    Control* GetItemAt(std::size_t index) const override { return content_->GetItemAt(index); }
    int GetItemIndex(Control* child) const override { return content_->GetItemIndex(child); }
    bool SetItemIndex(Control* child, std::size_t index) override { return content_->SetItemIndex(child, index); }
    bool IsAutoDestroy() const override { return content_->IsAutoDestroy(); }
    void SetAutoDestroy(bool enabled) override { content_->SetAutoDestroy(enabled); }
    bool IsDelayedDestroy() const override { return content_->IsDelayedDestroy(); }
    void SetDelayedDestroy(bool enabled) override { content_->SetDelayedDestroy(enabled); }
    CSize EstimateSize(CSize available) override;
    void SetAttribute(const std::wstring& name, const std::wstring& value) override;

private:
    Button* header_;
    VBox* content_;
    bool expanded_ = true;
};

} // namespace ui
