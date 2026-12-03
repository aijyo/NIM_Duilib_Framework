#pragma once

#include "video_types.h"
#include <wrl/client.h>
#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace nim_video {

// Owned CPU/GPU frame snapshot stored in a stream's triple buffer.
struct VideoFrameBuffer {
    VideoPixelFormat format = VideoPixelFormat::Unknown;
    VideoColorSpace color_space = VideoColorSpace::BT601_Full;
    int width = 0;
    int height = 0;
    uint64_t timestamp_us = 0;
    uint64_t sequence = 0;
    float alpha_blend = 0.0f;

    // Tightly packed plane buffers for CPU formats.
    std::vector<uint8_t> planes[4];
    int strides[4] = {0, 0, 0, 0};
    int plane_widths[4] = {0, 0, 0, 0};
    int plane_heights[4] = {0, 0, 0, 0};

    // For VideoPixelFormat::D3D11Texture2D.
    Microsoft::WRL::ComPtr<ID3D11Texture2D> d3d11_texture;
    UINT d3d11_subresource = 0;
    HANDLE shared_handle = nullptr;
    bool is_nt_shared_handle = false;

    bool IsValid() const {
        if (width <= 0 || height <= 0 || format == VideoPixelFormat::Unknown) return false;
        if (format == VideoPixelFormat::D3D11Texture2D) {
            return d3d11_texture != nullptr || shared_handle != nullptr;
        }
        return !planes[0].empty();
    }

    void Clear() {
        format = VideoPixelFormat::Unknown;
        width = height = 0;
        sequence = 0;
        for (int i = 0; i < 4; ++i) {
            planes[i].clear();
            strides[i] = plane_widths[i] = plane_heights[i] = 0;
        }
        d3d11_texture.Reset();
        d3d11_subresource = 0;
        shared_handle = nullptr;
        is_nt_shared_handle = false;
    }
};

// Thread-safe per-stream triple-buffered frame hub.
// Decoder threads call PushFrame() without blocking rendering;
// the compositor thread/UI tick calls AcquireLatestFrame() to grab a stable read slot.
class VideoFrameHub {
public:
    VideoFrameHub() = default;
    ~VideoFrameHub() = default;
    VideoFrameHub(const VideoFrameHub&) = delete;
    VideoFrameHub& operator=(const VideoFrameHub&) = delete;

    // Called from any decoder/capture thread. Returns false if frame view is invalid.
    bool PushFrame(const std::string& user_id, const VideoFrameView& frame);

    // Removes a stream and releases its buffers.
    void RemoveStream(const std::string& user_id);
    // Restricts buffered streams strictly to the currently visible user_ids:
    // immediately frees all off-page StreamSlots and drops late pushes for non-visible users.
    void SetAllowedStreams(const std::vector<std::string>& allowed_ids);
    void Clear();

    // Returns the latest sequence number for a stream (0 if no frame yet).
    uint64_t GetLatestSequence(const std::string& user_id) const;

    // Acquires the latest frame into the consumer's stable read buffer if newer than
    // consumer_last_seq. Returns a non-null pointer to the readable frame (either newly
    // swapped or previously acquired), or nullptr if no frame exists for this stream.
    const VideoFrameBuffer* AcquireLatestFrame(const std::string& user_id,
                                               uint64_t* out_sequence = nullptr);

    // Global monotonic revision bumped on every PushFrame() so the compositor can
    // cheaply detect whether any stream has new video data.
    uint64_t GlobalRevision() const {
        return global_revision_.load(std::memory_order_acquire);
    }

private:
    struct StreamSlot {
        std::mutex write_mutex;  // Serializes multiple writers to the same user_id only
        std::mutex swap_mutex;   // Tiny lock protecting slot index swap (~ns)
        VideoFrameBuffer buffers[3];
        int write_idx = 0;
        int latest_idx = 1;
        int read_idx = 2;
        bool has_new_latest = false;
        uint64_t next_seq = 1;
        std::atomic<uint64_t> published_seq{0};
    };

    std::shared_ptr<StreamSlot> GetOrCreateSlot(const std::string& user_id);
    std::shared_ptr<StreamSlot> FindSlot(const std::string& user_id) const;

    mutable std::mutex map_mutex_;
    bool allowed_filter_enabled_ = false;
    std::unordered_set<std::string> allowed_streams_;
    std::unordered_map<std::string, std::shared_ptr<StreamSlot>> slots_;
    std::atomic<uint64_t> global_revision_{0};
};

}  // namespace nim_video
