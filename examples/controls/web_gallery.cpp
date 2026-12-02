#include "stdafx.h"
#include "settings_gallery.h"
#include "ui_components/webview2/webview2.h"

namespace {
class WebGallery : public ui::WindowImplBase {
public:
    std::wstring GetSkinFolder() override { return L"controls"; }
    std::wstring GetSkinFile() override { return L"web_gallery.xml"; }
    std::wstring GetWindowClassName() const override { return L"ControlsWebGallery"; }
    ui::Control* CreateControl(const std::wstring& name) override {
        return nim_comp::WebView2::CreateControl(name);
    }
    void InitWindow() override
    {
        auto* web = static_cast<nim_comp::WebView2*>(FindControl(L"web"));
        static_cast<ui::Button*>(FindControl(L"reload"))->AttachClick([web](ui::EventArgs*) {
            web->Reload();
            return true;
        });
    }
};
}

void ShowWebGallery(HWND owner)
{
    auto* window = new WebGallery;
    auto alive = window->GetWeakFlag();
    if (window->Create(owner, L"WebView2 网页", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, 0, false)) {
        window->CenterWindow();
        window->ShowWindow();
    } else if (!alive.expired()) {
        delete window;
    }
}
