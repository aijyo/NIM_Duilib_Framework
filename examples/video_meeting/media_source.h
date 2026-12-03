#pragma once

#include "ui_components/video_stage/video_types.h"
#include <windows.h>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace meeting_media {

struct CameraDeviceInfo {
    std::wstring friendly_name;
    std::wstring symbolic_link;
};

enum class MediaSourceKind {
    Synthetic = 0,
    VideoFile,
    Camera,
};

struct MediaSourceDesc {
    MediaSourceKind kind = MediaSourceKind::Synthetic;
    std::wstring path_or_link;
    std::wstring label;
    bool random_start_offset = false;
};

struct MediaLoadStats {
    size_t configured_total = 0;  // Total participants assigned a real media source
    size_t visible_target = 0;    // Real-source participants currently visible on stage
    size_t visible_ready = 0;     // Visible real-source participants that have emitted a frame
    size_t queued = 0;            // Visible real-source participants waiting in serial loader
    bool opening = false;         // True while loader_thread_ is actively opening a source
};

// Manages per-participant real Media Foundation video (+ lazy PCM audio) readers
// for MP4/MOV/MKV/WMV/AVI files and live Windows webcams.
//
// Design:
// - Source configuration (configs_) is decoupled from active decoders (active_readers_).
// - Only participants in the current visible set (SetVisibleUsers) are opened & decoded;
//   off-page/hidden participants keep their config without holding decoders or threads.
// - Visible sources are opened serially one-by-one on a dedicated loader thread so
//   MFCreateSourceReaderFromURL / DXVA MFTs never contend or stall the UI thread.
// - Retired/off-page decoders are torn down asynchronously on a background reaper thread
//   so UI actions (switching folders, paging, layout changes) never block on thread::join().
class MediaSourceManager {
public:
    using FrameCallback = std::function<void(const std::string& user_id,
                                             const nim_video::VideoFrameView& frame)>;
    using AudioLevelCallback = std::function<void(const std::string& user_id, float level)>;

    MediaSourceManager();
    ~MediaSourceManager();
    MediaSourceManager(const MediaSourceManager&) = delete;
    MediaSourceManager& operator=(const MediaSourceManager&) = delete;

    bool Initialize();
    void Shutdown();

    void SetFrameCallback(FrameCallback cb) { on_frame_ = std::move(cb); }
    void SetAudioLevelCallback(AudioLevelCallback cb) { on_audio_level_ = std::move(cb); }

    // Enumerates connected Windows capture cameras via Media Foundation.
    static std::vector<CameraDeviceInfo> EnumerateCameras();

    // Scans a directory (non-recursive first, then up to 2 levels deep if empty) for video files.
    static std::vector<std::wstring> ScanVideoFolder(const std::wstring& folder_path);

    // Updates the ordered list of currently visible user_ids (highest priority first).
    // Off-page readers are retired asynchronously; newly visible ones enter the serial loader.
    void SetVisibleUsers(const std::vector<std::string>& visible_user_ids);

    // Optional batch scope when configuring many participants at once (triggers one reconcile at end).
    void BeginBatchUpdate();
    void EndBatchUpdate();

    // Assigns a video file or camera source to a specific participant (non-blocking config update).
    bool SetVideoFileSource(const std::string& user_id,
                            const std::wstring& file_path,
                            bool random_start_offset = false);
    bool SetCameraSource(const std::string& user_id,
                         const std::wstring& symbolic_link,
                         const std::wstring& friendly_name);
    void ClearSource(const std::string& user_id);
    void ClearAllSources();

    bool HasRealSource(const std::string& user_id) const;
    MediaSourceDesc GetSourceDesc(const std::string& user_id) const;
    MediaLoadStats GetLoadStats() const;

    // Synchronizes participant mute state and global audio toggle with lazy waveOut playback.
    void SetUserMuted(const std::string& user_id, bool muted);
    void SetAudioPlaybackEnabled(bool enabled);
    bool IsAudioPlaybackEnabled() const { return audio_enabled_.load(std::memory_order_acquire); }

private:
    struct UserSourceConfig {
        MediaSourceDesc desc;
        bool muted = false;
        uint64_t revision = 0;
    };

    struct ActiveReader;

    void EnsureServiceThreadsLocked();
    void ReconcileLocked();
    void RetireReaderLocked(std::shared_ptr<ActiveReader> reader);
    void RunLoaderLoop();
    void RunReaperLoop();
    void OpenAndStartReader(std::shared_ptr<ActiveReader> reader);
    void JoinAndDestroyReader(std::shared_ptr<ActiveReader> reader);

    void RunAudioFileWorker(std::shared_ptr<ActiveReader> reader);

    bool mf_initialized_ = false;
    bool shutdown_ = false;
    std::atomic<bool> audio_enabled_{true};
    std::atomic<bool> loader_opening_{false};
    FrameCallback on_frame_;
    AudioLevelCallback on_audio_level_;

    mutable std::mutex mutex_;
    uint64_t next_revision_ = 1;
    int batch_depth_ = 0;
    bool visibility_filter_enabled_ = false;
    std::vector<std::string> visible_order_;
    std::unordered_set<std::string> visible_set_;

    std::unordered_map<std::string, UserSourceConfig> configs_;
    std::unordered_map<std::string, std::shared_ptr<ActiveReader>> active_readers_;
    std::deque<std::shared_ptr<ActiveReader>> load_queue_;
    std::deque<std::shared_ptr<ActiveReader>> retire_queue_;

    std::condition_variable loader_cv_;
    std::condition_variable reaper_cv_;
    std::thread loader_thread_;
    std::thread reaper_thread_;
};

// Native Windows file & folder picker helpers (using COM IFileOpenDialog).
std::wstring PickVideoFileDialog(HWND owner_hwnd);
std::wstring PickVideoFolderDialog(HWND owner_hwnd);

}  // namespace meeting_media
