#include "stdafx.h"
#include "ensemble_score.h"

namespace ui {
class EnsembleScore::Part : public MusicScore {
public:
    Part(EnsembleScore& score, size_t lane, bool numbered)
        : MusicScore(numbered ? Notation::Numbered : Notation::Staff, true), owner_(score), lane_(lane) {}
private:
    void UpdateSelectionDrag(CPoint start, CPoint point, bool finished) override
    {
        if (finished) owner_.EndDrag();
        else owner_.DragVoice(lane_, start, point);
    }
    SelectionDisplay GetSelectionDisplay() const override { return owner_.LaneDisplay(lane_); }
    void NotifyScoreChanged() override
    {
        // The document also accepts commands before the control is attached to a window.
        auto alive = GetWeakFlag();
        owner_.Commit(this, lane_ % owner_.parts_.size());
        if (!alive.expired()) MusicScore::NotifyScoreChanged();
    }
    void HandleMessage(EventArgs& event) override
    {
        if (event.Type == kEventKeyDown && IsEnabled() && IsKeyboardEnabled() && ::GetKeyState(VK_MENU) >= 0) {
            const bool ctrl = ::GetKeyState(VK_CONTROL) < 0;
            if (!ctrl && event.wParam == VK_RETURN) { owner_.InsertLineBreak(); return; }
            if (ctrl && (event.wParam == 'Z' || event.wParam == 'Y')) {
                owner_.Restore(event.wParam == 'Y' || ::GetKeyState(VK_SHIFT) < 0);
                return;
            }
        }
        MusicScore::HandleMessage(event);
    }
    EnsembleScore& owner_;
    size_t lane_;
};

EnsembleScore::EnsembleScore() : sheet_(new ListBox), gutter_(new ListBox)
{
    Add(gutter_);
    Add(sheet_);
    gutter_->SetFixedWidth(87);
    gutter_->SetBkColor(L"#f3f7f3");
    gutter_->EnableScrollBar(true, false);
    sheet_->EnableScrollBar(true, true);
    sheet_->GetHorizontalScrollBar()->SetAttribute(L"autohidescroll", L"false");
    sheet_->SetDefaultDisplayScrollbar(true);
    for (auto box : {sheet_, gutter_}) box->SetAttribute(L"childmargin", L"12");
    sheet_->AttachScrollChange([this](EventArgs*) {
        gutter_->SetScrollPosY(sheet_->GetScrollPos().cy);
        return true;
    });
    gutter_->AttachScrollChange([this](EventArgs*) {
        sheet_->SetScrollPosY(gutter_->GetScrollPos().cy);
        return true;
    });
}

void EnsembleScore::SetAttribute(const std::wstring& name, const std::wstring& value)
{
    if (name == L"notation") SetNumbered(value == L"jianpu");
    else if (name == L"readonly") SetReadOnly(value == L"true");
    else HBox::SetAttribute(name, value);
}

bool EnsembleScore::SetVoices(std::vector<music::Voice> voices)
{
    if (voices.size() > music::MaxVoices) return false;
    StaffView parser;
    for (auto& voice : voices) {
        if (!parser.SetScore(voice.score)) return false;
        voice.score = parser.GetScore();
    }
    Stop();
    voices_ = std::move(voices);
    cursors_.assign(voices_.size(), Cursor{});
    current_ = 0;
    undo_.clear();
    redo_.clear();
    BuildParts();
    return true;
}

bool EnsembleScore::SetVoiceScore(size_t voice, const std::wstring& score)
{
    if (voice >= parts_.size()) return false;
    const auto cursor = GetVoiceCursor(voice);
    if (!parts_[voice]->SetScore(score)) return false;
    auto text = parts_[voice]->GetScore();
    if (voices_[voice].score == text) return true;
    Stop();
    voices_[voice].score = std::move(text);
    parts_[voice]->SetCursor(cursor);
    cursors_[voice] = parts_[voice]->GetCursor();
    undo_.clear();
    redo_.clear();
    ArrangeScore();
    if (voice == current_) SelectVoice(voice, cursors_[voice], false);
    return true;
}

void EnsembleScore::SetReadOnly(bool readOnly)
{
    readOnly_ = readOnly;
    for (auto* lane : lanes_) lane->SetReadOnly(readOnly);
}

void EnsembleScore::SetNumbered(bool numbered)
{
    if (numbered == numbered_) return;
    const auto cursor = GetCursor();
    const bool focused = active_ && active_->IsFocused();
    numbered_ = numbered;
    BuildParts();
    SelectVoice(current_, cursor, focused);
}

bool EnsembleScore::InsertLineBreak()
{
    return active_ && active_->InsertLineBreaks(grid_.BreaksToInsert(current_, active_->GetSelection()));
}

void EnsembleScore::SetHistoryCallbacks(std::function<void()> beforeEdit, std::function<bool(bool)> restore)
{
    beforeEdit_ = std::move(beforeEdit);
    restore_ = std::move(restore);
    undo_.clear();
    redo_.clear();
}

void EnsembleScore::RememberEdit()
{
    if (beforeEdit_) beforeEdit_();
    if (restore_) return;
    if (undo_.size() == 64) undo_.erase(undo_.begin());
    undo_.push_back({current_, voices_[current_].score, GetCursor()});
    redo_.clear();
}

bool EnsembleScore::Undo() { return Restore(false); }
bool EnsembleScore::Redo() { return Restore(true); }

bool EnsembleScore::Restore(bool redo)
{
    if (IsReadOnly()) return false;
    if (restore_) return restore_(redo);
    auto& from = redo ? redo_ : undo_;
    auto& to = redo ? undo_ : redo_;
    if (from.empty()) return false;
    Stop();
    auto state = std::move(from.back());
    from.pop_back();
    auto& voice = voices_[state.voice];
    auto cursor = GetVoiceCursor(state.voice);
    to.push_back({state.voice, std::move(voice.score), cursor});
    voice.score = std::move(state.score);
    parts_[state.voice]->SetScore(voice.score);
    ArrangeScore();
    SelectVoice(state.voice, state.cursor);
    if (GetWindow()) GetWindow()->SendNotify(this, kEventValueChange);
    return true;
}

void EnsembleScore::Commit(MusicScore* source, size_t voice)
{
    Stop();
    const auto cursor = source->GetCursor();
    voices_[voice].score = source->GetScore();
    parts_[voice]->SetScoreSnapshot(*source);
    ArrangeScore();
    SelectVoice(voice, cursor, source->IsFocused());
    if (GetWindow()) GetWindow()->SendNotify(this, kEventValueChange);
}

EnsembleScore::Cursor EnsembleScore::GetVoiceCursor(size_t voice) const
{
    if (voice >= cursors_.size()) return {};
    return voice == current_ ? GetCursor() : cursors_[voice];
}

bool EnsembleScore::Activate(size_t voice, MusicScore* part)
{
    const size_t old = current_;
    if (old != voice && active_) cursors_[old] = active_->GetCursor();
    current_ = voice;
    active_ = part;
    if (old != voice) {
        for (size_t i = 0; i < lanes_.size(); i += parts_.size()) {
            static_cast<Button*>(gutter_->GetItemAt(i + old))->SetStateColor(kControlStateNormal, L"#eff4f1");
            static_cast<Button*>(gutter_->GetItemAt(i + voice))->SetStateColor(kControlStateNormal, L"#cbeae0");
        }
    }
    sheet_->Invalidate();
    return old != voice;
}

void EnsembleScore::ArrangeScore()
{
    EndDrag();
    grid_ = music::ArrangeFullScore(parts_);
    const size_t count = parts_.size();
    const size_t needed = grid_.systems.size() * count;
    while (lanes_.size() < needed) AddLane(lanes_.size() % count);
    for (size_t i = 0; i < lanes_.size(); ++i) {
        lanes_[i]->SetScoreSnapshot(*parts_[i % count]);
        lanes_[i]->SetVisible(i < needed);
        gutter_->GetItemAt(i)->SetVisible(i < needed);
    }
    for (size_t v = 0; v < count; ++v) {
        auto layout = std::make_shared<MusicScore::HorizontalLayout>(grid_.rows[v]);
        for (size_t s = 0; s < grid_.systems.size(); ++s) {
            size_t i = s * count + v;
            auto part = lanes_[i];
            auto system = grid_.systems[s].voices[v];
            part->SetMinWidth(system.width);
            part->SetHorizontalSystem(layout, system);
            gutter_->GetItemAt(i)->SetFixedHeight(part->EstimateSize(CSize(0, 0)).cy, false);
        }
    }
    if (sheet_->GetPos().GetHeight() > 0) {
        sheet_->SetPos(sheet_->GetPos());
        gutter_->SetPos(gutter_->GetPos());
        gutter_->SetScrollPosY(sheet_->GetScrollPos().cy);
        sheet_->Invalidate();
        gutter_->Invalidate();
    }
}

void EnsembleScore::BuildParts()
{
    EndDrag();
    active_ = nullptr;
    playbackSystem_ = NoLane;
    parts_.clear();
    lanes_.clear();
    sheet_->RemoveAll();
    gutter_->RemoveAll();
    for (size_t i = 0; i < voices_.size(); ++i) {
        AddLane(i);
        parts_.push_back(lanes_.back());
    }
    if (parts_.empty()) { grid_ = {}; return; }
    ArrangeScore();
    active_ = parts_[current_];
}

void EnsembleScore::AddLane(size_t i)
{
    const size_t lane = lanes_.size();
    auto name = new Button;
    gutter_->Add(name);
    name->ApplyAttributeList(L"width=\"stretch\" align=\"left,vcenter\" textpadding=\"12,0,8,0\" font=\"system_bold_14\" normaltextcolor=\"#1a4639\" hotcolor=\"#daebe3\" borderround=\"5,5\" cursortype=\"hand\"");
    name->SetText(voices_[i].name);
    name->SetStateColor(kControlStateNormal, i == current_ ? L"#cbeae0" : L"#eff4f1");
    name->AttachClick([this, i, lane](EventArgs*) {
        SelectVoice(i, {grid_.systems[lane / parts_.size()].voices[i].first, 0, 0});
        return true;
    });
    auto part = new Part(*this, lane, numbered_);
    part->SetReadOnly(readOnly_);
    sheet_->Add(part);
    lanes_.push_back(part);
    part->ApplyAttributeList(L"width=\"stretch\" height=\"auto\" meter=\"4/4\" inkcolor=\"#203a32\" staffcolor=\"#84938b\" selectioncolor=\"#6041b890\" font=\"system_bold_18\"");
    if (i < parts_.size()) part->SetScoreSnapshot(*parts_[i]);
    else part->SetScore(voices_[i].score);
    part->SetSelection(0);
    part->AttachSetFocus([this, part, i](EventArgs*) {
        const bool changed = Activate(i, part);
        if (changed && GetWindow()) GetWindow()->SendNotify(this, kEventSelect);
        return true;
    });
    part->SetBeforeEditCallback([this] { RememberEdit(); });
    part->AttachAllEvents([this](EventArgs* event) {
        if (event->Type == kEventKeyUp && playbackSystem_ == NoLane) FollowSelection();
        if (event->Type == kEventMouseButtonDown || event->Type == kEventKeyDown ||
            event->Type == kEventChar) sheet_->Invalidate();
        return true;
    });
}

UiRect EnsembleScore::DragViewport() const
{
    auto rect = sheet_->GetPaddingPos();
    auto offset = sheet_->GetScrollOffset();
    rect.Offset(-offset.x, -offset.y);
    auto vertical = sheet_->GetVerticalScrollBar();
    auto horizontal = sheet_->GetHorizontalScrollBar();
    if (vertical && vertical->IsVisible()) rect.right -= vertical->GetFixedWidth();
    if (horizontal && horizontal->IsVisible()) rect.bottom -= horizontal->GetFixedHeight();
    return rect;
}

void EnsembleScore::EndDrag()
{
    if (dragLane_ == NoLane) return;
    dragTimer_.Cancel();
    dragLane_ = NoLane;
    sheet_->Invalidate();
}

void EnsembleScore::DragVoice(size_t lane, CPoint start, CPoint point)
{
    if (lane >= grid_.systems.size() * parts_.size() ||
        active_ != lanes_[lane]) return;
    if (dragLane_ == NoLane) TimerManager::GetInstance()->AddCancelableTimer(dragTimer_.GetWeakFlag(),
        [this] { ScrollDrag(); }, 40, TimerManager::REPEAT_FOREVER);
    dragLane_ = lane;
    dragStart_ = start;
    auto scroll = lanes_[lane]->GetScrollOffset();
    dragPointer_ = CPoint(point.x - scroll.x, point.y - scroll.y);
    UpdateDrag();
}

void EnsembleScore::UpdateDrag()
{
    const auto rect = DragViewport();
    if (rect.IsRectEmpty()) return;
    dragTip_ = dragPointer_;
    dragTip_.x = (std::max)(rect.left, (std::min)(rect.right - 1, dragTip_.x));
    dragTip_.y = (std::max)(rect.top, (std::min)(rect.bottom - 1, dragTip_.y));
    auto part = lanes_[dragLane_];
    dragTip_.Offset(part->GetScrollOffset());
    const size_t count = parts_.size(), voice = dragLane_ % count, origin = dragLane_ / count;
    size_t s = origin;
    while (s + 1 < grid_.systems.size() && dragTip_.y >= lanes_[(s + 1) * count + voice]->GetPos().top) ++s;
    while (s && dragTip_.y < lanes_[(s - 1) * count + voice]->GetPos().bottom) --s;
    dragSystem_ = s;
    const auto dpi = DpiManager::GetInstance()->GetScale();
    int from = MulDiv(dragStart_.x - part->GetPos().left, 100, dpi);
    int to = MulDiv(dragTip_.x - lanes_[s * count + voice]->GetPos().left, 100, dpi);
    part->SetCursor(grid_.DragRange(voice, origin, from, s, to));
    sheet_->Invalidate();
}

void EnsembleScore::ScrollDrag()
{
    if (dragLane_ == NoLane || !GetWindow() || !IsVisible() || ::GetCapture() != GetWindow()->GetHWND()) { EndDrag(); return; }
    auto rect = DragViewport();
    int step = 16;
    DpiManager::GetInstance()->ScaleInt(step);
    auto delta = [step](int pos, int low, int high) {
        if (pos < low + step / 2) return -step;
        return pos >= high - step / 2 ? step : 0;
    };
    auto before = sheet_->GetScrollPos();
    const int dx = delta(dragPointer_.x, rect.left, rect.right);
    const int dy = delta(dragPointer_.y, rect.top, rect.bottom);
    if (!dx && !dy) return;
    sheet_->SetScrollPos(CSize(before.cx + dx, before.cy + dy));
    auto after = sheet_->GetScrollPos();
    if (after.cx != before.cx || after.cy != before.cy) UpdateDrag();
}

MusicScore::SelectionDisplay EnsembleScore::LaneDisplay(size_t lane) const
{
    MusicScore::SelectionDisplay display;
    if (parts_.empty() || !active_ || lane % parts_.size() != current_) return display;
    display.range = active_->GetCursor();
    if (dragLane_ == NoLane) return display;
    const size_t s = lane / parts_.size(), origin = dragLane_ / parts_.size();
    const size_t first = (std::min)(origin, dragSystem_), last = (std::max)(origin, dragSystem_);
    if (s < first || s > last) return display;
    if (first == last) {
        display.frame = UiRect(dragStart_.x, dragStart_.y, dragTip_.x, dragTip_.y);
        display.frame.Normalize();
        ++display.frame.right;
        ++display.frame.bottom;
    } else {
        const auto& system = grid_.systems[s].voices[current_];
        const auto& cols = grid_.rows[current_].symbols;
        const size_t lo = (std::max)(display.range.symbol, system.first);
        const size_t hi = (std::min)(display.range.rangeEnd, system.end);
        if (lo >= hi) return display;
        display.frame = lanes_[lane]->GetPos();
        const int dpi = DpiManager::GetInstance()->GetScale();
        const int x = display.frame.left;
        display.frame.left = x + MulDiv(cols[lo].left - system.offset, dpi, 100);
        display.frame.right = x + MulDiv(cols[hi - 1].right - system.offset, dpi, 100);
    }
    auto visible = DragViewport();
    visible.Offset(lanes_[lane]->GetScrollOffset());
    display.frame.Intersect(visible);
    return display;
}

void EnsembleScore::FollowX(int x)
{
    DpiManager::GetInstance()->ScaleInt(x);
    const int left = sheet_->GetScrollPos().cx;
    const int width = sheet_->GetPos().GetWidth();
    if (width > 0 && (x < left + 8 || x > left + width - 30))
        sheet_->SetScrollPosX((std::max)(0, x - width / 4));
}

void EnsembleScore::FollowSelection()
{
    if (active_) SelectVoice(current_, GetCursor(), false);
}

void EnsembleScore::RevealLane(MusicScore* lane)
{
    auto rect = lane->GetPos();
    rect.left = sheet_->GetPos().left + sheet_->GetScrollPos().cx;
    rect.right = rect.left + 1;
    sheet_->EnsureVisible(rect);
}

void EnsembleScore::SelectVoice(size_t voice, Cursor cursor, bool takeFocus)
{
    if (voice >= parts_.size()) return;
    size_t s = grid_.SystemForSymbol(voice, cursor.symbol);
    auto part = lanes_[s * parts_.size() + voice];
    part->SetCursor(cursor);
    const bool moveFocus = takeFocus || (active_ != part && active_ && active_->IsFocused());
    const bool changed = Activate(voice, part);
    if (moveFocus && GetWindow() && IsVisible()) part->SetFocus();
    RevealLane(part);
    const auto& range = grid_.systems[s].voices[voice];
    const auto& columns = grid_.rows[voice].symbols;
    FollowX(cursor.symbol < range.end ? columns[cursor.symbol].anchor - range.offset : range.caret);
    if (changed && GetWindow()) GetWindow()->SendNotify(this, kEventSelect);
}

void EnsembleScore::SetPlaybackTick(long long tick, const std::vector<int>& positions, int soloVoice)
{
    if (positions.size() != parts_.size() || parts_.empty() || soloVoice < -1 || soloVoice >= static_cast<int>(parts_.size())) return;
    const size_t s = grid_.SystemAtTick(tick);
    const int x = grid_.PlayheadX(tick) - grid_.systems[s].voices.front().offset;
    for (size_t i = 0; i < grid_.systems.size() * parts_.size(); ++i) {
        size_t v = i % parts_.size();
        bool visible = i / parts_.size() == s;
        lanes_[i]->SetPlaybackPosition(visible ? positions[v] : -1);
        lanes_[i]->SetPlayheadX(visible && (soloVoice < 0 || static_cast<int>(v) == soloVoice) ? x : -1);
    }
    if (s != playbackSystem_) {
        playbackSystem_ = s;
        RevealLane(lanes_[s * parts_.size() + (soloVoice < 0 ? 0 : soloVoice)]);
    }
    FollowX(x);
}

void EnsembleScore::ClearPlayback()
{
    playbackSystem_ = NoLane;
    for (auto part : lanes_) {
        part->SetPlaybackPosition(-1);
        part->SetPlayheadX(-1);
    }
}
} // namespace ui
