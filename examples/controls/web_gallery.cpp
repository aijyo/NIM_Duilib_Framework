#include "stdafx.h"
#include "settings_gallery.h"
#include "gallery_resources.h"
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
        web_ = web;
        web->AttachNavigationCompleted([this](bool ok) { if (ok) UpdateAppearance(); });
        static_cast<ui::Button*>(FindControl(L"reload"))->AttachClick([web](ui::EventArgs*) {
            web->Reload();
            return true;
        });
    }
    LRESULT HandleMessage(UINT message, WPARAM w, LPARAM l) override {
        if (message == ui::GlobalManager::GetSkinChangedMessage()) UpdateAppearance();
        return WindowImplBase::HandleMessage(message,w,l);
    }
private:
    void UpdateAppearance() {
        if (web_) web_->PostWebMessage(std::wstring(gallery::English() ? L"en" : L"zh") + (gallery::Dark() ? L":dark" : L":light"));
    }
    nim_comp::WebView2* web_ = nullptr;
};
}

ui::WindowImplBase* CreateWebGallery()
{
    return new WebGallery;
}
