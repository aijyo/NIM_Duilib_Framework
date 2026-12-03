#include "video_tile_overlay.h"
#include <algorithm>

namespace nim_video {
namespace {

std::wstring MakeInitials(const std::wstring& name) {
    if (name.empty()) return L"?";
    std::wstring out;
    bool take_next = true;
    for (wchar_t ch : name) {
        if (ch == L' ' || ch == L'_' || ch == L'-') {
            take_next = true;
            continue;
        }
        if (take_next) {
            out.push_back(ch);
            take_next = false;
            if (out.size() >= 2) break;
        }
    }
    if (out.empty()) out.push_back(name.front());
    return out;
}

}  // namespace

// ---------------------------------------------------------------------------
// VideoContextMenuWnd
// ---------------------------------------------------------------------------

void VideoContextMenuWnd::Popup(HWND owner_hwnd, POINT screen_pt, std::vector<VideoMenuItem> items) {
    if (items.empty()) return;
    auto* menu = new VideoContextMenuWnd();
    menu->ShowAt(owner_hwnd, screen_pt, std::move(items));
}

void VideoContextMenuWnd::ShowAt(HWND owner_hwnd, POINT screen_pt, std::vector<VideoMenuItem> items) {
    items_ = std::move(items);
    anchor_pt_ = screen_pt;

    const DWORD style = WS_POPUP | WS_CLIPSIBLINGS | WS_CLIPCHILDREN;
    const DWORD ex_style = WS_EX_TOOLWINDOW | WS_EX_TOPMOST;
    Create(owner_hwnd, L"VideoContextMenu", style, ex_style, true);
    if (!GetHWND()) {
        delete this;
        return;
    }

    // Measure desired size dynamically based on longest label.
    int max_chars = 24;
    int menu_h = 12;
    for (const auto& item : items_) {
        menu_h += item.separator ? 9 : 32;
        if (!item.separator) {
            max_chars = (std::max)(max_chars, static_cast<int>(item.text.size()) + 4);
        }
    }
    const int menu_w = (std::min)(340, (std::max)(232, max_chars * 8 + 32));

    // Clamp to target monitor work area.
    HMONITOR mon = ::MonitorFromPoint(anchor_pt_, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi = {};
    mi.cbSize = sizeof(mi);
    int x = anchor_pt_.x;
    int y = anchor_pt_.y;
    if (::GetMonitorInfoW(mon, &mi)) {
        if (x + menu_w > mi.rcWork.right) x = mi.rcWork.right - menu_w - 4;
        if (y + menu_h > mi.rcWork.bottom) y = anchor_pt_.y - menu_h;
        if (x < mi.rcWork.left) x = mi.rcWork.left + 4;
        if (y < mi.rcWork.top) y = mi.rcWork.top + 4;
    }

    ::SetWindowPos(GetHWND(), HWND_TOPMOST, x, y, menu_w, menu_h, SWP_SHOWWINDOW);
    ::SetFocus(GetHWND());
}

void VideoContextMenuWnd::BuildMenuDialog() {
    Init(GetHWND());

    auto* root = new ui::VBox();
    root->SetBkColor(L"#F5171D29");
    root->SetBorderColor(L"#FF334155");
    root->SetBorderSize(1);
    root->SetBorderRound({8, 8});
    root->GetLayout()->SetPadding({4, 6, 4, 6}, false);

    for (size_t i = 0; i < items_.size(); ++i) {
        const auto& item = items_[i];
        if (item.separator) {
            auto* sep = new ui::Control();
            sep->SetFixedHeight(1, false);
            sep->SetMargin({8, 4, 8, 4});
            sep->SetBkColor(L"#FF2E3A4E");
            sep->SetMouseEnabled(false);
            root->Add(sep);
            continue;
        }

        auto* btn = new ui::Button();
        btn->SetFixedHeight(32, false);
        btn->SetFixedWidth(DUI_LENGTH_STRETCH, false);
        btn->SetTextPadding({12, 0, 12, 0});
        btn->SetTextStyle(DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        btn->SetStateTextColor(ui::kControlStateNormal, item.enabled ? L"#FFF1F5F9" : L"#FF64748B");
        btn->SetStateTextColor(ui::kControlStateHot, L"#FFFFFFFF");
        btn->SetStateColor(ui::kControlStateHot, L"#FF2563EB");
        btn->SetStateColor(ui::kControlStatePushed, L"#FF1D4ED8");
        btn->SetBorderRound({5, 5});
        btn->SetEnabled(item.enabled);
        std::wstring label = (item.checked ? L"[v] " : L"    ") + item.text;
        btn->SetText(label);

        auto cb = item.on_click;
        btn->AttachClick([this, cb](ui::EventArgs*) {
            if (closing_) return true;
            closing_ = true;
            // Copy callback to stack & hide/close menu BEFORE invoking cb(),
            // because cb() may open a modal dialog (e.g. file picker) whose nested
            // message loop can process WM_CLOSE and destroy `this`.
            auto local_cb = cb;
            ::ShowWindow(GetHWND(), SW_HIDE);
            Close();
            if (local_cb) local_cb();
            return true;
        });
        root->Add(btn);
    }

    AttachDialog(root);
}

LRESULT VideoContextMenuWnd::OnKillFocus(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled) {
    if (!closing_) {
        closing_ = true;
        Close();
    }
    return __super::OnKillFocus(uMsg, wParam, lParam, bHandled);
}

LRESULT VideoContextMenuWnd::OnKeyDown(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled) {
    if (wParam == VK_ESCAPE && !closing_) {
        closing_ = true;
        Close();
        bHandled = TRUE;
        return 0;
    }
    return __super::OnKeyDown(uMsg, wParam, lParam, bHandled);
}

LRESULT VideoContextMenuWnd::HandleMessage(UINT uMsg, WPARAM wParam, LPARAM lParam) {
    if (uMsg == WM_CREATE) {
        BuildMenuDialog();
        return 0;
    }
    if (uMsg == WM_ACTIVATE && LOWORD(wParam) == WA_INACTIVE && !closing_) {
        closing_ = true;
        Close();
    }
    return __super::HandleMessage(uMsg, wParam, lParam);
}

// ---------------------------------------------------------------------------
// VideoTileOverlay
// ---------------------------------------------------------------------------

VideoTileOverlay::VideoTileOverlay() {
    SetMouseEnabled(true);
    SetMouseChildEnabled(true);
    SetBorderRound({8, 8});
    SetBorderSize(1);
    SetBorderColor(L"#FF2A3342");
}

void VideoTileOverlay::BuildOverlayUi(const std::wstring& template_xml) {
    if (ui_built_) return;
    ui_built_ = true;

    bool loaded_template = false;
    if (!template_xml.empty()) {
        // Attempt to fill from user-provided Duilib XML template.
        try {
            ui::GlobalManager::FillBoxWithCache(this, template_xml);
            loaded_template = (GetCount() > 0);
        } catch (...) {
            loaded_template = false;
        }
    }

    if (!loaded_template) {
        BuildDefaultUi();
    }
    WireStandardSubControls();
    UpdateVisualState();
}

void VideoTileOverlay::BuildDefaultUi() {
    // Center camera-off avatar card (mouse transparent so tile clicks still hit VideoTileOverlay).
    avatar_box_ = new ui::VBox();
    avatar_box_->SetName(L"tile_avatar_box");
    avatar_box_->SetFixedWidth(120, false);
    avatar_box_->SetFixedHeight(88, false);
    avatar_box_->SetHorAlignType(ui::kHorAlignCenter);
    avatar_box_->SetVerAlignType(ui::kVerAlignCenter);
    avatar_box_->SetMouseEnabled(false);
    avatar_box_->SetMouseChildEnabled(false);

    avatar_initials_ = new ui::Label();
    avatar_initials_->SetName(L"tile_avatar_initials");
    avatar_initials_->SetFixedWidth(56, false);
    avatar_initials_->SetFixedHeight(56, false);
    avatar_initials_->SetHorAlignType(ui::kHorAlignCenter);
    avatar_initials_->SetBkColor(L"#FF334155");
    avatar_initials_->SetBorderRound({28, 28});
    avatar_initials_->SetStateTextColor(ui::kControlStateNormal, L"#FFF8FAFC");
    avatar_initials_->SetTextStyle(DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    avatar_initials_->SetFont(L"system_bold_18");
    avatar_initials_->SetMouseEnabled(false);
    avatar_box_->Add(avatar_initials_);

    avatar_hint_ = new ui::Label();
    avatar_hint_->SetName(L"tile_avatar_hint");
    avatar_hint_->SetFixedWidth(120, false);
    avatar_hint_->SetFixedHeight(22, false);
    avatar_hint_->SetMargin({0, 6, 0, 0});
    avatar_hint_->SetStateTextColor(ui::kControlStateNormal, L"#FF94A3B8");
    avatar_hint_->SetTextStyle(DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    avatar_hint_->SetText(L"Camera Off");
    avatar_hint_->SetMouseEnabled(false);
    avatar_box_->Add(avatar_hint_);
    Add(avatar_box_);

    // Top-left status badge (shader pass / pinned / screen share).
    badge_top_left_ = new ui::Label();
    badge_top_left_->SetName(L"tile_badge_top_left");
    badge_top_left_->SetFixedWidth(DUI_LENGTH_AUTO, false);
    badge_top_left_->SetFixedHeight(22, false);
    badge_top_left_->SetMargin({8, 8, 0, 0});
    badge_top_left_->SetHorAlignType(ui::kHorAlignLeft);
    badge_top_left_->SetVerAlignType(ui::kVerAlignTop);
    badge_top_left_->SetBkColor(L"#B80F172A");
    badge_top_left_->SetBorderRound({5, 5});
    badge_top_left_->SetTextPadding({8, 0, 8, 0});
    badge_top_left_->SetStateTextColor(ui::kControlStateNormal, L"#FF38BDF8");
    badge_top_left_->SetTextStyle(DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    badge_top_left_->SetMouseEnabled(false);
    badge_top_left_->SetVisible(false);
    Add(badge_top_left_);

    // Top-right floating action bar (Mute / Pin / More Menu).
    hover_bar_ = new ui::HBox();
    hover_bar_->SetName(L"tile_hover_bar");
    hover_bar_->SetFixedWidth(DUI_LENGTH_AUTO, false);
    hover_bar_->SetFixedHeight(28, false);
    hover_bar_->SetMargin({0, 8, 8, 0});
    hover_bar_->SetHorAlignType(ui::kHorAlignRight);
    hover_bar_->SetVerAlignType(ui::kVerAlignTop);
    hover_bar_->GetLayout()->SetChildMargin(6);
    hover_bar_->SetMouseEnabled(false);
    hover_bar_->SetMouseChildEnabled(true);

    btn_mute_ = new ui::Button();
    btn_mute_->SetName(L"tile_btn_mute");
    btn_mute_->SetFixedWidth(56, false);
    btn_mute_->SetFixedHeight(26, false);
    btn_mute_->SetBorderRound({5, 5});
    btn_mute_->SetTextStyle(DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    btn_mute_->SetStateTextColor(ui::kControlStateNormal, L"#FFFFFFFF");
    btn_mute_->SetStateColor(ui::kControlStateNormal, L"#C4111827");
    btn_mute_->SetStateColor(ui::kControlStateHot, L"#E02563EB");
    btn_mute_->SetStateColor(ui::kControlStatePushed, L"#FF1D4ED8");
    btn_mute_->SetCursorType(ui::kCursorHand);
    btn_mute_->SetToolTipText(L"Toggle Mute");
    hover_bar_->Add(btn_mute_);

    btn_pin_ = new ui::Button();
    btn_pin_->SetName(L"tile_btn_pin");
    btn_pin_->SetFixedWidth(44, false);
    btn_pin_->SetFixedHeight(26, false);
    btn_pin_->SetBorderRound({5, 5});
    btn_pin_->SetTextStyle(DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    btn_pin_->SetStateTextColor(ui::kControlStateNormal, L"#FFFFFFFF");
    btn_pin_->SetStateColor(ui::kControlStateNormal, L"#C4111827");
    btn_pin_->SetStateColor(ui::kControlStateHot, L"#E02563EB");
    btn_pin_->SetStateColor(ui::kControlStatePushed, L"#FF1D4ED8");
    btn_pin_->SetCursorType(ui::kCursorHand);
    btn_pin_->SetText(L"Pin");
    btn_pin_->SetToolTipText(L"Pin / Spotlight Participant");
    hover_bar_->Add(btn_pin_);

    btn_more_ = new ui::Button();
    btn_more_->SetName(L"tile_btn_more");
    btn_more_->SetFixedWidth(28, false);
    btn_more_->SetFixedHeight(26, false);
    btn_more_->SetBorderRound({5, 5});
    btn_more_->SetTextStyle(DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    btn_more_->SetStateTextColor(ui::kControlStateNormal, L"#FFFFFFFF");
    btn_more_->SetStateColor(ui::kControlStateNormal, L"#C4111827");
    btn_more_->SetStateColor(ui::kControlStateHot, L"#E02563EB");
    btn_more_->SetStateColor(ui::kControlStatePushed, L"#FF1D4ED8");
    btn_more_->SetCursorType(ui::kCursorHand);
    btn_more_->SetText(L"...");
    btn_more_->SetToolTipText(L"More Actions");
    hover_bar_->Add(btn_more_);
    Add(hover_bar_);

    // Bottom-left name + mute state pill.
    auto* name_pill = new ui::HBox();
    name_pill->SetName(L"tile_name_pill");
    name_pill->SetFixedWidth(DUI_LENGTH_AUTO, false);
    name_pill->SetFixedHeight(24, false);
    name_pill->SetMargin({8, 0, 0, 8});
    name_pill->SetHorAlignType(ui::kHorAlignLeft);
    name_pill->SetVerAlignType(ui::kVerAlignBottom);
    name_pill->SetBkColor(L"#C40B1019");
    name_pill->SetBorderRound({5, 5});
    name_pill->GetLayout()->SetPadding({7, 0, 8, 0}, false);
    name_pill->GetLayout()->SetChildMargin(6);
    name_pill->SetMouseEnabled(false);
    name_pill->SetMouseChildEnabled(false);

    label_mic_dot_ = new ui::Label();
    label_mic_dot_->SetName(L"tile_mic_dot");
    label_mic_dot_->SetFixedWidth(16, false);
    label_mic_dot_->SetFixedHeight(16, false);
    label_mic_dot_->SetVerAlignType(ui::kVerAlignCenter);
    label_mic_dot_->SetBorderRound({8, 8});
    label_mic_dot_->SetTextStyle(DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    label_mic_dot_->SetStateTextColor(ui::kControlStateNormal, L"#FFFFFFFF");
    label_mic_dot_->SetMouseEnabled(false);
    name_pill->Add(label_mic_dot_);

    label_name_ = new ui::Label();
    label_name_->SetName(L"tile_name_label");
    label_name_->SetFixedWidth(DUI_LENGTH_AUTO, false);
    label_name_->SetFixedHeight(22, false);
    label_name_->SetVerAlignType(ui::kVerAlignCenter);
    label_name_->SetStateTextColor(ui::kControlStateNormal, L"#FFF8FAFC");
    label_name_->SetTextStyle(DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    label_name_->SetMouseEnabled(false);
    name_pill->Add(label_name_);

    Add(name_pill);

    // Bottom thin audio-level bar.
    auto* audio_track = new ui::Box();
    audio_track->SetFixedWidth(DUI_LENGTH_STRETCH, false);
    audio_track->SetFixedHeight(3, false);
    audio_track->SetMargin({8, 0, 8, 2});
    audio_track->SetVerAlignType(ui::kVerAlignBottom);
    audio_track->SetMouseEnabled(false);
    audio_track->SetMouseChildEnabled(false);

    audio_bar_fill_ = new ui::Control();
    audio_bar_fill_->SetName(L"tile_audio_bar");
    audio_bar_fill_->SetFixedWidth(0, false);
    audio_bar_fill_->SetFixedHeight(3, false);
    audio_bar_fill_->SetBkColor(L"#FF22C55E");
    audio_bar_fill_->SetMouseEnabled(false);
    audio_track->Add(audio_bar_fill_);
    Add(audio_track);
}

void VideoTileOverlay::WireStandardSubControls() {
    avatar_box_ = dynamic_cast<ui::Box*>(FindSubControl(L"tile_avatar_box"));
    avatar_initials_ = dynamic_cast<ui::Label*>(FindSubControl(L"tile_avatar_initials"));
    avatar_hint_ = dynamic_cast<ui::Label*>(FindSubControl(L"tile_avatar_hint"));
    badge_top_left_ = dynamic_cast<ui::Label*>(FindSubControl(L"tile_badge_top_left"));
    hover_bar_ = dynamic_cast<ui::Box*>(FindSubControl(L"tile_hover_bar"));
    btn_mute_ = dynamic_cast<ui::Button*>(FindSubControl(L"tile_btn_mute"));
    btn_pin_ = dynamic_cast<ui::Button*>(FindSubControl(L"tile_btn_pin"));
    btn_more_ = dynamic_cast<ui::Button*>(FindSubControl(L"tile_btn_more"));
    label_mic_dot_ = dynamic_cast<ui::Label*>(FindSubControl(L"tile_mic_dot"));
    label_name_ = dynamic_cast<ui::Label*>(FindSubControl(L"tile_name_label"));
    audio_bar_fill_ = FindSubControl(L"tile_audio_bar");

    if (btn_mute_) {
        btn_mute_->AttachClick([this](ui::EventArgs*) {
            if (on_action_ && !user_id_.empty()) {
                on_action_(user_id_, VideoTileAction::ToggleMute);
            }
            return false;  // Stop bubbling so background tile click does not fire.
        });
    }
    if (btn_pin_) {
        btn_pin_->AttachClick([this](ui::EventArgs*) {
            if (on_action_ && !user_id_.empty()) {
                on_action_(user_id_, VideoTileAction::TogglePin);
            }
            return false;
        });
    }
    if (btn_more_) {
        btn_more_->AttachClick([this](ui::EventArgs*) {
            if (on_context_menu_ && !user_id_.empty()) {
                ui::UiRect rc = btn_more_->GetPos();
                POINT pt = ClientToScreenPoint({rc.left, rc.bottom + 4});
                on_context_menu_(user_id_, pt);
            }
            return false;
        });
    }
}

void VideoTileOverlay::BindParticipant(const VideoParticipantInfo& info,
                                       bool selected,
                                       bool has_video_frame,
                                       VideoPixelFormat active_format,
                                       const CustomBinder& custom_binder) {
    user_id_ = info.user_id;
    info_ = info;
    selected_ = selected;
    has_video_frame_ = has_video_frame;
    active_format_ = active_format;
    UpdateVisualState();
    if (custom_binder) {
        custom_binder(this, info_);
    }
}

void VideoTileOverlay::UpdateVisualState() {
    auto set_text_if_changed = [](ui::Label* lbl, const std::wstring& txt) {
        if (lbl && lbl->GetText() != txt) lbl->SetText(txt);
    };
    auto set_vis_if_changed = [](ui::Control* ctrl, bool vis) {
        if (ctrl && ctrl->IsVisible() != vis) ctrl->SetVisible(vis);
    };

    const std::wstring want_border = (info_.is_speaking && !info_.audio_muted)
                                         ? L"#FF22C55E"
                                         : (selected_ ? L"#FF3B82F6" : L"#FF2A3342");
    const int want_border_sz = ((info_.is_speaking && !info_.audio_muted) || selected_) ? 2 : 1;
    if (GetBorderColor() != want_border) SetBorderColor(want_border);
    if (GetBorderSize() != want_border_sz) SetBorderSize(want_border_sz);

    const bool show_avatar = (!info_.video_enabled || !has_video_frame_);
    set_vis_if_changed(avatar_box_, show_avatar);
    set_text_if_changed(avatar_initials_, MakeInitials(info_.display_name));
    set_text_if_changed(avatar_hint_, info_.video_enabled ? L"Waiting for video..." : L"Camera Off");

    if (label_name_) {
        std::wstring text = info_.display_name;
        if (info_.is_local_self) text += L" (You)";
        if (info_.audio_muted) text += L" [Muted]";
        set_text_if_changed(label_name_, text);
    }
    if (label_mic_dot_) {
        const std::wstring want_dot_bg = info_.audio_muted
                                             ? L"#FFDC2626"
                                             : (info_.is_speaking ? L"#FF16A34A" : L"#FF475569");
        const std::wstring want_dot_txt = info_.audio_muted ? L"X" : (info_.is_speaking ? L"~" : L"O");
        if (label_mic_dot_->GetBkColor() != want_dot_bg) label_mic_dot_->SetBkColor(want_dot_bg);
        set_text_if_changed(label_mic_dot_, want_dot_txt);
    }

    if (btn_mute_) {
        const std::wstring want_txt = info_.audio_muted ? L"Unmute" : L"Mute";
        const std::wstring want_norm = info_.audio_muted ? L"#E0DC2626" : L"#C4111827";
        const std::wstring want_hot = info_.audio_muted ? L"#FFEF4444" : L"#E02563EB";
        set_text_if_changed(btn_mute_, want_txt);
        if (btn_mute_->GetStateColor(ui::kControlStateNormal) != want_norm)
            btn_mute_->SetStateColor(ui::kControlStateNormal, want_norm);
        if (btn_mute_->GetStateColor(ui::kControlStateHot) != want_hot)
            btn_mute_->SetStateColor(ui::kControlStateHot, want_hot);
    }
    if (btn_pin_) {
        const std::wstring want_txt = info_.is_pinned ? L"Unpin" : L"Pin";
        const std::wstring want_norm = info_.is_pinned ? L"#E02563EB" : L"#C4111827";
        set_text_if_changed(btn_pin_, want_txt);
        if (btn_pin_->GetStateColor(ui::kControlStateNormal) != want_norm)
            btn_pin_->SetStateColor(ui::kControlStateNormal, want_norm);
    }

    if (badge_top_left_) {
        std::wstring badge;
        if (info_.is_screen_share) badge = L"Screen";
        if (info_.is_pinned) {
            if (!badge.empty()) badge += L" | ";
            badge += L"Pinned";
        }
        if (info_.enhance_preset != VideoEnhancePreset::None) {
            if (!badge.empty()) badge += L" | ";
            badge += VideoEnhancePresetName(info_.enhance_preset);
        }
        if (active_format_ != VideoPixelFormat::Unknown && has_video_frame_) {
            if (!badge.empty()) badge += L" | ";
            badge += VideoPixelFormatName(active_format_);
        }
        set_vis_if_changed(badge_top_left_, !badge.empty());
        set_text_if_changed(badge_top_left_, badge);
    }

    if (audio_bar_fill_) {
        const int max_w = (std::max)(0, GetPos().GetWidth() - 16);
        const float level = info_.audio_muted ? 0.0f : (std::max)(0.0f, (std::min)(1.0f, info_.audio_level));
        const int want_w = static_cast<int>(max_w * level);
        if (audio_bar_fill_->GetFixedWidth() != want_w) {
            audio_bar_fill_->SetFixedWidth(want_w, false);
        }
    }

    UpdateHoverBarVisibility();
}

void VideoTileOverlay::UpdateHoverBarVisibility() {
    if (!hover_bar_) return;
    const bool show_full = hovered_ || selected_ || info_.is_pinned;
    const bool show_bar = show_full || info_.audio_muted;
    if (hover_bar_->IsVisible() != show_bar) hover_bar_->SetVisible(show_bar);
    if (btn_pin_ && btn_pin_->IsVisible() != show_full) btn_pin_->SetVisible(show_full);
    if (btn_more_ && btn_more_->IsVisible() != show_full) btn_more_->SetVisible(show_full);
    if (btn_mute_ && btn_mute_->IsVisible() != show_bar) btn_mute_->SetVisible(show_bar);
}

POINT VideoTileOverlay::ClientToScreenPoint(POINT client_pt) const {
    if (GetWindow() && GetWindow()->GetHWND()) {
        ::ClientToScreen(GetWindow()->GetHWND(), &client_pt);
    }
    return client_pt;
}

void VideoTileOverlay::HandleMessageTemplate(ui::EventArgs& msg) {
    // Keep hover state stable while the cursor moves across child buttons inside this tile.
    if (msg.Type == ui::kEventMouseEnter || msg.Type == ui::kEventMouseMove) {
        if (!hovered_) {
            hovered_ = true;
            UpdateHoverBarVisibility();
            if (on_hover_ && !user_id_.empty()) on_hover_(user_id_, true);
        }
    } else if (msg.Type == ui::kEventMouseLeave) {
        if (GetWindow()) {
            POINT pt = GetWindow()->GetMousePos();
            if (!GetPos().IsPointIn(pt)) {
                if (hovered_) {
                    hovered_ = false;
                    UpdateHoverBarVisibility();
                    if (on_hover_ && !user_id_.empty()) on_hover_(user_id_, false);
                }
            }
        }
    }
    __super::HandleMessageTemplate(msg);
}

void VideoTileOverlay::HandleMessage(ui::EventArgs& event) {
    if (event.Type == ui::kEventMouseButtonDown) {
        if (on_click_ && !user_id_.empty()) {
            on_click_(user_id_);
        }
        return;
    }
    if (event.Type == ui::kEventMouseDoubleClick) {
        if (on_double_click_ && !user_id_.empty()) {
            on_double_click_(user_id_);
        }
        return;
    }
    if (event.Type == ui::kEventMouseRightButtonUp || event.Type == ui::kEventMouseMenu) {
        if (on_context_menu_ && !user_id_.empty()) {
            POINT pt = ClientToScreenPoint(event.ptMouse);
            on_context_menu_(user_id_, pt);
        }
        return;
    }
    __super::HandleMessage(event);
}

}  // namespace nim_video
