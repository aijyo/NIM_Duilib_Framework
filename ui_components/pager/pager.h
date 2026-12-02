#pragma once

#include "duilib/UIlib.h"
#include "../flyout/flyout.h"

namespace ui {

// One-based pagination for either a local view or a host-provided page of records.
class Pager : public HBox {
public:
    using PageRequest = std::function<bool(int page, int pageSize)>;

    Pager();
    int GetTotal() const { return total_; }
    int GetPage() const { return page_; }
    int GetPageSize() const { return page_size_; }
    int GetPageCount() const;
    const std::vector<int>& GetPageSizes() const { return sizes_; }
    // Update the displayed state without requesting data. Empty results display page 0.
    void SetState(int total, int page, int pageSize);
    void SetPageSizes(const std::vector<int>& sizes);
    void SetPageRequest(PageRequest callback) { request_ = std::move(callback); }
    bool RequestPage(int page, int pageSize);

    Button* GetPreviousButton() const { return previous_; }
    Button* GetNextButton() const { return next_; }
    Button* GetSizeButton() const { return size_button_; }
    void SetEnabled(bool enabled) override;
    void SetVisible_(bool visible) override;
    void SetInternVisible(bool visible) override;
    void SetAttribute(const std::wstring& name, const std::wstring& value) override;

private:
    void Refresh();
    void OpenSizes();
    Label* summary_;
    Button* previous_;
    Button* next_;
    Button* size_button_;
    Flyout menu_;
    std::vector<int> sizes_{10, 20, 50};
    std::wstring item_class_;
    std::wstring summary_format_ = L"第 {page} / {pages} 页";
    std::wstring size_format_ = L"每页 {size} 条";
    PageRequest request_;
    unsigned state_revision_ = 0;
    int total_ = 0;
    int page_ = 0;
    int requested_page_ = 1;
    int page_size_ = 10;
};

} // namespace ui
