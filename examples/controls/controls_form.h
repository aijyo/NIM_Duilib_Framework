#pragma once

enum ThreadId
{
    kThreadUI,
    kThreadGlobalMisc
};

ui::WindowImplBase* CreateBasicForm();

class ControlForm : public ui::WindowImplBase
{
public:
    std::wstring GetSkinFolder() override;
    std::wstring GetSkinFile() override;
    std::wstring GetWindowClassName() const override;
    void InitWindow() override;
    LRESULT HandleMessage(UINT message, WPARAM w, LPARAM l) override;
    LRESULT OnClose(UINT msg, WPARAM wParam, LPARAM lParam, BOOL& handled) override;

    static const std::wstring kClassName;

private:
    void SelectPage(int index);
    void LayoutPage();

    ui::Label* page_host_ = nullptr;
    std::vector<HWND> pages_;
    HWND active_page_ = nullptr;
};
