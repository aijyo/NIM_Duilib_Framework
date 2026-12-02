#pragma once

#include "duilib/UIlib.h"

namespace ui {

class SearchComboBox : public HBox {
public:
    SearchComboBox();
    ~SearchComboBox() override;
    void SetAttribute(const std::wstring& name, const std::wstring& value) override;
    void SetItems(const std::vector<std::wstring>& items);
    const std::vector<std::wstring>& GetItems() const { return items_; }
    std::vector<int> FindMatches(const std::wstring& query) const;
    bool SelectItem(int index, bool notify = true);
    int GetCurSel() const { return selected_; }
    void AttachSelect(const EventCallback& callback) { OnEvent[kEventSelect] += callback; }
    RichEdit* GetEditor() const;
    void OpenDropDown();
    void CloseDropDown();
    bool IsDropDownOpen() const { return list_ != nullptr; }
    void SetInternVisible(bool visible) override;
    void SetVisible(bool visible) override;
    void SetEnabled(bool enabled) override;

private:
    class Editor;
    void DoInit() override;
    int initial_selection_ = -1;
    void Paint(IRenderContext* render, const UiRect& rect) override;
    bool HandleKey(WPARAM key);
    void ShowMatches(const std::wstring& query);
    void SetPopupFont();
    void RestoreSelection();
    bool OnEditChanged();
    void AcceptMatch(int row);
    void DrawRow(const DRAWITEMSTRUCT& draw) const;
    static LRESULT CALLBACK ListProc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
    static LRESULT CALLBACK OwnerProc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);

    Editor* edit_;
    Button* arrow_;
    HWND list_ = nullptr;
    uint64_t popup_skin_version_ = 0;
    HWND owner_ = nullptr;
    std::vector<std::wstring> items_;
    std::vector<int> matches_;
    std::wstring empty_text_ = L"No results";
    std::wstring empty_text_id_;
    std::wstring row_highlight_, row_text_, row_background_;
    int hovered_row_ = -1;
    int selected_ = -1;
    bool writing_ = false;
};

} // namespace ui
