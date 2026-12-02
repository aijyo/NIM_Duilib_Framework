#pragma once

#include "duilib/UIlib.h"
#include <set>

namespace ui {

class Flyout;
class Tag;

class SearchBox : public HBox {
public:
    SearchBox();
    const std::wstring& GetText() const { return query_; }
    void SetText(const std::wstring& query, bool notify = true);
    void Clear(bool notify = true) { SetText(L"", notify); }
    RichEdit* GetEditor() const;
    void SetFocus() override;
    void AttachQueryChange(const EventCallback& callback) { OnEvent[kEventTextChange] += callback; }
    void AttachSubmit(const EventCallback& callback) { OnEvent[kEventReturn] += callback; }
    void SetAttribute(const std::wstring& name, const std::wstring& value) override;
    bool IsComposing() const;

protected:
    virtual void OnQueryUpdated(bool notify);

private:
    class Editor;
    void UpdateQuery(const std::wstring& text, bool notify);
    void Paint(IRenderContext* render, const UiRect& rect) override;
    Editor* edit_;
    Button* clear_;
    std::wstring query_;
    bool updating_ = false;
};

class MultiSelectComboBox : public HBox {
public:
    struct Item { std::wstring key, label; };
    MultiSelectComboBox();
    ~MultiSelectComboBox() override;
    // Keys must be unique and nonempty. Replacing the list retains surviving selections.
    bool SetItems(const std::vector<Item>& items, bool notify = true);
    const std::vector<Item>& GetItems() const { return items_; }
    // Results follow item order. Unknown keys are rejected without changing the selection.
    std::vector<std::wstring> GetSelectedKeys() const;
    bool SetSelectedKeys(const std::vector<std::wstring>& keys, bool notify = true);
    bool SetChecked(const std::wstring& key, bool checked, bool notify = true);
    void ClearSelection(bool notify = true);
    void AttachSelectionChange(const EventCallback& callback) { OnEvent[kEventSelect] += callback; }
    bool OpenDropDown();
    void CloseDropDown();
    bool IsDropDownOpen() const;
    void SetPos(UiRect rect) override;
    void SetFocus() override;
    void SetEnabled(bool enabled) override;
    void SetVisible(bool visible) override;
    void SetInternVisible(bool visible) override;
    void SetAttribute(const std::wstring& name, const std::wstring& value) override;

private:
    void Paint(IRenderContext* render, const UiRect& rect) override;
    void BuildContents();
    void FilterRows();
    void FocusRow(int from, int direction);
    void Refresh(bool notify);
    void RefreshTags(int width);
    Tag* CreateTag();
    std::vector<Tag*> tags_;
    std::wstring tag_class_;
    int tag_width_ = 76;
    bool show_tags_ = false;
    Button* summary_;
    Button* count_;
    Button* arrow_;
    std::vector<Item> items_;
    std::set<std::wstring> selected_, known_keys_;
    std::vector<std::wstring> initial_keys_;
    std::wstring prompt_, search_prompt_, empty_text_, clear_text_;
    std::wstring search_class_, row_class_, clear_class_;
    SearchBox* filter_ = nullptr;
    ListBox* rows_ = nullptr;
    Label* empty_ = nullptr;
    Button* clear_ = nullptr;
    std::unique_ptr<Flyout> flyout_;
};

} // namespace ui
