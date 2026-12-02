#pragma once
#include "../flyout/flyout.h"

namespace ui {

// XML children form one reusable, noninteractive popup. The binder runs immediately
// before presentation and on Refresh() when a virtualized target changes its data.
class RichToolTip : public Flyout {
public:
    using Binder = std::function<void(Control&, VBox&)>;
    RichToolTip();
    ~RichToolTip() override;
    void SetTarget(Control* target);
    void SetContentBinder(Binder binder);
    void Refresh();
    bool ShowForTarget();
    void SetAttribute(const std::wstring& name, const std::wstring& value) override;
    void SetWindow(Window* window) override;
    void SetWindow(Window* window, Box* parent, bool init = true) override;
protected:
    bool AllowsDisabledAnchor() const override { return showDisabled_; }
    bool IsPassiveTip() const override { return true; }
private:
    void Observe(HWND hwnd);
    void CancelTimer();
    void ResetHover();
    Control* Target() const;
    bool Eligible(Control* target) const;
    bool MouseOnTarget() const;
    static LRESULT CALLBACK OwnerProc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
    bool OnOwnerMessage(UINT msg, WPARAM wp, LPARAM lp);
    HWND owner_ = nullptr;
    UINT_PTR timer_ = 0;
    std::wstring targetName_;
    Control* target_ = nullptr;
    std::weak_ptr<nbase::WeakFlag> targetLife_;
    Binder binder_;
    POINT mouse_ = {};
    UINT delay_ = 450;
    bool showDisabled_ = false, hovering_ = false;
};

} // namespace ui
