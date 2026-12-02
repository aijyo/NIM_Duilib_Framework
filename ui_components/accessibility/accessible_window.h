#pragma once

#include "duilib/UIlib.h"
#include <oleacc.h>

namespace ui {

// Optional MSAA client-area provider for controls drawn into a shared HWND.
// Construct and register controls on their UI thread after the window is initialized.
class AccessibleWindow : private IUIMessageFilter {
public:
    explicit AccessibleWindow(Window& window);
    ~AccessibleWindow();
    AccessibleWindow(const AccessibleWindow&) = delete;
    AccessibleWindow& operator=(const AccessibleWindow&) = delete;

    // A non-empty action label exposes Control::Activate() as the default action.
    bool Add(Control& control, std::wstring name, LONG role, std::wstring action = {});
    bool Remove(Control& control);

private:
    class Provider;
    struct State;
    std::shared_ptr<State> state_;
    LRESULT MessageHandler(UINT message, WPARAM wp, LPARAM lp, BOOL& handled) override;
};

} // namespace ui
