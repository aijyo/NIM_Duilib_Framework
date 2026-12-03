#include "meeting_form.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iostream>
#include <random>
#include <sstream>

namespace {

inline uint8_t ClampU8(int v) {
    return static_cast<uint8_t>(v < 0 ? 0 : (v > 255 ? 255 : v));
}

void RgbToYuvFull(uint8_t r, uint8_t g, uint8_t b, uint8_t& y, uint8_t& u, uint8_t& v) {
    y = ClampU8(static_cast<int>(0.299f * r + 0.587f * g + 0.114f * b + 0.5f));
    u = ClampU8(static_cast<int>(-0.168736f * r - 0.331264f * g + 0.5f * b + 128.5f));
    v = ClampU8(static_cast<int>(0.5f * r - 0.418688f * g - 0.081312f * b + 128.5f));
}

void GenerateAnimatedRgba(int w, int h, int seed, double t, bool screen_pattern,
                          std::vector<uint8_t>& rgba, std::vector<uint8_t>* alpha_mask) {
    rgba.resize(static_cast<size_t>(w) * h * 4);
    if (alpha_mask) alpha_mask->resize(static_cast<size_t>(w) * h);

    const float cx = w * (0.5f + 0.22f * std::sin(static_cast<float>(t * (1.1 + seed * 0.23) + seed)));
    const float cy = h * (0.5f + 0.18f * std::cos(static_cast<float>(t * (0.9 + seed * 0.17) + seed * 2)));
    const float rad = (std::min)(w, h) * 0.30f;

    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            uint8_t r = 0, g = 0, b = 0;
            if (screen_pattern) {
                // High-contrast grid + moving highlight bar to showcase Screen RAISR 2x edge sharpness.
                bool grid = (x % 24 == 0) || (y % 24 == 0);
                bool text_bar = ((y / 12) % 3 == 1) && (((x + static_cast<int>(t * 40)) / 18) % 2 == 0) && (x > 24 && x < w - 24);
                bool diag = std::abs((x - y * 16 / 9) - static_cast<int>(std::sin(t) * 60)) < 3;
                if (diag) {
                    r = 250; g = 204; b = 21;
                } else if (text_bar) {
                    r = 241; g = 245; b = 249;
                } else if (grid) {
                    r = 56; g = 189; b = 248;
                } else {
                    r = 18; g = 24; b = 38;
                }
            } else {
                const float fx = static_cast<float>(x) / static_cast<float>(w);
                const float fy = static_cast<float>(y) / static_cast<float>(h);
                const float wave = 0.5f + 0.5f * std::sin(fx * 5.0f + static_cast<float>(t * 1.8) + seed * 1.3f);
                const float dx = x - cx;
                const float dy = y - cy;
                const float dist = std::sqrt(dx * dx + dy * dy);
                if (dist < rad) {
                    // Warm portrait-like circle
                    r = ClampU8(static_cast<int>(190 + 55 * wave));
                    g = ClampU8(static_cast<int>(110 + 90 * (1.0f - fy)));
                    b = ClampU8(static_cast<int>(100 + 120 * ((seed % 3) * 0.45f)));
                } else {
                    r = ClampU8(static_cast<int>(35 + 110 * fx + ((seed * 47) % 70)));
                    g = ClampU8(static_cast<int>(45 + 120 * fy + ((seed * 31) % 60)));
                    b = ClampU8(static_cast<int>(90 + 130 * wave));
                }
            }

            const size_t idx = (static_cast<size_t>(y) * w + x) * 4;
            rgba[idx + 0] = r;
            rgba[idx + 1] = g;
            rgba[idx + 2] = b;
            rgba[idx + 3] = 255;

            if (alpha_mask) {
                const float dx = x - w * 0.5f;
                const float dy = y - h * 0.5f;
                const float d = std::sqrt(dx * dx + dy * dy);
                const float outer = (std::min)(w, h) * (0.36f + 0.05f * std::sin(static_cast<float>(t * 2.0 + seed)));
                const float feather = 10.0f;
                float a = 1.0f - (d - (outer - feather)) / feather;
                a = a < 0.0f ? 0.0f : (a > 1.0f ? 1.0f : a);
                (*alpha_mask)[static_cast<size_t>(y) * w + x] = ClampU8(static_cast<int>(a * 255.0f + 0.5f));
            }
        }
    }
}

void RgbaToI420(const std::vector<uint8_t>& rgba, int w, int h,
                std::vector<uint8_t>& y_plane, std::vector<uint8_t>& u_plane, std::vector<uint8_t>& v_plane) {
    const int cw = (w + 1) / 2;
    const int ch = (h + 1) / 2;
    y_plane.resize(static_cast<size_t>(w) * h);
    u_plane.resize(static_cast<size_t>(cw) * ch);
    v_plane.resize(static_cast<size_t>(cw) * ch);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const size_t idx = (static_cast<size_t>(y) * w + x) * 4;
            uint8_t yy, uu, vv;
            RgbToYuvFull(rgba[idx], rgba[idx + 1], rgba[idx + 2], yy, uu, vv);
            y_plane[static_cast<size_t>(y) * w + x] = yy;
            if ((x & 1) == 0 && (y & 1) == 0) {
                u_plane[static_cast<size_t>(y / 2) * cw + (x / 2)] = uu;
                v_plane[static_cast<size_t>(y / 2) * cw + (x / 2)] = vv;
            }
        }
    }
}

void RgbaToNV12(const std::vector<uint8_t>& rgba, int w, int h,
                std::vector<uint8_t>& y_plane, std::vector<uint8_t>& uv_plane, bool swap_vu = false) {
    const int cw = (w + 1) / 2;
    const int ch = (h + 1) / 2;
    y_plane.resize(static_cast<size_t>(w) * h);
    uv_plane.resize(static_cast<size_t>(cw) * ch * 2);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const size_t idx = (static_cast<size_t>(y) * w + x) * 4;
            uint8_t yy, uu, vv;
            RgbToYuvFull(rgba[idx], rgba[idx + 1], rgba[idx + 2], yy, uu, vv);
            y_plane[static_cast<size_t>(y) * w + x] = yy;
            if ((x & 1) == 0 && (y & 1) == 0) {
                const size_t cidx = (static_cast<size_t>(y / 2) * cw + (x / 2)) * 2;
                uv_plane[cidx + 0] = swap_vu ? vv : uu;
                uv_plane[cidx + 1] = swap_vu ? uu : vv;
            }
        }
    }
}

bool DirExists(const std::wstring& path) {
    DWORD attr = ::GetFileAttributesW(path.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY);
}

bool SampleTileHasColor(const uint8_t* pixels, int w, int h, int stride, const RECT& rc, DWORD bg_argb) {
    if (!pixels || w <= 0 || h <= 0) return false;
    const int cx = (std::min)(w - 1, (std::max)(0, static_cast<int>((rc.left + rc.right) / 2)));
    const int cy = (std::min)(h - 1, (std::max)(0, static_cast<int>((rc.top + rc.bottom) / 2)));
    const uint8_t bg_b = static_cast<uint8_t>(bg_argb & 0xFF);
    const uint8_t bg_g = static_cast<uint8_t>((bg_argb >> 8) & 0xFF);
    const uint8_t bg_r = static_cast<uint8_t>((bg_argb >> 16) & 0xFF);
    int diff_pixels = 0;
    for (int dy = -12; dy <= 12; dy += 4) {
        for (int dx = -12; dx <= 12; dx += 4) {
            const int x = (std::min)(w - 1, (std::max)(0, cx + dx));
            const int y = (std::min)(h - 1, (std::max)(0, cy + dy));
            const uint8_t* p = pixels + static_cast<size_t>(y) * stride + static_cast<size_t>(x) * 4;
            int d = std::abs(int(p[0]) - int(bg_b)) + std::abs(int(p[1]) - int(bg_g)) + std::abs(int(p[2]) - int(bg_r));
            if (d > 25 && p[3] > 200) ++diff_pixels;
        }
    }
    return diff_pixels >= 4;
}

}  // namespace

VideoMeetingForm::VideoMeetingForm(bool layered_window, std::wstring drag_log_path)
    : layered_window_(layered_window),
      drag_log_path_(std::move(drag_log_path)) {
    if (!layered_window_) {
        SetShadowAttached(false);
    }
    if (!drag_log_path_.empty()) {
        _wfopen_s(&drag_log_fp_, drag_log_path_.c_str(), L"w");
        if (drag_log_fp_) setvbuf(drag_log_fp_, nullptr, _IONBF, 0);
    }
}

VideoMeetingForm::~VideoMeetingForm() {
    StopSyntheticFeedThread();
    if (drag_log_fp_) {
        fclose(drag_log_fp_);
        drag_log_fp_ = nullptr;
    }
}

