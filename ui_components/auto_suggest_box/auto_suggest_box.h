#pragma once

#include "../search_fields/search_fields.h"
#include "../flyout/flyout.h"
#include <cstdint>
#include <functional>

namespace ui {

class AutoSuggestBox : public SearchBox {
public:
    struct Item { std::wstring key, label; };
    using RequestId = std::uint64_t;
    using QueryCallback = std::function<void(RequestId, const std::wstring& query)>;
    // The key is empty when the user submits the input without choosing a suggestion.
    using SubmitCallback = std::function<void(const std::wstring& text, const std::wstring& key)>;

    AutoSuggestBox();
    ~AutoSuggestBox() override;
    void SetQueryCallback(QueryCallback callback);
    void SetSubmitCallback(SubmitCallback callback) { submit_ = std::move(callback); }
    // Apply synchronous results directly or post asynchronous results to the UI thread.
    // Returns false for stale requests or a list with empty/duplicate keys.
    bool SetSuggestions(RequestId request, const std::vector<Item>& suggestions);
    bool IsDropDownOpen() const { return popup_.IsOpen(); }
    HWND GetPopupHWND() const { return popup_.GetPopupHWND(); }
    void CloseDropDown();
    void SetVisible(bool visible) override;
    void SetInternVisible(bool visible) override;
    void SetEnabled(bool enabled) override;
    void SetAttribute(const std::wstring& name, const std::wstring& value) override;

private:
    class SuggestionLayout;
    void AddSuggestionRow();
    void OnQueryUpdated(bool notify) override;
    bool CanQuery() const;
    void RequestSuggestions();
    bool HandleEditorEvent(EventArgs* event);
    void Highlight(int row);
    void Submit(int row);
    static LRESULT CALLBACK OwnerProc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);

    QueryCallback query_;
    SubmitCallback submit_;
    RequestId generation_ = 0, pending_ = 0;
    HWND owner_ = nullptr;
    std::vector<Item> items_;
    int highlighted_ = -1;
    int open_direction_ = 0;
    int item_height_ = 32, max_visible_ = 6, min_query_length_ = 1, popup_width_ = 0;
    std::wstring row_class_, popup_class_;
    SuggestionLayout* row_layout_;
    ListBox* rows_;
    int row_stride_ = 1;
    bool rebuild_rows_ = false;
    Flyout popup_;
};

} // namespace ui
