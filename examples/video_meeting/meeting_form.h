#pragma once

#include "duilib/UIlib.h"
#include "media_source.h"
#include "ui_components/video_stage/video_stage_box.h"
#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

class VideoMeetingForm : public ui::WindowImplBase {
public:
    explicit VideoMeetingForm(bool layered_window = true, std::wstring drag_log_path = L"");
    ~VideoMeetingForm() override;

    std::wstring GetSkinFolder() override { return L"video_meeting"; }
    std::wstring GetSkinFile() override { return L"main.xml"; }
    std::wstring GetWindowClassName() const override { return L"NimVideoMeetingForm"; }
    ui::Control* CreateControl(const std::wstring& pstrClass) override;

    void InitWindow() override;
    LRESULT HandleMessage(UINT uMsg, WPARAM wParam, LPARAM lParam) override;
    LRESULT OnClose(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled) override;

    // Runs deterministic automated verification of Mode A (D3D11 GPU + all formats +
    // AlgorithmsUI DCC/RAISR shaders + Custom PS), Mode C (CPU), and UI mute/menu events.
    int RunSelfTest();

private:
    void SetupInitialParticipants();
    void StartSyntheticFeedThread();
    void StopSyntheticFeedThread();
    void PushSyntheticFrameForStream(int index, double t_sec);
    void UpdateGpuSharedTextureStream(double t_sec);
    void FlushPendingAudioLevels();
    void UpdateToolbarVisuals();
    void SetEventLog(const std::wstring& text);
    std::wstring ResolveShaderDir() const;

    // Video/audio source UI & assignment helpers
    void ShowSettingsMenu();
    void AppendTileSourceMenuItems(const std::string& uid, std::vector<nim_video::VideoMenuItem>& items);
    bool AssignVideoFileToUser(const std::string& uid, const std::wstring& file_path, bool random_offset = false);
    bool AssignCameraToUser(const std::string& uid, const meeting_media::CameraDeviceInfo& cam);
    bool AssignRandomFolderVideoToUser(const std::string& uid, bool random_offset = true);
    void AssignFolderVideosToAll(const std::wstring& folder_path);
    void ReshuffleFolderVideos();
    void ResetUserSource(const std::string& uid);
    void ResetAllSources();
    void RefreshParticipantSourceLabel(const std::string& uid);
    void OnVisibleUsersChanged(const std::vector<std::string>& visible_ids);
    bool IsUserVisible(const std::string& uid) const;
    void RefreshLoadProgressLog();

    bool layered_window_ = true;
    std::wstring drag_log_path_;
    FILE* drag_log_fp_ = nullptr;
    UINT resizing_edge_ = 0;
    POINT resize_start_cursor_ = {0, 0};
    RECT resize_start_rect_ = {0, 0, 0, 0};
    nim_video::VideoStageBox* stage_ = nullptr;
    ui::Label* lbl_mode_badge_ = nullptr;
    ui::Label* lbl_stats_ = nullptr;
    ui::Label* lbl_event_log_ = nullptr;
    ui::Label* lbl_page_ = nullptr;
    ui::Button* btn_settings_ = nullptr;
    ui::Button* btn_layout_grid_ = nullptr;
    ui::Button* btn_layout_speaker_ = nullptr;
    ui::Button* btn_layout_spotlight_ = nullptr;
    ui::Button* btn_backend_gpu_ = nullptr;
    ui::Button* btn_backend_dcomp_ = nullptr;
    ui::Button* btn_backend_cpu_ = nullptr;
    ui::Button* btn_cycle_sr_ = nullptr;
    ui::Button* btn_cycle_post_ = nullptr;

    std::atomic<bool> feed_running_{false};
    std::thread feed_thread_;
    std::atomic<int> dynamic_user_counter_{6};
    bool all_muted_ = false;

    mutable std::mutex visible_users_mutex_;
    bool visible_users_initialized_ = false;
    std::unordered_set<std::string> visible_users_;
    bool last_was_loading_ = false;
    size_t last_ready_count_ = 0;
    size_t last_target_count_ = 0;

    // Real video/audio source manager (MP4 files, random video folder, live cameras).
    meeting_media::MediaSourceManager media_mgr_;
    std::wstring video_folder_;
    std::vector<std::wstring> folder_videos_;
    std::unordered_map<std::string, std::wstring> base_display_names_;
    std::mutex audio_level_mutex_;
    std::unordered_map<std::string, float> pending_audio_levels_;
    int ui_tick_counter_ = 0;

    // For demonstrating zero-copy ID3D11Texture2D* input on the active D3D11 device.
    Microsoft::WRL::ComPtr<ID3D11Texture2D> demo_gpu_tex_;
    nbase::WeakCallbackFlag gpu_feed_timer_;
};