LRESULT VideoMeetingForm::HandleMessage(UINT uMsg, WPARAM wParam, LPARAM lParam) {
    // 8-direction border resizing for WS_POPUP (without WS_THICKFRAME, which triggers
    // Windows 11 DWM / Snap gray backdrop separation across Basic Display Driver + GPU monitors).
    if (uMsg == WM_SETCURSOR && LOWORD(lParam) >= HTLEFT && LOWORD(lParam) <= HTBOTTOMRIGHT) {
        LPCTSTR cursor_id = IDC_ARROW;
        switch (LOWORD(lParam)) {
        case HTLEFT:
        case HTRIGHT: cursor_id = IDC_SIZEWE; break;
        case HTTOP:
        case HTBOTTOM: cursor_id = IDC_SIZENS; break;
        case HTTOPLEFT:
        case HTBOTTOMRIGHT: cursor_id = IDC_SIZENWSE; break;
        case HTTOPRIGHT:
        case HTBOTTOMLEFT: cursor_id = IDC_SIZENESW; break;
        default: break;
        }
        ::SetCursor(::LoadCursor(nullptr, cursor_id));
        return TRUE;
    }
    if (uMsg == WM_NCLBUTTONDOWN && wParam >= HTLEFT && wParam <= HTBOTTOMRIGHT && !::IsZoomed(GetHWND())) {
        resizing_edge_ = static_cast<UINT>(wParam);
        ::GetCursorPos(&resize_start_cursor_);
        ::GetWindowRect(GetHWND(), &resize_start_rect_);
        ::SetCapture(GetHWND());
        return 0;
    }
    if (uMsg == WM_MOUSEMOVE && resizing_edge_ != 0) {
        POINT cur = {};
        ::GetCursorPos(&cur);
        const int dx = cur.x - resize_start_cursor_.x;
        const int dy = cur.y - resize_start_cursor_.y;
        RECT r = resize_start_rect_;
        const ui::CSize min_sz = GetMinInfo(true);
        const int min_w = (std::max)(400, static_cast<int>(min_sz.cx));
        const int min_h = (std::max)(300, static_cast<int>(min_sz.cy));

        if (resizing_edge_ == HTLEFT || resizing_edge_ == HTTOPLEFT || resizing_edge_ == HTBOTTOMLEFT) {
            r.left = (std::min)(r.right - min_w, r.left + dx);
        }
        if (resizing_edge_ == HTRIGHT || resizing_edge_ == HTTOPRIGHT || resizing_edge_ == HTBOTTOMRIGHT) {
            r.right = (std::max)(r.left + min_w, r.right + dx);
        }
        if (resizing_edge_ == HTTOP || resizing_edge_ == HTTOPLEFT || resizing_edge_ == HTTOPRIGHT) {
            r.top = (std::min)(r.bottom - min_h, r.top + dy);
        }
        if (resizing_edge_ == HTBOTTOM || resizing_edge_ == HTBOTTOMLEFT || resizing_edge_ == HTBOTTOMRIGHT) {
            r.bottom = (std::max)(r.top + min_h, r.bottom + dy);
        }
        ::SetWindowPos(GetHWND(), nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top,
                       SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    if ((uMsg == WM_LBUTTONUP || uMsg == WM_CAPTURECHANGED) && resizing_edge_ != 0) {
        resizing_edge_ = 0;
        if (uMsg == WM_LBUTTONUP) ::ReleaseCapture();
        return 0;
    }

    if (drag_log_fp_) {
        const char* name = nullptr;
        switch (uMsg) {
        case WM_CREATE: name = "WM_CREATE"; break;
        case WM_SYSCOMMAND: name = "WM_SYSCOMMAND"; break;
        case WM_NCLBUTTONDOWN: name = "WM_NCLBUTTONDOWN"; break;
        case WM_ENTERSIZEMOVE: name = "WM_ENTERSIZEMOVE"; break;
        case WM_MOVING: name = "WM_MOVING"; break;
        case WM_MOVE: name = "WM_MOVE"; break;
        case WM_SIZING: name = "WM_SIZING"; break;
        case WM_SIZE: name = "WM_SIZE"; break;
        case WM_WINDOWPOSCHANGING: name = "WM_WINDOWPOSCHANGING"; break;
        case WM_WINDOWPOSCHANGED: name = "WM_WINDOWPOSCHANGED"; break;
        case WM_EXITSIZEMOVE: name = "WM_EXITSIZEMOVE"; break;
        case WM_PAINT: name = "WM_PAINT"; break;
        case WM_NCPAINT: name = "WM_NCPAINT"; break;
        case WM_ERASEBKGND: name = "WM_ERASEBKGND"; break;
        case WM_CAPTURECHANGED: name = "WM_CAPTURECHANGED"; break;
        default: break;
        }
        if (name) {
            RECT rc = {};
            if (GetHWND()) ::GetWindowRect(GetHWND(), &rc);
            LONG_PTR style = GetHWND() ? ::GetWindowLongPtrW(GetHWND(), GWL_STYLE) : 0;
            LONG_PTR exstyle = GetHWND() ? ::GetWindowLongPtrW(GetHWND(), GWL_EXSTYLE) : 0;
            ULONGLONG now = ::GetTickCount64();
            fprintf(drag_log_fp_, "[%llu] %-22s w=%p l=%p rect=(%ld,%ld,%ld,%ld) style=0x%llX ex=0x%llX\n",
                    now, name, reinterpret_cast<void*>(wParam), reinterpret_cast<void*>(lParam),
                    rc.left, rc.top, rc.right, rc.bottom,
                    static_cast<unsigned long long>(style), static_cast<unsigned long long>(exstyle));

            // While moving, snapshot all visible top-level windows across all processes every 250ms
            // to identify what HWND (if any) owns the gray background box.
            static ULONGLONG last_enum = 0;
            if ((uMsg == WM_MOVING || uMsg == WM_MOVE) && (now - last_enum >= 250)) {
                last_enum = now;
                fprintf(drag_log_fp_, "  --- VISIBLE TOP-LEVEL WINDOWS ---\n");
                struct Ctx { FILE* fp; HWND self; } ctx{drag_log_fp_, GetHWND()};
                ::EnumWindows([](HWND h, LPARAM lp) -> BOOL {
                    auto* c = reinterpret_cast<Ctx*>(lp);
                    if (!::IsWindowVisible(h)) return TRUE;
                    RECT r = {};
                    ::GetWindowRect(h, &r);
                    if (r.right - r.left < 50 || r.bottom - r.top < 50) return TRUE;
                    wchar_t cls[96] = {};
                    wchar_t title[96] = {};
                    ::GetClassNameW(h, cls, _countof(cls));
                    ::GetWindowTextW(h, title, _countof(title));
                    DWORD pid = 0;
                    ::GetWindowThreadProcessId(h, &pid);
                    LONG_PTR st = ::GetWindowLongPtrW(h, GWL_STYLE);
                    LONG_PTR ex = ::GetWindowLongPtrW(h, GWL_EXSTYLE);
                    fprintf(c->fp, "    %s hwnd=%p pid=%lu rect=(%ld,%ld,%ld,%ld) st=0x%llX ex=0x%llX cls='%ls' title='%ls'\n",
                            (h == c->self ? "*" : " "), h, pid,
                            r.left, r.top, r.right, r.bottom,
                            static_cast<unsigned long long>(st), static_cast<unsigned long long>(ex),
                            cls, title);
                    return TRUE;
                }, reinterpret_cast<LPARAM>(&ctx));
            }
        }
    }
    return __super::HandleMessage(uMsg, wParam, lParam);
}

ui::Control* VideoMeetingForm::CreateControl(const std::wstring& pstrClass) {
    if (auto* ctrl = nim_video::CreateVideoStageControl(pstrClass)) {
        return ctrl;
    }
    return __super::CreateControl(pstrClass);
}

std::wstring VideoMeetingForm::ResolveShaderDir() const {
    wchar_t exe_path[MAX_PATH] = {};
    ::GetModuleFileNameW(nullptr, exe_path, _countof(exe_path));
    std::wstring dir(exe_path);
    size_t slash = dir.find_last_of(L"\\/");
    if (slash != std::wstring::npos) dir = dir.substr(0, slash + 1);

    std::wstring bundled = dir + L"resources\\video_shaders";
    if (DirExists(bundled)) return bundled;

    std::wstring algorithms_ui = L"D:\\code\\ai_work\\zoom\\AlgorithmsUI\\source\\visual_shaders";
    if (DirExists(algorithms_ui)) return algorithms_ui;

    return bundled;
}

void VideoMeetingForm::InitWindow() {
    stage_ = dynamic_cast<nim_video::VideoStageBox*>(FindControl(L"video_stage"));
    lbl_mode_badge_ = dynamic_cast<ui::Label*>(FindControl(L"lbl_mode_badge"));
    lbl_stats_ = dynamic_cast<ui::Label*>(FindControl(L"lbl_stats"));
    lbl_event_log_ = dynamic_cast<ui::Label*>(FindControl(L"lbl_event_log"));
    lbl_page_ = dynamic_cast<ui::Label*>(FindControl(L"lbl_page"));
    btn_settings_ = dynamic_cast<ui::Button*>(FindControl(L"btn_settings"));
    btn_layout_grid_ = dynamic_cast<ui::Button*>(FindControl(L"btn_layout_grid"));
    btn_layout_speaker_ = dynamic_cast<ui::Button*>(FindControl(L"btn_layout_speaker"));
    btn_layout_spotlight_ = dynamic_cast<ui::Button*>(FindControl(L"btn_layout_spotlight"));
    btn_backend_gpu_ = dynamic_cast<ui::Button*>(FindControl(L"btn_backend_gpu"));
    btn_backend_dcomp_ = dynamic_cast<ui::Button*>(FindControl(L"btn_backend_dcomp"));
    btn_backend_cpu_ = dynamic_cast<ui::Button*>(FindControl(L"btn_backend_cpu"));
    btn_cycle_sr_ = dynamic_cast<ui::Button*>(FindControl(L"btn_cycle_sr"));
    btn_cycle_post_ = dynamic_cast<ui::Button*>(FindControl(L"btn_cycle_post"));

    if (!stage_) return;

    media_mgr_.SetFrameCallback([this](const std::string& uid, const nim_video::VideoFrameView& frame) {
        if (stage_) {
            stage_->PushVideoFrame(uid, frame);
        }
    });
    media_mgr_.SetAudioLevelCallback([this](const std::string& uid, float level) {
        std::lock_guard<std::mutex> lock(audio_level_mutex_);
        pending_audio_levels_[uid] = level;
    });

    stage_->SetShaderAssetDirectory(ResolveShaderDir());
    stage_->AttachVisibleUsersChanged([this](const std::vector<std::string>& visible_ids) {
        OnVisibleUsersChanged(visible_ids);
    });
    SetupInitialParticipants();
    OnVisibleUsersChanged(stage_->GetVisibleUserIds());

    stage_->AttachTileAction([this](const std::string& uid, nim_video::VideoTileAction action) {
        const auto* p = stage_->FindParticipant(uid);
        std::wstring name = p ? p->display_name : std::wstring(uid.begin(), uid.end());
        switch (action) {
        case nim_video::VideoTileAction::ToggleMute:
            if (p) {
                media_mgr_.SetUserMuted(uid, p->audio_muted);
            }
            SetEventLog(L"Action: " + name + (p && p->audio_muted ? L" -> MUTED" : L" -> UNMUTED"));
            break;
        case nim_video::VideoTileAction::TogglePin:
            SetEventLog(L"Action: " + name + (p && p->is_pinned ? L" -> PINNED" : L" -> UNPINNED"));
            break;
        case nim_video::VideoTileAction::ToggleMirror:
            SetEventLog(L"Action: " + name + L" mirror toggled");
            break;
        case nim_video::VideoTileAction::CycleScaleMode:
            SetEventLog(L"Action: " + name + L" scale mode changed");
            break;
        case nim_video::VideoTileAction::RemoveParticipant:
            media_mgr_.ClearSource(uid);
            base_display_names_.erase(uid);
            SetEventLog(L"Action: Removed " + name);
            UpdateToolbarVisuals();
            break;
        default:
            break;
        }
    });

    stage_->AttachTileContextMenu([this](const std::string& uid,
                                         POINT,
                                         std::vector<nim_video::VideoMenuItem>& items,
                                         bool& handled_externally) {
        AppendTileSourceMenuItems(uid, items);
        handled_externally = false;
    });

    if (btn_settings_) {
        btn_settings_->AttachClick([this](ui::EventArgs*) {
            ShowSettingsMenu();
            return true;
        });
    }

    stage_->AttachTileClick([this](const std::string& uid) {
        const auto* p = stage_->FindParticipant(uid);
        if (p) {
            SetEventLog(L"Selected: " + p->display_name + L" (Press M to mute, right-click for menu)");
            UpdateToolbarVisuals();
        }
    });

    stage_->AttachBackendChanged([this](nim_video::VideoBackendType backend, const std::wstring& adapter) {
        if (lbl_mode_badge_) {
            if (backend == nim_video::VideoBackendType::D3D11DirectComp) {
                lbl_mode_badge_->SetText(L"Mode B: DirectComposition Zero-Readback (" + adapter + L")");
            } else if (backend == nim_video::VideoBackendType::D3D11Offscreen) {
                lbl_mode_badge_->SetText(L"Mode A: D3D11 Single-Texture (" + adapter + L")");
            } else {
                lbl_mode_badge_->SetText(L"Mode C: CPU Software Fallback");
            }
        }
        UpdateToolbarVisuals();
    });

    stage_->AttachStatsUpdated([this](const nim_video::VideoStageStats& st) {
        if (!lbl_stats_) return;
        const wchar_t* backend_tag = L"CPU";
        if (st.actual_backend == nim_video::VideoBackendType::D3D11DirectComp) backend_tag = L"DComp Zero-Readback";
        else if (st.actual_backend == nim_video::VideoBackendType::D3D11Offscreen) backend_tag = L"D3D11 GPU";
        wchar_t buf[512] = {};
        swprintf_s(buf, L"%s | %dx%d | Tiles: %d/%d | %.1f FPS | Composite: %.2f ms | Readback: %.2f ms | Shaders: %s",
                   backend_tag,
                   st.canvas_width, st.canvas_height,
                   st.visible_tile_count, st.total_participant_count,
                   st.composite_fps, st.last_composite_ms, st.last_readback_ms,
                   st.active_shader_summary.c_str());
        lbl_stats_->SetText(buf);
        UpdateToolbarVisuals();
    });

    // Toolbar actions
    if (btn_layout_grid_) {
        btn_layout_grid_->AttachClick([this](ui::EventArgs*) {
            stage_->SetLayoutMode(nim_video::VideoLayoutMode::Grid);
            UpdateToolbarVisuals();
            return true;
        });
    }
    if (btn_layout_speaker_) {
        btn_layout_speaker_->AttachClick([this](ui::EventArgs*) {
            stage_->SetLayoutMode(nim_video::VideoLayoutMode::SpeakerFilmstrip);
            UpdateToolbarVisuals();
            return true;
        });
    }
    if (btn_layout_spotlight_) {
        btn_layout_spotlight_->AttachClick([this](ui::EventArgs*) {
            stage_->SetLayoutMode(nim_video::VideoLayoutMode::Spotlight);
            UpdateToolbarVisuals();
            return true;
        });
    }
    if (btn_backend_gpu_) {
        btn_backend_gpu_->AttachClick([this](ui::EventArgs*) {
            demo_gpu_tex_.Reset();
            stage_->SetBackendPreference(nim_video::VideoBackendPreference::D3D11Offscreen);
            SetEventLog(L"Switched backend preference to Mode A (D3D11 GPU Single-Texture)");
            UpdateToolbarVisuals();
            return true;
        });
    }
    if (btn_backend_dcomp_) {
        btn_backend_dcomp_->AttachClick([this](ui::EventArgs*) {
            demo_gpu_tex_.Reset();
            stage_->SetBackendPreference(nim_video::VideoBackendPreference::D3D11DirectComp);
            SetEventLog(L"Switched backend preference to Mode B (DirectComposition Zero-Readback + Overlay)");
            UpdateToolbarVisuals();
            return true;
        });
    }
    if (btn_backend_cpu_) {
        btn_backend_cpu_->AttachClick([this](ui::EventArgs*) {
            demo_gpu_tex_.Reset();
            stage_->SetBackendPreference(nim_video::VideoBackendPreference::SoftwareCpu);
            SetEventLog(L"Switched backend preference to Mode C (CPU Software Fallback)");
            UpdateToolbarVisuals();
            return true;
        });
    }
    if (btn_cycle_sr_) {
        btn_cycle_sr_->AttachClick([this](ui::EventArgs*) {
            std::string target = stage_->SelectedUser();
            if (target.empty() && !stage_->Participants().empty()) {
                target = stage_->Participants().front().user_id;
            }
            const auto* p = stage_->FindParticipant(target);
            if (p) {
                int next = (static_cast<int>(p->enhance_preset) + 1) % 7;
                auto preset = static_cast<nim_video::VideoEnhancePreset>(next);
                stage_->SetParticipantEnhancePreset(target, preset);
                SetEventLog(L"Shader Pipeline [" + p->display_name + L"] -> " + nim_video::VideoEnhancePresetName(preset));
                UpdateToolbarVisuals();
            }
            return true;
        });
    }
    if (btn_cycle_post_) {
        btn_cycle_post_->AttachClick([this](ui::EventArgs*) {
            int next = (static_cast<int>(stage_->GetPostEffectPreset()) + 1) % 4;
            auto preset = static_cast<nim_video::VideoPostEffectPreset>(next);
            stage_->SetPostEffectPreset(preset);
            SetEventLog(L"Post-Composite Shader -> " + std::wstring(nim_video::VideoPostEffectPresetName(preset)));
            UpdateToolbarVisuals();
            return true;
        });
    }
    if (auto* btn_prev = dynamic_cast<ui::Button*>(FindControl(L"btn_prev_page"))) {
        btn_prev->AttachClick([this](ui::EventArgs*) {
            stage_->PrevPage();
            UpdateToolbarVisuals();
            return true;
        });
    }
    if (auto* btn_next = dynamic_cast<ui::Button*>(FindControl(L"btn_next_page"))) {
        btn_next->AttachClick([this](ui::EventArgs*) {
            stage_->NextPage();
            UpdateToolbarVisuals();
            return true;
        });
    }
    if (auto* btn_add = dynamic_cast<ui::Button*>(FindControl(L"btn_add_user"))) {
        btn_add->AttachClick([this](ui::EventArgs*) {
            const int new_id = dynamic_user_counter_.fetch_add(1, std::memory_order_acq_rel) + 1;
            nim_video::VideoParticipantInfo info;
            info.user_id = "user_" + std::to_string(new_id);
            info.display_name = L"Guest " + std::to_wstring(new_id);
            info.scale_mode = nim_video::VideoScaleMode::AspectFill;
            info.audio_muted = all_muted_;
            base_display_names_[info.user_id] = info.display_name;
            stage_->UpsertParticipant(info);
            if (!folder_videos_.empty()) {
                AssignRandomFolderVideoToUser(info.user_id, true);
                if (!IsUserVisible(info.user_id)) {
                    SetEventLog(L"Joined (off-page, deferred load): " + info.display_name);
                }
            } else {
                SetEventLog(L"Joined: " + info.display_name);
            }
            UpdateToolbarVisuals();
            return true;
        });
    }
    if (auto* btn_mute_all = dynamic_cast<ui::Button*>(FindControl(L"btn_mute_all"))) {
        btn_mute_all->AttachClick([this, btn_mute_all](ui::EventArgs*) {
            all_muted_ = !all_muted_;
            for (const auto& p : stage_->Participants()) {
                stage_->SetParticipantMuted(p.user_id, all_muted_);
                media_mgr_.SetUserMuted(p.user_id, all_muted_);
            }
            btn_mute_all->SetText(all_muted_ ? L"Unmute All" : L"Mute All");
            SetEventLog(all_muted_ ? L"Muted all participants" : L"Unmuted all participants");
            return true;
        });
    }

    UpdateToolbarVisuals();
    StartSyntheticFeedThread();

    // Update the zero-copy ID3D11Texture2D* stream & drain real audio RMS levels on the UI thread.
    ui::TimerManager::GetInstance()->AddCancelableTimer(
        gpu_feed_timer_.GetWeakFlag(),
        [this]() {
            const double t = static_cast<double>(::GetTickCount64()) * 0.001;
            if (IsUserVisible("gpu_tex")) {
                UpdateGpuSharedTextureStream(t);
            }
            ++ui_tick_counter_;
            if ((ui_tick_counter_ % 3) == 0) {
                FlushPendingAudioLevels();
            }
            if ((ui_tick_counter_ % 6) == 0) {
                RefreshLoadProgressLog();
            }
        },
        33,
        ui::TimerManager::REPEAT_FOREVER);
}

void VideoMeetingForm::SetupInitialParticipants() {
    nim_video::VideoParticipantInfo alice;
    alice.user_id = "alice";
    alice.display_name = L"Alice (I420 + RAISR 2x)";
    alice.is_local_self = true;
    alice.is_speaking = true;
    alice.audio_level = 0.72f;
    alice.mirror = true;
    alice.scale_mode = nim_video::VideoScaleMode::AspectFill;
    alice.enhance_preset = nim_video::VideoEnhancePreset::CameraRaisr2x;
    stage_->UpsertParticipant(alice);

    nim_video::VideoParticipantInfo bob;
    bob.user_id = "bob";
    bob.display_name = L"Bob (NV12 + DCC CS 2x)";
    bob.scale_mode = nim_video::VideoScaleMode::AspectFill;
    bob.enhance_preset = nim_video::VideoEnhancePreset::DccCompute2x;
    stage_->UpsertParticipant(bob);

    nim_video::VideoParticipantInfo carol;
    carol.user_id = "carol";
    carol.display_name = L"Carol (I420A Cutout)";
    carol.audio_muted = true;
    carol.placeholder_color = 0xFF1E3A5F;
    stage_->UpsertParticipant(carol);

    nim_video::VideoParticipantInfo dave;
    dave.user_id = "dave";
    dave.display_name = L"Dave (NV12A Cutout)";
    dave.placeholder_color = 0xFF312E81;
    stage_->UpsertParticipant(dave);

    nim_video::VideoParticipantInfo screen;
    screen.user_id = "screen";
    screen.display_name = L"Shared Screen (Screen SR 2x)";
    screen.is_screen_share = true;
    screen.scale_mode = nim_video::VideoScaleMode::AspectFit;
    screen.enhance_preset = nim_video::VideoEnhancePreset::ScreenRaisr2x;
    stage_->UpsertParticipant(screen);

    nim_video::VideoParticipantInfo gpu_stream;
    gpu_stream.user_id = "gpu_tex";
    gpu_stream.display_name = L"Hardware Dec (D3D11Tex)";
    gpu_stream.scale_mode = nim_video::VideoScaleMode::AspectFill;
    stage_->UpsertParticipant(gpu_stream);

    base_display_names_["alice"] = alice.display_name;
    base_display_names_["bob"] = bob.display_name;
    base_display_names_["carol"] = carol.display_name;
    base_display_names_["dave"] = dave.display_name;
    base_display_names_["screen"] = screen.display_name;
    base_display_names_["gpu_tex"] = gpu_stream.display_name;

    stage_->SetSelectedUser("alice");
}

void VideoMeetingForm::StartSyntheticFeedThread() {
    if (feed_running_.exchange(true)) return;
    feed_thread_ = std::thread([this]() {
        const auto start = std::chrono::steady_clock::now();
        while (feed_running_.load(std::memory_order_acquire)) {
            bool any_visible = false;
            {
                std::lock_guard<std::mutex> lock(visible_users_mutex_);
                any_visible = !visible_users_initialized_ || !visible_users_.empty();
            }
            if (!any_visible) {
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
                continue;
            }
            const double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
            static const char* kBaseIds[5] = {"alice", "bob", "carol", "dave", "screen"};
            for (int i = 0; i < 5; ++i) {
                if (IsUserVisible(kBaseIds[i])) {
                    PushSyntheticFrameForStream(i, t);
                }
            }
            const int max_id = dynamic_user_counter_.load(std::memory_order_acquire);
            for (int id = 7; id <= max_id; ++id) {
                if (IsUserVisible("user_" + std::to_string(id))) {
                    PushSyntheticFrameForStream(id, t);
                }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(33));
        }
    });
}

void VideoMeetingForm::StopSyntheticFeedThread() {
    feed_running_.store(false, std::memory_order_release);
    gpu_feed_timer_.Cancel();
    if (feed_thread_.joinable()) feed_thread_.join();
    media_mgr_.Shutdown();
}

void VideoMeetingForm::PushSyntheticFrameForStream(int index, double t_sec) {
    if (!stage_) return;

    std::string uid;
    switch (index) {
    case 0: uid = "alice"; break;
    case 1: uid = "bob"; break;
    case 2: uid = "carol"; break;
    case 3: uid = "dave"; break;
    case 4: uid = "screen"; break;
    default: uid = "user_" + std::to_string(index); break;
    }
    if (media_mgr_.HasRealSource(uid)) return;

    const int w = 320;
    const int h = 180;
    std::vector<uint8_t> rgba, y, u, v, uv, alpha;

    if (index == 0) {
        GenerateAnimatedRgba(w, h, 1, t_sec, false, rgba, nullptr);
        RgbaToI420(rgba, w, h, y, u, v);
        stage_->PushVideoFrame("alice", nim_video::VideoFrameView::FromI420(
            y.data(), w, u.data(), w / 2, v.data(), w / 2, w, h, nim_video::VideoColorSpace::BT601_Full));
    } else if (index == 1) {
        GenerateAnimatedRgba(w, h, 2, t_sec, false, rgba, nullptr);
        RgbaToNV12(rgba, w, h, y, uv);
        stage_->PushVideoFrame("bob", nim_video::VideoFrameView::FromNV12(
            y.data(), w, uv.data(), w, w, h, nim_video::VideoColorSpace::BT601_Full));
    } else if (index == 2) {
        GenerateAnimatedRgba(w, h, 3, t_sec, false, rgba, &alpha);
        RgbaToI420(rgba, w, h, y, u, v);
        stage_->PushVideoFrame("carol", nim_video::VideoFrameView::FromI420A(
            y.data(), w, u.data(), w / 2, v.data(), w / 2, alpha.data(), w, w, h, 0.0f));
    } else if (index == 3) {
        GenerateAnimatedRgba(w, h, 4, t_sec, false, rgba, &alpha);
        RgbaToNV12(rgba, w, h, y, uv);
        stage_->PushVideoFrame("dave", nim_video::VideoFrameView::FromNV12A(
            y.data(), w, uv.data(), w, alpha.data(), w, w, h, 0.0f));
    } else if (index == 4) {
        GenerateAnimatedRgba(w, h, 5, t_sec, true, rgba, nullptr);
        RgbaToI420(rgba, w, h, y, u, v);
        stage_->PushVideoFrame("screen", nim_video::VideoFrameView::FromI420(
            y.data(), w, u.data(), w / 2, v.data(), w / 2, w, h, nim_video::VideoColorSpace::BT601_Full));
    } else {
        GenerateAnimatedRgba(w, h, index, t_sec, false, rgba, nullptr);
        stage_->PushVideoFrame(uid, nim_video::VideoFrameView::FromRGBA32(rgba.data(), w * 4, w, h));
    }
}

void VideoMeetingForm::UpdateGpuSharedTextureStream(double t_sec) {
    if (!stage_) return;
    if (media_mgr_.HasRealSource("gpu_tex")) return;
    const int w = 320;
    const int h = 180;
    std::vector<uint8_t> rgba;
    GenerateAnimatedRgba(w, h, 9, t_sec, false, rgba, nullptr);

    ID3D11Device* dev = stage_->GetD3D11Device();
    if (dev) {
        if (!demo_gpu_tex_) {
            D3D11_TEXTURE2D_DESC td = {};
            td.Width = w;
            td.Height = h;
            td.MipLevels = 1;
            td.ArraySize = 1;
            td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            td.SampleDesc.Count = 1;
            td.Usage = D3D11_USAGE_DEFAULT;
            td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            dev->CreateTexture2D(&td, nullptr, demo_gpu_tex_.GetAddressOf());
        }
        if (demo_gpu_tex_) {
            Microsoft::WRL::ComPtr<ID3D11DeviceContext> ctx;
            dev->GetImmediateContext(ctx.GetAddressOf());
            if (ctx) {
                ctx->UpdateSubresource(demo_gpu_tex_.Get(), 0, nullptr, rgba.data(), w * 4, 0);
                stage_->PushVideoFrame("gpu_tex", nim_video::VideoFrameView::FromD3D11Texture(demo_gpu_tex_.Get(), w, h));
                return;
            }
        }
    }
    // Fallback when running in Mode C CPU.
    stage_->PushVideoFrame("gpu_tex", nim_video::VideoFrameView::FromRGBA32(rgba.data(), w * 4, w, h));
}

void VideoMeetingForm::FlushPendingAudioLevels() {
    if (!stage_) return;
    std::unordered_map<std::string, float> levels;
    {
        std::lock_guard<std::mutex> lock(audio_level_mutex_);
        levels.swap(pending_audio_levels_);
    }
    for (const auto& kv : levels) {
        stage_->SetParticipantSpeaking(kv.first, kv.second > 0.06f, kv.second);
    }
}

void VideoMeetingForm::RefreshParticipantSourceLabel(const std::string& uid) {
    if (!stage_) return;
    const auto* existing = stage_->FindParticipant(uid);
    if (!existing) return;

    std::wstring base = existing->display_name;
    auto it = base_display_names_.find(uid);
    if (it != base_display_names_.end()) {
        base = it->second;
    } else {
        base_display_names_[uid] = base;
    }

    auto desc = media_mgr_.GetSourceDesc(uid);
    nim_video::VideoParticipantInfo updated = *existing;
    if (desc.kind == meeting_media::MediaSourceKind::VideoFile) {
        std::wstring short_base = base;
        size_t paren = short_base.find(L" (");
        if (paren != std::wstring::npos) short_base = short_base.substr(0, paren);
        updated.display_name = short_base + L" [" + desc.label + L"]";
    } else if (desc.kind == meeting_media::MediaSourceKind::Camera) {
        std::wstring short_base = base;
        size_t paren = short_base.find(L" (");
        if (paren != std::wstring::npos) short_base = short_base.substr(0, paren);
        updated.display_name = short_base + L" [Cam: " + desc.label + L"]";
    } else {
        updated.display_name = base;
    }
    stage_->UpsertParticipant(updated);
}

void VideoMeetingForm::OnVisibleUsersChanged(const std::vector<std::string>& visible_ids) {
    {
        std::lock_guard<std::mutex> lock(visible_users_mutex_);
        visible_users_initialized_ = true;
        visible_users_.clear();
        for (const auto& uid : visible_ids) {
            visible_users_.insert(uid);
        }
    }
    media_mgr_.SetVisibleUsers(visible_ids);
}

bool VideoMeetingForm::IsUserVisible(const std::string& uid) const {
    std::lock_guard<std::mutex> lock(visible_users_mutex_);
    if (!visible_users_initialized_) return true;
    return visible_users_.find(uid) != visible_users_.end();
}

void VideoMeetingForm::RefreshLoadProgressLog() {
    const auto st = media_mgr_.GetLoadStats();
    const bool loading = (st.queued > 0 || st.opening) && (st.visible_ready < st.visible_target);
    if (!loading && !last_was_loading_) return;

    if (loading) {
        if (!last_was_loading_ || st.visible_ready != last_ready_count_ || st.visible_target != last_target_count_) {
            const size_t deferred = (st.configured_total > st.visible_target)
                                        ? (st.configured_total - st.visible_target)
                                        : 0;
            std::wstring msg = L"Loading visible videos one-by-one (" +
                               std::to_wstring(st.visible_ready) + L"/" +
                               std::to_wstring(st.visible_target) + L")...";
            if (deferred > 0) {
                msg += L" [" + std::to_wstring(deferred) + L" off-page paused]";
            }
            SetEventLog(msg);
        }
    } else if (last_was_loading_ && st.visible_target > 0) {
        const size_t deferred = (st.configured_total > st.visible_target)
                                    ? (st.configured_total - st.visible_target)
                                    : 0;
        std::wstring msg = L"Visible videos ready (" +
                           std::to_wstring(st.visible_ready) + L"/" +
                           std::to_wstring(st.visible_target) + L")";
        if (deferred > 0) {
            msg += L" | " + std::to_wstring(deferred) + L" off-page deferred";
        }
        SetEventLog(msg);
    }
    last_was_loading_ = loading;
    last_ready_count_ = st.visible_ready;
    last_target_count_ = st.visible_target;
}

bool VideoMeetingForm::AssignVideoFileToUser(const std::string& uid,
                                             const std::wstring& file_path,
                                             bool random_offset) {
    if (!stage_ || uid.empty() || file_path.empty()) return false;
    stage_->ClearStreamFrame(uid, false);
    if (!media_mgr_.SetVideoFileSource(uid, file_path, random_offset)) {
        SetEventLog(L"Failed to open video file: " + file_path);
        return false;
    }
    // Disable horizontal mirroring for video files so subtitles/text read normally.
    stage_->SetParticipantMirror(uid, false);
    if (const auto* p = stage_->FindParticipant(uid)) {
        media_mgr_.SetUserMuted(uid, p->audio_muted);
    }
    RefreshParticipantSourceLabel(uid);
    const auto desc = media_mgr_.GetSourceDesc(uid);
    SetEventLog(L"Video source [" + std::wstring(uid.begin(), uid.end()) + L"] -> " + desc.label);
    return true;
}

bool VideoMeetingForm::AssignCameraToUser(const std::string& uid,
                                          const meeting_media::CameraDeviceInfo& cam) {
    if (!stage_ || uid.empty() || cam.symbolic_link.empty()) return false;
    stage_->ClearStreamFrame(uid, false);
    if (!media_mgr_.SetCameraSource(uid, cam.symbolic_link, cam.friendly_name)) {
        SetEventLog(L"Failed to open camera: " + cam.friendly_name);
        return false;
    }
    if (const auto* p = stage_->FindParticipant(uid)) {
        stage_->SetParticipantMirror(uid, p->is_local_self);
        media_mgr_.SetUserMuted(uid, p->audio_muted);
    }
    RefreshParticipantSourceLabel(uid);
    SetEventLog(L"Camera [" + std::wstring(uid.begin(), uid.end()) + L"] -> " + cam.friendly_name);
    return true;
}

bool VideoMeetingForm::AssignRandomFolderVideoToUser(const std::string& uid, bool random_offset) {
    if (folder_videos_.empty()) return false;
    std::mt19937 rng(static_cast<unsigned int>(::GetTickCount64()) ^
                     static_cast<unsigned int>(std::hash<std::string>{}(uid)));
    const size_t idx = rng() % folder_videos_.size();
    return AssignVideoFileToUser(uid, folder_videos_[idx], random_offset);
}

void VideoMeetingForm::AssignFolderVideosToAll(const std::wstring& folder_path) {
    if (!stage_ || folder_path.empty()) return;
    auto files = meeting_media::MediaSourceManager::ScanVideoFolder(folder_path);
    if (files.empty()) {
        SetEventLog(L"No video files (.mp4/.mov/.mkv/.wmv/.avi) found in: " + folder_path);
        return;
    }
    video_folder_ = folder_path;
    folder_videos_ = std::move(files);
    ReshuffleFolderVideos();
}

void VideoMeetingForm::ReshuffleFolderVideos() {
    if (!stage_ || folder_videos_.empty()) return;
    std::vector<std::wstring> pool = folder_videos_;
    std::mt19937 rng(static_cast<unsigned int>(::GetTickCount64()));
    std::shuffle(pool.begin(), pool.end(), rng);

    std::vector<std::string> uids;
    for (const auto& p : stage_->Participants()) {
        uids.push_back(p.user_id);
    }
    const std::vector<std::string> visible_ids = stage_->GetVisibleUserIds();

    // Prefer keeping an actually visible tile unmuted so audio comes from what the user sees.
    std::string active_audio_uid = stage_->SelectedUser();
    if (active_audio_uid.empty() || (!visible_ids.empty() && !IsUserVisible(active_audio_uid))) {
        active_audio_uid = !visible_ids.empty() ? visible_ids.front()
                                                : (!uids.empty() ? uids.front() : std::string());
    }

    size_t assigned = 0;
    media_mgr_.BeginBatchUpdate();
    for (size_t i = 0; i < uids.size(); ++i) {
        const bool should_mute = all_muted_ || (uids[i] != active_audio_uid);
        stage_->SetParticipantMuted(uids[i], should_mute);
        const std::wstring& file = pool[i % pool.size()];
        if (AssignVideoFileToUser(uids[i], file, true)) {
            media_mgr_.SetUserMuted(uids[i], should_mute);
            ++assigned;
        }
    }
    media_mgr_.SetVisibleUsers(visible_ids);
    media_mgr_.EndBatchUpdate();

    const size_t vis_count = visible_ids.size();
    const size_t off_page = (assigned > vis_count) ? (assigned - vis_count) : 0;
    SetEventLog(L"Queued " + std::to_wstring(vis_count) + L" visible tile(s) one-by-one (" +
                std::to_wstring(off_page) + L" off-page deferred, audio on " +
                std::wstring(active_audio_uid.begin(), active_audio_uid.end()) + L")");
}

void VideoMeetingForm::ResetUserSource(const std::string& uid) {
    media_mgr_.ClearSource(uid);
    if (stage_) stage_->ClearStreamFrame(uid, false);
    if (const auto* p = stage_->FindParticipant(uid)) {
        stage_->SetParticipantMirror(uid, p->is_local_self);
    }
    RefreshParticipantSourceLabel(uid);
    SetEventLog(L"Reset [" + std::wstring(uid.begin(), uid.end()) + L"] to synthetic test stream");
}

void VideoMeetingForm::ResetAllSources() {
    media_mgr_.BeginBatchUpdate();
    media_mgr_.ClearAllSources();
    media_mgr_.EndBatchUpdate();
    if (stage_) {
        std::vector<std::string> uids;
        for (const auto& p : stage_->Participants()) uids.push_back(p.user_id);
        for (const auto& uid : uids) {
            stage_->ClearStreamFrame(uid, false);
            if (const auto* p = stage_->FindParticipant(uid)) {
                stage_->SetParticipantMirror(uid, p->is_local_self);
            }
            RefreshParticipantSourceLabel(uid);
        }
        stage_->Invalidate();
    }
    last_was_loading_ = false;
    SetEventLog(L"Reset all tiles to synthetic test streams");
}

void VideoMeetingForm::AppendTileSourceMenuItems(const std::string& uid,
                                                 std::vector<nim_video::VideoMenuItem>& items) {
    const auto cur_desc = media_mgr_.GetSourceDesc(uid);
    const auto cams = meeting_media::MediaSourceManager::EnumerateCameras();

    auto make_sep = []() {
        nim_video::VideoMenuItem s;
        s.separator = true;
        return s;
    };

    // Insert video source controls right before the trailing "Remove Participant" item if present.
    size_t insert_pos = items.size();
    for (size_t i = 0; i < items.size(); ++i) {
        if (items[i].id == "remove") {
            insert_pos = (i > 0 && items[i - 1].separator) ? (i - 1) : i;
            break;
        }
    }

    std::vector<nim_video::VideoMenuItem> src_items;
    src_items.push_back(make_sep());

    {
        nim_video::VideoMenuItem pick_file;
        pick_file.id = "src_pick_file";
        pick_file.text = L"Set Video File (MP4)...";
        pick_file.checked = (cur_desc.kind == meeting_media::MediaSourceKind::VideoFile);
        pick_file.on_click = [this, uid]() {
            std::wstring path = meeting_media::PickVideoFileDialog(GetHWND());
            if (!path.empty()) {
                AssignVideoFileToUser(uid, path, false);
            }
        };
        src_items.push_back(std::move(pick_file));
    }

    {
        nim_video::VideoMenuItem pick_folder;
        pick_folder.id = "src_pick_folder";
        pick_folder.text = folder_videos_.empty()
            ? L"Set Video Folder (Random)..."
            : L"Random Video from Folder (" + std::to_wstring(folder_videos_.size()) + L")";
        pick_folder.on_click = [this, uid]() {
            if (folder_videos_.empty()) {
                std::wstring folder = meeting_media::PickVideoFolderDialog(GetHWND());
                if (!folder.empty()) {
                    auto files = meeting_media::MediaSourceManager::ScanVideoFolder(folder);
                    if (!files.empty()) {
                        video_folder_ = folder;
                        folder_videos_ = std::move(files);
                        AssignRandomFolderVideoToUser(uid, true);
                    } else {
                        SetEventLog(L"No video files found in: " + folder);
                    }
                }
            } else {
                AssignRandomFolderVideoToUser(uid, true);
            }
        };
        src_items.push_back(std::move(pick_folder));
    }

    if (cams.empty()) {
        nim_video::VideoMenuItem no_cam;
        no_cam.id = "src_no_cam";
        no_cam.text = L"Set Camera (None Detected)";
        no_cam.enabled = false;
        src_items.push_back(std::move(no_cam));
    } else {
        const size_t max_cams = (std::min)(cams.size(), static_cast<size_t>(3));
        for (size_t i = 0; i < max_cams; ++i) {
            const auto cam = cams[i];
            nim_video::VideoMenuItem cam_item;
            cam_item.id = "src_cam_" + std::to_string(i);
            std::wstring label = cam.friendly_name;
            if (label.size() > 24) label = label.substr(0, 21) + L"...";
            cam_item.text = L"Camera: " + label;
            cam_item.checked = (cur_desc.kind == meeting_media::MediaSourceKind::Camera &&
                                cur_desc.path_or_link == cam.symbolic_link);
            cam_item.on_click = [this, uid, cam]() {
                AssignCameraToUser(uid, cam);
            };
            src_items.push_back(std::move(cam_item));
        }
    }

    if (cur_desc.kind != meeting_media::MediaSourceKind::Synthetic) {
        nim_video::VideoMenuItem reset_item;
        reset_item.id = "src_reset_synth";
        reset_item.text = L"Reset Tile to Synthetic";
        reset_item.on_click = [this, uid]() {
            ResetUserSource(uid);
        };
        src_items.push_back(std::move(reset_item));
    }

    items.insert(items.begin() + static_cast<ptrdiff_t>(insert_pos),
                 std::make_move_iterator(src_items.begin()),
                 std::make_move_iterator(src_items.end()));
}

void VideoMeetingForm::ShowSettingsMenu() {
    if (!btn_settings_ || !stage_) return;

    auto make_sep = []() {
        nim_video::VideoMenuItem s;
        s.separator = true;
        return s;
    };

    std::vector<nim_video::VideoMenuItem> items;

    {
        nim_video::VideoMenuItem item;
        item.id = "settings_folder_all";
        item.text = folder_videos_.empty()
            ? L"Set Video Folder (All Tiles Random)..."
            : L"Change Video Folder (" + std::to_wstring(folder_videos_.size()) + L" files)...";
        item.on_click = [this]() {
            std::wstring folder = meeting_media::PickVideoFolderDialog(GetHWND());
            if (!folder.empty()) {
                AssignFolderVideosToAll(folder);
            }
        };
        items.push_back(std::move(item));
    }

    if (!folder_videos_.empty()) {
        nim_video::VideoMenuItem reshuffle;
        reshuffle.id = "settings_reshuffle";
        reshuffle.text = L"Re-Shuffle Folder Videos to All Tiles";
        reshuffle.on_click = [this]() {
            ReshuffleFolderVideos();
        };
        items.push_back(std::move(reshuffle));
    }

    {
        std::string target_uid = stage_->SelectedUser();
        if (target_uid.empty() && !stage_->Participants().empty()) {
            target_uid = stage_->Participants().front().user_id;
        }
        nim_video::VideoMenuItem pick_single;
        pick_single.id = "settings_pick_single";
        pick_single.text = L"Pick Video File for Selected Tile...";
        pick_single.enabled = !target_uid.empty();
        pick_single.on_click = [this, target_uid]() {
            std::wstring path = meeting_media::PickVideoFileDialog(GetHWND());
            if (!path.empty()) {
                AssignVideoFileToUser(target_uid, path, false);
            }
        };
        items.push_back(std::move(pick_single));
    }

    items.push_back(make_sep());

    const auto cams = meeting_media::MediaSourceManager::EnumerateCameras();
    std::string cam_target = stage_->SelectedUser();
    if (cam_target.empty() && !stage_->Participants().empty()) {
        cam_target = stage_->Participants().front().user_id;
    }
    if (cams.empty()) {
        nim_video::VideoMenuItem no_cam;
        no_cam.id = "settings_no_cam";
        no_cam.text = L"Camera: None Detected";
        no_cam.enabled = false;
        items.push_back(std::move(no_cam));
    } else {
        for (size_t i = 0; i < (std::min)(cams.size(), static_cast<size_t>(4)); ++i) {
            const auto cam = cams[i];
            nim_video::VideoMenuItem cam_item;
            cam_item.id = "settings_cam_" + std::to_string(i);
            std::wstring label = cam.friendly_name;
            if (label.size() > 22) label = label.substr(0, 19) + L"...";
            cam_item.text = L"Camera -> Selected: " + label;
            cam_item.enabled = !cam_target.empty();
            cam_item.on_click = [this, cam_target, cam]() {
                AssignCameraToUser(cam_target, cam);
            };
            items.push_back(std::move(cam_item));
        }
    }

    items.push_back(make_sep());

    {
        nim_video::VideoMenuItem audio_toggle;
        audio_toggle.id = "settings_audio";
        audio_toggle.text = L"Enable MP4 Audio Playback";
        audio_toggle.checked = media_mgr_.IsAudioPlaybackEnabled();
        audio_toggle.on_click = [this]() {
            bool next = !media_mgr_.IsAudioPlaybackEnabled();
            media_mgr_.SetAudioPlaybackEnabled(next);
            SetEventLog(next ? L"MP4 Audio Playback: ENABLED" : L"MP4 Audio Playback: MUTED");
        };
        items.push_back(std::move(audio_toggle));
    }

    {
        nim_video::VideoMenuItem reset_all;
        reset_all.id = "settings_reset_all";
        reset_all.text = L"Reset All Tiles to Synthetic";
        reset_all.on_click = [this]() {
            ResetAllSources();
        };
        items.push_back(std::move(reset_all));
    }

    ui::UiRect rc = btn_settings_->GetPos();
    POINT pt = {rc.left, rc.bottom + 4};
    ::ClientToScreen(GetHWND(), &pt);
    nim_video::VideoContextMenuWnd::Popup(GetHWND(), pt, std::move(items));
}

void VideoMeetingForm::UpdateToolbarVisuals() {
    if (!stage_) return;
    auto style_toggle = [](ui::Button* btn, bool active) {
        if (!btn) return;
        btn->SetStateColor(ui::kControlStateNormal, active ? L"#FF2563EB" : L"#FF1E293B");
    };
    style_toggle(btn_layout_grid_, stage_->GetLayoutMode() == nim_video::VideoLayoutMode::Grid);
    style_toggle(btn_layout_speaker_, stage_->GetLayoutMode() == nim_video::VideoLayoutMode::SpeakerFilmstrip);
    style_toggle(btn_layout_spotlight_, stage_->GetLayoutMode() == nim_video::VideoLayoutMode::Spotlight);
    style_toggle(btn_backend_gpu_, stage_->GetActualBackend() == nim_video::VideoBackendType::D3D11Offscreen);
    style_toggle(btn_backend_dcomp_, stage_->GetActualBackend() == nim_video::VideoBackendType::D3D11DirectComp);
    style_toggle(btn_backend_cpu_, stage_->GetActualBackend() == nim_video::VideoBackendType::SoftwareCpu);

    if (lbl_page_) {
        lbl_page_->SetText(std::to_wstring(stage_->GetPageIndex() + 1) + L" / " + std::to_wstring(stage_->GetPageCount()));
    }
    if (btn_cycle_sr_) {
        const auto* p = stage_->FindParticipant(stage_->SelectedUser());
        std::wstring sr = p ? nim_video::VideoEnhancePresetName(p->enhance_preset) : L"Off";
        btn_cycle_sr_->SetText(L"SR: " + sr);
    }
    if (btn_cycle_post_) {
        btn_cycle_post_->SetText(L"Post: " + std::wstring(nim_video::VideoPostEffectPresetName(stage_->GetPostEffectPreset())));
    }
}

void VideoMeetingForm::SetEventLog(const std::wstring& text) {
    if (lbl_event_log_) lbl_event_log_->SetText(text);
}

LRESULT VideoMeetingForm::OnClose(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled) {
    StopSyntheticFeedThread();
    ::PostQuitMessage(0);
    return __super::OnClose(uMsg, wParam, lParam, bHandled);
}

int VideoMeetingForm::RunSelfTest() {
    StopSyntheticFeedThread();
    if (!stage_) return 1;

    // Give stage an explicit deterministic layout rect.
    stage_->SetPos(ui::UiRect(0, 0, 960, 540));

    // 1. Push frames for all initial streams (including real D3D11Texture2D* on Mode A).
    stage_->SetBackendPreference(nim_video::VideoBackendPreference::D3D11Offscreen);
    stage_->ForceCompositeNow(true);
    if (stage_->GetActualBackend() != nim_video::VideoBackendType::D3D11Offscreen) {
        std::wcerr << L"[FAIL] Mode A D3D11 backend failed to initialize.\n";
        return 2;
    }

    for (int i = 0; i < 5; ++i) PushSyntheticFrameForStream(i, 1.0);
    UpdateGpuSharedTextureStream(1.0);

    // Also test DXGI Shared HANDLE + PackedYuvG_BR + PackedYuvR_GA + NV21 + BGRA32.
    std::vector<uint8_t> rgba, y, uv;
    GenerateAnimatedRgba(160, 90, 7, 1.0, false, rgba, nullptr);
    RgbaToNV12(rgba, 160, 90, y, uv, true);
    nim_video::VideoParticipantInfo extra;
    extra.user_id = "nv21_user";
    extra.display_name = L"NV21 Stream";
    stage_->UpsertParticipant(extra);
    stage_->PushVideoFrame("nv21_user", nim_video::VideoFrameView::FromNV21(y.data(), 160, uv.data(), 160, 160, 90));

    // Test DXGI legacy shared handle input.
    Microsoft::WRL::ComPtr<ID3D11Texture2D> shared_src;
    HANDLE shared_handle = nullptr;
    if (ID3D11Device* dev = stage_->GetD3D11Device()) {
        D3D11_TEXTURE2D_DESC sd = {};
        sd.Width = 160;
        sd.Height = 90;
        sd.MipLevels = 1;
        sd.ArraySize = 1;
        sd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        sd.SampleDesc.Count = 1;
        sd.Usage = D3D11_USAGE_DEFAULT;
        sd.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
        sd.MiscFlags = D3D11_RESOURCE_MISC_SHARED;
        D3D11_SUBRESOURCE_DATA init = {rgba.data(), 160 * 4, 0};
        if (SUCCEEDED(dev->CreateTexture2D(&sd, &init, shared_src.GetAddressOf())) && shared_src) {
            Microsoft::WRL::ComPtr<IDXGIResource> res;
            if (SUCCEEDED(shared_src.As(&res)) && res) {
                res->GetSharedHandle(&shared_handle);
            }
        }
    }
    if (shared_handle) {
        nim_video::VideoParticipantInfo sh_user;
        sh_user.user_id = "shared_handle_user";
        sh_user.display_name = L"SharedHandle";
        stage_->UpsertParticipant(sh_user);
        stage_->PushVideoFrame("shared_handle_user", nim_video::VideoFrameView::FromSharedHandle(shared_handle, 160, 90));
    }

    // 2. Exercise EVERY AlgorithmsUI shader enhancement preset on Mode A!
    const nim_video::VideoEnhancePreset all_presets[] = {
        nim_video::VideoEnhancePreset::None,
        nim_video::VideoEnhancePreset::DccCompute2x,
        nim_video::VideoEnhancePreset::DccPixel2x,
        nim_video::VideoEnhancePreset::CameraRaisr1x,
        nim_video::VideoEnhancePreset::CameraRaisr2x,
        nim_video::VideoEnhancePreset::CameraRaisr3x,
        nim_video::VideoEnhancePreset::ScreenRaisr2x,
    };
    for (auto pr : all_presets) {
        stage_->SetParticipantEnhancePreset("alice", pr);
        if (!stage_->ForceCompositeNow(true)) {
            std::wcerr << L"[FAIL] Composite failed for preset: " << nim_video::VideoEnhancePresetName(pr) << L"\n";
            return 3;
        }
    }

    // 3. Exercise Post-Composite Custom Shader Pipeline!
    stage_->SetPostEffectPreset(nim_video::VideoPostEffectPreset::UnsharpMask);
    if (!stage_->ForceCompositeNow(true)) return 4;
    stage_->SetPostEffectPreset(nim_video::VideoPostEffectPreset::WarmCinema);
    if (!stage_->ForceCompositeNow(true)) return 5;
    stage_->SetPostEffectPreset(nim_video::VideoPostEffectPreset::None);
    if (!stage_->ForceCompositeNow(true)) return 6;

    // Verify rendered pixels in Mode A are non-empty across tiles.
    int cw = 0, ch = 0, stride = 0;
    const uint8_t* px = stage_->GetComposedPixels(&cw, &ch, &stride);
    auto* alice_tile = stage_->FindOverlayByUserId("alice");
    if (!px || !alice_tile || !SampleTileHasColor(px, cw, ch, stride, alice_tile->GetPos(), 0xFF0B0F17)) {
        std::wcerr << L"[FAIL] Mode A GPU composed pixels empty for alice tile.\n";
        return 7;
    }
    const auto gpu_stats = stage_->GetStats();
    std::wcout << L"[PASS] Mode A D3D11 GPU (" << gpu_stats.adapter_name
               << L") composite=" << gpu_stats.last_composite_ms
               << L"ms readback=" << gpu_stats.last_readback_ms
               << L"ms tiles=" << gpu_stats.visible_tile_count
               << L" sharedHandle=" << (shared_handle ? L"OK" : L"SKIP") << L"\n";

    // 4. Exercise Mode B DirectComposition Zero-Readback + Synced Transparent Overlay!
    demo_gpu_tex_.Reset();
    shared_src.Reset();
    stage_->SetBackendPreference(nim_video::VideoBackendPreference::D3D11DirectComp);
    if (stage_->GetActualBackend() != nim_video::VideoBackendType::D3D11DirectComp) {
        std::wcerr << L"[FAIL] Mode B DirectComposition backend failed to initialize.\n";
        return 13;
    }
    UpdateGpuSharedTextureStream(1.5);
    // Normal Mode B present (sync_readback = false -> readback_ms MUST be 0.0)
    if (!stage_->ForceCompositeNow(false)) {
        std::wcerr << L"[FAIL] Mode B zero-readback Present failed.\n";
        return 14;
    }
    const auto dcomp_zero_stats = stage_->GetStats();
    // Diagnostic snapshot check + Mode B overlay Mute button verification
    if (!stage_->ForceCompositeNow(true)) return 15;
    px = stage_->GetComposedPixels(&cw, &ch, &stride);
    auto* dcomp_alice = stage_->FindOverlayByUserId("alice");
    if (!px || !dcomp_alice || !SampleTileHasColor(px, cw, ch, stride, dcomp_alice->GetPos(), 0xFF0B0F17)) {
        std::wcerr << L"[FAIL] Mode B composed pixels or overlay missing.\n";
        return 16;
    }
    const bool b_muted_before = stage_->FindParticipant("alice")->audio_muted;
    if (!dcomp_alice->GetMuteButton()) return 17;
    dcomp_alice->GetMuteButton()->Activate();
    if (stage_->FindParticipant("alice")->audio_muted == b_muted_before) {
        std::wcerr << L"[FAIL] Mode B Overlay Mute button click failed.\n";
        return 18;
    }
    stage_->SetParticipantMuted("alice", b_muted_before);
    std::wcout << L"[PASS] Mode B DirectComposition (" << dcomp_zero_stats.adapter_name
               << L") composite=" << dcomp_zero_stats.last_composite_ms
               << L"ms readback=" << dcomp_zero_stats.last_readback_ms
               << L"ms (zero-readback) + Overlay Mute OK\n";

    // 5. Exercise Mode C CPU fallback and verify rendered pixels.
    demo_gpu_tex_.Reset();
    stage_->SetBackendPreference(nim_video::VideoBackendPreference::SoftwareCpu);
    if (!stage_->ForceCompositeNow(true) ||
        stage_->GetActualBackend() != nim_video::VideoBackendType::SoftwareCpu) {
        std::wcerr << L"[FAIL] Mode C CPU fallback failed.\n";
        return 8;
    }
    px = stage_->GetComposedPixels(&cw, &ch, &stride);
    alice_tile = stage_->FindOverlayByUserId("alice");
    if (!px || !alice_tile || !SampleTileHasColor(px, cw, ch, stride, alice_tile->GetPos(), 0xFF0B0F17)) {
        std::wcerr << L"[FAIL] Mode C CPU composed pixels empty for alice tile.\n";
        return 9;
    }
    const auto cpu_stats = stage_->GetStats();
    std::wcout << L"[PASS] Mode C CPU fallback composite=" << cpu_stats.last_composite_ms << L"ms\n";

    // 5. Verify Duilib overlay interaction: clicking Mute button toggles user's mute state + fires callback!
    bool mute_callback_fired = false;
    stage_->AttachTileAction([&](const std::string& uid, nim_video::VideoTileAction act) {
        if (uid == "alice" && act == nim_video::VideoTileAction::ToggleMute) {
            mute_callback_fired = true;
        }
    });
    const bool before_muted = stage_->FindParticipant("alice")->audio_muted;
    ui::Button* mute_btn = alice_tile->GetMuteButton();
    if (!mute_btn) {
        std::wcerr << L"[FAIL] Mute button missing on tile overlay.\n";
        return 10;
    }
    mute_btn->Activate();
    const bool after_muted = stage_->FindParticipant("alice")->audio_muted;
    if (!mute_callback_fired || after_muted == before_muted) {
        std::wcerr << L"[FAIL] Clicking tile Mute button did not toggle mute state.\n";
        return 11;
    }
    std::wcout << L"[PASS] Overlay Mute button click toggled alice muted=" << (after_muted ? L"true" : L"false") << L"\n";

    // 6. Verify context menu builder (including real video source entries) & menu item execution.
    size_t menu_item_count = 0;
    bool has_video_file_item = false;
    bool has_video_folder_item = false;
    stage_->AttachTileContextMenu([&](const std::string& uid, POINT, std::vector<nim_video::VideoMenuItem>& items, bool& handled) {
        if (uid == "alice") {
            AppendTileSourceMenuItems(uid, items);
            menu_item_count = items.size();
            for (auto& it : items) {
                if (it.id == "src_pick_file") has_video_file_item = true;
                if (it.id == "src_pick_folder") has_video_folder_item = true;
                if (it.id == "mute" && it.on_click) {
                    it.on_click();
                }
            }
            handled = true;  // Do not block automated test with interactive popup
        }
    });
    ui::EventArgs rclick{};
    rclick.Type = ui::kEventMouseRightButtonUp;
    rclick.ptMouse = {alice_tile->GetPos().left + 20, alice_tile->GetPos().top + 20};
    alice_tile->HandleMessage(rclick);
    if (menu_item_count < 10 || !has_video_file_item || !has_video_folder_item ||
        stage_->FindParticipant("alice")->audio_muted != before_muted) {
        std::wcerr << L"[FAIL] Right-click context menu dispatch failed.\n";
        return 12;
    }

    // 7. Verify MediaSourceManager initialization, camera enumeration, and folder scan API.
    const bool mf_ok = media_mgr_.Initialize();
    const auto cams = meeting_media::MediaSourceManager::EnumerateCameras();
    const auto scanned = meeting_media::MediaSourceManager::ScanVideoFolder(ResolveShaderDir());
    media_mgr_.Shutdown();
    if (!mf_ok || !btn_settings_) {
        std::wcerr << L"[FAIL] MediaSourceManager init or btn_settings missing.\n";
        return 19;
    }
    std::wcout << L"[PASS] Right-click context menu (" << menu_item_count
               << L" items, video source actions OK) & MediaSourceManager (MF OK, cameras="
               << cams.size() << L", scan=" << scanned.size() << L").\n";

    return 0;
}
