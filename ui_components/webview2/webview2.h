#pragma once
#include "base/base.h"
#include "duilib/UIlib.h"

namespace nim_comp {

// Optional HWND-based browser for a non-layered window on an STA UI thread.
// Link webview2.lib (webview2_d.lib in Debug) and register CreateControl with the XML builder.
// XML: src, zoom (0.25 to 5), contextmenu, devtools and statusclass (label class for loading/errors).
// Standard Box attributes apply, including padding around the page and its default bkcolor.
class WebView2 : public ui::Box {
public:
    enum class State { Empty, Loading, Ready, Error };
    WebView2();
    ~WebView2() override;
    static ui::Control* CreateControl(const std::wstring& name);

    // Accepts HTTP(S) URLs and disk paths. Relative paths use the owning window's skin folder.
    // A successful return accepts the request; the result arrives in the completion callback.
    bool Navigate(const std::wstring& source);
    bool Reload();
    bool PostWebMessage(const std::wstring& message);
    bool CanGoBack() const;
    bool CanGoForward() const;
    bool GoBack();
    bool GoForward();
    State GetState() const { return state_; }
    std::wstring GetSource() const;
    const std::wstring& GetError() const { return error_; }
    void AttachNavigationCompleted(std::function<void(bool)> callback) { completed_ = std::move(callback); }

    void SetAttribute(const std::wstring& name, const std::wstring& value) override;
    void SetWindow(ui::Window* window, ui::Box* parent, bool init = true) override;
    void SetPos(ui::UiRect rect) override;
    void SetVisible_(bool visible) override;
    void SetInternVisible(bool visible = true) override;
    void SetEnabled(bool enabled) override;
    UINT GetControlFlags() const override;

private:
    struct Browser;
    void Init() override;
    void Paint(ui::IRenderContext* render, const ui::UiRect& rect) override;
    bool Start();
    bool OpenSource();
    void Finish(const std::wstring& error);
    void ApplyOptions();
    void SyncBackground();
    void SyncBounds();

    std::shared_ptr<Browser> browser_;
    ui::Label* status_;
    std::wstring source_, error_, status_class_;
    State state_ = State::Empty;
    double zoom_ = 1.0;
    bool context_menu_ = true, dev_tools_ = false;
    std::function<void(bool)> completed_;
};

} // namespace nim_comp
