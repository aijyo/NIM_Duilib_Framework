#pragma once
#include "duilib/UIlib.h"
#include <functional>
#include <memory>

namespace ui {

class FlyoutWindow;

// A non-layout XML declaration. Content is owned by the Flyout and survives dismissal.
class Flyout : public VBox {
public:
    // A suggestion list can keep the owner's editor and IME focused while open.
    explicit Flyout(bool take_focus = true);
    ~Flyout() override;
    Flyout(const Flyout&) = delete;
    VBox* GetContent() const { return content_.get(); }
    Control* FindContent(const std::wstring& name) const;
    void SetPopupSize(int width, int height);
    bool ShowAt(Control* anchor);
    void Close();
    bool IsOpen() const { return open_; }
    HWND GetPopupHWND() const;
    void AttachClosed(std::function<void()> callback);
    bool Add(Control* item) override;
    void SetAttribute(const std::wstring& name, const std::wstring& value) override;

protected:
    virtual bool AllowsDisabledAnchor() const { return false; }
    virtual bool IsPassiveTip() const { return false; }

private:
    friend class FlyoutWindow;
    void Dismiss(bool restore_focus);
    void NotifyClosed();
    std::unique_ptr<VBox> content_;
    FlyoutWindow* popup_ = nullptr;
    Control* anchor_ = nullptr;
    std::weak_ptr<nbase::WeakFlag> anchor_life_;
    bool open_ = false;
    const bool take_focus_;
    int width_ = 300, height_ = 220;
    std::vector<std::function<void()>> closed_;
};

} // namespace ui
