#pragma once

#include "duilib/UIlib.h"
#include "../flyout/flyout.h"

namespace ui {

class SplitButton : public HBox {
public:
    struct Command {
        std::wstring key;
        std::wstring label;
        bool enabled;
        Command(const std::wstring& key, const std::wstring& label, bool enabled = true)
            : key(key), label(label), enabled(enabled) {}
    };
    using CommandCallback = std::function<void(const std::wstring&)>;

    SplitButton();
    bool SetItems(const std::vector<Command>& items);
    const std::vector<Command>& GetItems() const { return items_; }
    bool SetCommandEnabled(const std::wstring& key, bool enabled);
    void AttachClick(const EventCallback& callback) { OnEvent[kEventClick] += callback; }
    void SetCommandCallback(CommandCallback callback) { on_command_ = std::move(callback); }
    bool OpenMenu();
    void CloseMenu() { flyout_.Close(); }
    bool IsMenuOpen() const { return flyout_.IsOpen(); }
    HWND GetPopupHWND() const { return flyout_.GetPopupHWND(); }

    void Activate() override;
    void SetFocus() override;
    void SetAttribute(const std::wstring& name, const std::wstring& value) override;
    void SetEnabled(bool enabled) override;
    void SetVisible_(bool visible) override;
    void SetInternVisible(bool visible) override;

private:
    class CommandButton;
    void BuildMenu();
    void FocusItem(int first, int direction);
    void Invoke(const std::wstring& key);
    void UpdateArrow();
    void Paint(IRenderContext* render, const UiRect& rect) override;

    CommandButton* primary_;
    Button* arrow_;
    std::vector<Command> items_;
    CommandCallback on_command_;
    Flyout flyout_;
    ListBox* list_ = nullptr;
    std::wstring menu_class_, item_class_;
    int popup_width_ = 176;
    int item_height_ = 32;
    bool was_open_on_press_ = false;
};

} // namespace ui
