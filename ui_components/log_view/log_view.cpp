#include "stdafx.h"
#include "log_view.h"
#include <shlwapi.h>

namespace ui {
LogView::LogView()
{
    SetColumns({{L"Log", 300, EditorType::Text}});
    SetEditable(true);
    SetAttribute(L"stretchlastcolumn", L"true");
    SetProjectionReader([this](int row, int) { return entries_[visible_[row] - first_].text; });
}

LogView::Id LogView::IdAt(int row) const
{
    return row >= 0 && static_cast<size_t>(row) < visible_.size() ? visible_[row] : 0;
}

int LogView::RowFor(Id id) const
{
    if (!id) return -1;
    auto it = std::lower_bound(visible_.begin(), visible_.end(), id);
    return it != visible_.end() && *it == id ? static_cast<int>(it - visible_.begin()) : -1;
}

bool LogView::Matches(const Entry& entry) const
{
    return entry.level >= minimum_ && (query_.empty() || ::StrStrIW(entry.text.c_str(), query_.c_str()));
}

LogView::Bookmark LogView::SaveBookmark() const
{
    Bookmark s;
    for (int row : GetSelectedRows()) s.selected.push_back(IdAt(row));
    s.focused = IdAt(GetFocusedRow());
    s.anchor = IdAt(GetAnchorRow());
    const int offset = GetScrollPos().cy;
    s.top = IdAt(offset / GetRowPixelHeight());
    s.topOffset = offset % GetRowPixelHeight();
    if (auto* editor = dynamic_cast<RichEdit*>(GetActiveEditor())) {
        s.editing = IdAt(GetEditingRow());
        editor->GetSel(s.selection);
    }
    return s;
}

void LogView::Trim()
{
    while (entries_.size() > static_cast<size_t>(capacity_)) {
        entries_.pop_front();
        ++first_;
    }
    while (!visible_.empty() && visible_.front() < first_) visible_.pop_front();
}

void LogView::Restore(const Bookmark& s)
{
    std::vector<int> selected;
    for (Id id : s.selected) {
        int row = RowFor(id);
        if (row >= 0) selected.push_back(row);
    }
    int edit = RowFor(s.editing);
    if (IsEditing() && GetEditingRow() != edit) CancelEdit();
    RefreshProjectedRows(static_cast<int>(visible_.size()), &selected, RowFor(s.focused), RowFor(s.anchor));
    if (!IsEditing() && edit >= 0 && GetWindow() && BeginEdit(edit, 0)) {
        auto range = s.selection;
        static_cast<RichEdit*>(GetActiveEditor())->SetSel(range);
    }
    if (IsFollowingTail()) RefreshTail();
    else if (!visible_.empty() && s.top) {
        auto it = std::lower_bound(visible_.begin(), visible_.end(), s.top);
        int row = static_cast<int>(it - visible_.begin());
        SetScrollPosY(row * GetRowPixelHeight() + (it != visible_.end() && *it == s.top ? s.topOffset : 0));
    }
}

void LogView::AppendBatch(std::vector<Entry> batch)
{
    if (batch.empty()) return;
    const bool trims = batch.size() > static_cast<size_t>(capacity_) - entries_.size();
    Bookmark state;
    if (trims) state = SaveBookmark();
    for (auto& entry : batch) {
        Id id = first_ + entries_.size();
        if (Matches(entry)) visible_.push_back(id);
        entries_.push_back(std::move(entry));
        Trim();
    }
    updating_ = true;
    if (trims) Restore(state);
    else {
        RefreshProjectedRows(static_cast<int>(visible_.size()), nullptr, GetFocusedRow(), GetAnchorRow());
        RefreshTail();
    }
    updating_ = false;
}

bool LogView::SetCapacity(int capacity)
{
    if (capacity <= 0 || capacity > MaxProjectedRows()) return false;
    if (capacity == capacity_) return true;
    if (static_cast<size_t>(capacity) < entries_.size()) {
        auto state = SaveBookmark();
        capacity_ = capacity;
        Trim();
        updating_ = true;
        Restore(state);
        updating_ = false;
    } else capacity_ = capacity;
    return true;
}

void LogView::SetFilter(Level minimum, const std::wstring& contains)
{
    if (minimum == minimum_ && contains == query_) return;
    auto state = SaveBookmark();
    query_ = contains;
    minimum_ = minimum;
    visible_.clear();
    for (size_t i = 0; i < entries_.size(); ++i)
        if (Matches(entries_[i])) visible_.push_back(first_ + i);
    updating_ = true;
    Restore(state);
    updating_ = false;
}

void LogView::Clear()
{
    CancelEdit();
    first_ += entries_.size();
    entries_.clear();
    visible_.clear();
    updating_ = true;
    Restore(Bookmark());
    updating_ = false;
    at_tail_ = true;
}

void LogView::RefreshTail()
{
    if (IsFollowingTail()) SetScrollPosY(GetScrollRange().cy);
}

void LogView::SetFollowTail(bool follow)
{
    follow_enabled_ = follow;
    at_tail_ = follow;
    RefreshTail();
}

void LogView::SetPos(UiRect rect)
{
    bool previous = updating_;
    updating_ = true;
    DataGrid::SetPos(rect);
    if (!previous) RefreshTail();
    updating_ = previous;
}

void LogView::SetScrollPos(CSize pos)
{
    const int before = GetScrollPos().cy;
    DataGrid::SetScrollPos(pos);
    if (!updating_ && GetScrollPos().cy != before)
        at_tail_ = GetScrollPos().cy == GetScrollRange().cy;
}

bool LogView::BeginEdit(int row, int column)
{
    if (column != 0 || GetColumns().empty() || GetColumns()[0].editor != EditorType::Text ||
        !GetWindow() || !DataGrid::BeginEdit(row, column)) return false;
    edited_id_ = IdAt(row);
    auto* editor = dynamic_cast<RichEdit*>(GetActiveEditor());
    if (editor) editor->SetReadOnly(true);
    return editor != nullptr;
}

void LogView::OnSelecting(bool, bool)
{
    copied_id_ = 0;
    copied_part_.clear();
}

void LogView::OnClosingEditor()
{
    if (auto* editor = dynamic_cast<RichEdit*>(GetActiveEditor())) {
        copied_id_ = edited_id_;
        copied_part_ = editor->GetSelText();
    }
    edited_id_ = 0;
}

std::wstring LogView::GetAllText() const
{
    std::wstring text;
    for (size_t i = 0; i < entries_.size(); ++i) {
        if (i) text += L"\r\n\r\n";
        text += entries_[i].text;
    }
    return text;
}

std::wstring LogView::GetSelectedText() const
{
    if (auto* editor = dynamic_cast<RichEdit*>(GetActiveEditor())) {
        auto text = editor->GetSelText();
        if (!text.empty()) return text;
    } else if (!copied_part_.empty()) {
        const int row = RowFor(copied_id_);
        if (row >= 0 && IsSourceRowSelected(row) && !GetVisibleCellRect(row, 0).IsRectEmpty())
            return copied_part_;
    }
    std::wstring text;
    bool first = true;
    for (int row : GetSelectedRows()) {
        if (!first) text += L"\r\n\r\n";
        first = false;
        text += entries_[visible_[row] - first_].text;
    }
    return text;
}

bool LogView::CopySelectionToClipboard() const
{
    auto text = GetSelectedText();
    return !text.empty() && CopyTextToClipboard(text);
}

bool LogView::CopyAllToClipboard() const
{
    auto text = GetAllText();
    return !text.empty() && CopyTextToClipboard(text);
}

std::wstring LogView::GetHeaderText(int) const
{
    return header_text_;
}

void LogView::SetAttribute(const std::wstring& name, const std::wstring& value)
{
    if (name == L"headertext") {
        header_text_ = value;
        Invalidate();
    } else if (name == L"capacity") {
        wchar_t* end = nullptr;
        long n = std::wcstol(value.c_str(), &end, 10);
        if (end != value.c_str() && !*end && n > 0) SetCapacity(static_cast<int>(n));
    } else if (name == L"followtail") {
        SetFollowTail(value == L"true");
    } else if (name == L"minlevel") {
        if (value == L"debug") SetFilter(Level::Debug, query_);
        else if (value == L"info") SetFilter(Level::Info, query_);
        else if (value == L"warning") SetFilter(Level::Warning, query_);
        else if (value == L"error") SetFilter(Level::Error, query_);
    } else if (name == L"filtertext") SetFilter(minimum_, value);
    else if (name != L"pagesize" && name != L"editors" && name != L"editable" && name != L"columns") {
        DataGrid::SetAttribute(name, value);
    }
}
} // namespace ui
