#pragma once
#include "duilib/UIlib.h"

namespace ui {

enum class ContentDialogResult { Close, Primary };

// Put the host last in a stretching Box. XML children form the dialog body.
class ContentDialogHost : public Box, private IUIMessageFilter {
public:
    using ResultCallback = std::function<void(ContentDialogResult)>;
    ContentDialogHost();
    ContentDialogHost(const ContentDialogHost&) = delete;
    ~ContentDialogHost() override;
    bool Show(ResultCallback completed = {});
    virtual bool Close(ContentDialogResult result = ContentDialogResult::Close);
    bool IsOpen() const { return open_; }
    Button* GetPrimaryButton() const { return primary_; }
    Button* GetCloseButton() const { return close_; }

    void SetAttribute(const std::wstring& name, const std::wstring& value) override;
    void SetVisible_(bool visible) override;
    void SetInternVisible(bool visible) override;
    using Box::SetWindow;
    void SetWindow(Window* window, Box* parent, bool init = true) override;
    bool Add(Control* child) override { return body_->Add(child); }
    bool AddAt(Control* child, std::size_t index) override { return body_->AddAt(child, index); }
    bool Remove(Control* child) override { return RemoveAt(GetItemIndex(child)); }
    bool RemoveAt(std::size_t index) override;
    void RemoveAll() override;
    int GetCount() const override { return body_->GetCount(); }
    Control* GetItemAt(std::size_t index) const override { return body_->GetItemAt(index); }
    int GetItemIndex(Control* child) const override { return body_->GetItemIndex(child); }
    bool SetItemIndex(Control* child, std::size_t index) override { return body_->SetItemIndex(child, index); }
    bool IsAutoDestroy() const override { return body_->IsAutoDestroy(); }
    void SetAutoDestroy(bool enabled) override { body_->SetAutoDestroy(enabled); }
    bool IsDelayedDestroy() const override { return body_->IsDelayedDestroy(); }
    void SetDelayedDestroy(bool enabled) override { body_->SetDelayedDestroy(enabled); }

protected:
    bool CanShow() const;

private:
    LRESULT MessageHandler(UINT msg, WPARAM key, LPARAM data, BOOL& handled) override;
    void MoveFocus(bool forward);
    void DetachExternalChild(Control* child);
    VBox* panel_;
    Label* title_;
    VBox* body_;
    HBox* footer_;
    Button *primary_, *close_;
    Window* filter_window_ = nullptr;
    Control* previous_focus_ = nullptr;
    std::weak_ptr<nbase::WeakFlag> previous_lifetime_;
    ResultCallback completed_;
    bool open_ = false;
};

} // namespace ui
