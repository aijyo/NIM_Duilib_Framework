#pragma once
#include "duilib/UIlib.h"
#include <functional>

namespace ui {

class RichTextRun : public Control {
public:
    RichTextRun();
    void SetAttribute(const std::wstring& name, const std::wstring& value) override;
private:
    friend class RichTextBlock;
    std::wstring text_, color_, highlight_, link_;
    bool bold_ = false;
};

// An inline document using the framework's windowless RichEdit text engine.
// Tab focuses the document, Left/Right select links and Enter/Space invokes one.
class RichTextBlock : public RichEdit {
public:
    using LinkCallback = std::function<void(const std::wstring&)>;
    RichTextBlock();
    ~RichTextBlock() override;
    void SetLinkCallback(LinkCallback callback) { callback_ = std::move(callback); }
    std::wstring GetPlainText() const;
    void SetText(const std::wstring& text) override;
    bool Add(Control* control) override;
    bool AddAt(Control* control, size_t index) override;
    bool Remove(Control* control) override;
    bool RemoveAt(size_t index) override;
    void RemoveAll() override;
    bool SetItemIndex(Control* control, size_t index) override;
    CSize EstimateSize(CSize available) override;
    UINT GetControlFlags() const override;
    void DoInit() override;
    void SetPos(UiRect rect) override;
    void Paint(IRenderContext* render, const UiRect& paint) override;
    void HandleMessage(EventArgs& event) override;
private:
    friend class RichTextRun;
    struct Link { long first, end; std::wstring key; };
    void MarkDirty();
    void SyncDocument();
    int LinkFromPoint(CPoint point) const;
    void SelectLink(int index);
    void InvokeLink(int index);
    std::wstring prefix_;
    std::vector<Link> links_;
    LinkCallback callback_;
    int active_ = -1, pressed_ = -1;
    uint64_t version_ = 0;
    bool dirty_ = true;
};

} // namespace ui
