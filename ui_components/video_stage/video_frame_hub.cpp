#include "video_frame_hub.h"
#include <algorithm>
#include <cstring>

namespace nim_video {
namespace {

bool CopyPlane(const uint8_t* src, int src_stride, int row_bytes, int rows,
               std::vector<uint8_t>& dst, int& dst_stride, int& dst_w, int& dst_h) {
    if (!src || row_bytes <= 0 || rows <= 0) return false;
    if (src_stride == 0) src_stride = row_bytes;
    if (std::abs(src_stride) < row_bytes) return false;

    const size_t total = static_cast<size_t>(row_bytes) * static_cast<size_t>(rows);
    dst.resize(total);
    dst_stride = row_bytes;
    dst_w = row_bytes;
    dst_h = rows;

    if (src_stride == row_bytes) {
        std::memcpy(dst.data(), src, total);
    } else if (src_stride > 0) {
        for (int y = 0; y < rows; ++y) {
            std::memcpy(dst.data() + static_cast<size_t>(y) * row_bytes,
                        src + static_cast<size_t>(y) * src_stride,
                        static_cast<size_t>(row_bytes));
        }
    } else {
        // Bottom-up stride support.
        const int abs_stride = -src_stride;
        for (int y = 0; y < rows; ++y) {
            const uint8_t* src_row = src + static_cast<size_t>(rows - 1 - y) * abs_stride;
            std::memcpy(dst.data() + static_cast<size_t>(y) * row_bytes,
                        src_row,
                        static_cast<size_t>(row_bytes));
        }
    }
    return true;
}

bool CopyFrameToBuffer(const VideoFrameView& src, VideoFrameBuffer& dst) {
    if (src.width <= 0 || src.height <= 0 || src.format == VideoPixelFormat::Unknown) {
        return false;
    }

    dst.format = src.format;
    dst.color_space = src.color_space;
    dst.width = src.width;
    dst.height = src.height;
    dst.timestamp_us = src.timestamp_us;
    dst.alpha_blend = src.alpha_blend;
    dst.d3d11_texture.Reset();
    dst.d3d11_subresource = 0;
    dst.shared_handle = nullptr;
    dst.is_nt_shared_handle = false;

    const int w = src.width;
    const int h = src.height;
    const int cw = (w + 1) / 2;
    const int ch = (h + 1) / 2;

    switch (src.format) {
    case VideoPixelFormat::I420:
        return CopyPlane(src.planes[0], src.strides[0], w, h, dst.planes[0], dst.strides[0], dst.plane_widths[0], dst.plane_heights[0]) &&
               CopyPlane(src.planes[1], src.strides[1], cw, ch, dst.planes[1], dst.strides[1], dst.plane_widths[1], dst.plane_heights[1]) &&
               CopyPlane(src.planes[2], src.strides[2], cw, ch, dst.planes[2], dst.strides[2], dst.plane_widths[2], dst.plane_heights[2]);

    case VideoPixelFormat::I420A:
        return CopyPlane(src.planes[0], src.strides[0], w, h, dst.planes[0], dst.strides[0], dst.plane_widths[0], dst.plane_heights[0]) &&
               CopyPlane(src.planes[1], src.strides[1], cw, ch, dst.planes[1], dst.strides[1], dst.plane_widths[1], dst.plane_heights[1]) &&
               CopyPlane(src.planes[2], src.strides[2], cw, ch, dst.planes[2], dst.strides[2], dst.plane_widths[2], dst.plane_heights[2]) &&
               CopyPlane(src.planes[3], src.strides[3], w, h, dst.planes[3], dst.strides[3], dst.plane_widths[3], dst.plane_heights[3]);

    case VideoPixelFormat::NV12:
    case VideoPixelFormat::NV21:
        return CopyPlane(src.planes[0], src.strides[0], w, h, dst.planes[0], dst.strides[0], dst.plane_widths[0], dst.plane_heights[0]) &&
               CopyPlane(src.planes[1], src.strides[1], cw * 2, ch, dst.planes[1], dst.strides[1], dst.plane_widths[1], dst.plane_heights[1]);

    case VideoPixelFormat::NV12A:
        return CopyPlane(src.planes[0], src.strides[0], w, h, dst.planes[0], dst.strides[0], dst.plane_widths[0], dst.plane_heights[0]) &&
               CopyPlane(src.planes[1], src.strides[1], cw * 2, ch, dst.planes[1], dst.strides[1], dst.plane_widths[1], dst.plane_heights[1]) &&
               CopyPlane(src.planes[2], src.strides[2], w, h, dst.planes[2], dst.strides[2], dst.plane_widths[2], dst.plane_heights[2]);

    case VideoPixelFormat::BGRA32:
    case VideoPixelFormat::RGBA32:
        return CopyPlane(src.planes[0], src.strides[0], w * 4, h, dst.planes[0], dst.strides[0], dst.plane_widths[0], dst.plane_heights[0]);

    case VideoPixelFormat::PackedYuvG_BR:
    case VideoPixelFormat::PackedYuvR_GA:
        return CopyPlane(src.planes[0], src.strides[0], w * 4, h, dst.planes[0], dst.strides[0], dst.plane_widths[0], dst.plane_heights[0]) &&
               CopyPlane(src.planes[1], src.strides[1], cw * 4, ch, dst.planes[1], dst.strides[1], dst.plane_widths[1], dst.plane_heights[1]);

    case VideoPixelFormat::D3D11Texture2D:
        if (!src.d3d11_texture && !src.shared_handle) return false;
        dst.d3d11_texture = src.d3d11_texture;
        dst.d3d11_subresource = src.d3d11_subresource;
        dst.shared_handle = src.shared_handle;
        dst.is_nt_shared_handle = src.is_nt_shared_handle;
        return true;

    case VideoPixelFormat::Unknown:
        break;
    }
    return false;
}

}  // namespace

std::shared_ptr<VideoFrameHub::StreamSlot> VideoFrameHub::GetOrCreateSlot(const std::string& user_id) {
    std::lock_guard<std::mutex> lock(map_mutex_);
    if (allowed_filter_enabled_ && allowed_streams_.find(user_id) == allowed_streams_.end()) {
        return nullptr;
    }
    auto it = slots_.find(user_id);
    if (it != slots_.end()) return it->second;
    auto slot = std::make_shared<StreamSlot>();
    slots_.emplace(user_id, slot);
    return slot;
}

std::shared_ptr<VideoFrameHub::StreamSlot> VideoFrameHub::FindSlot(const std::string& user_id) const {
    std::lock_guard<std::mutex> lock(map_mutex_);
    auto it = slots_.find(user_id);
    return it != slots_.end() ? it->second : nullptr;
}

bool VideoFrameHub::PushFrame(const std::string& user_id, const VideoFrameView& frame) {
    if (user_id.empty()) return false;
    auto slot = GetOrCreateSlot(user_id);
    if (!slot) return false;

    std::lock_guard<std::mutex> wlock(slot->write_mutex);
    int target_write_idx = 0;
    {
        std::lock_guard<std::mutex> slock(slot->swap_mutex);
        target_write_idx = slot->write_idx;
    }

    VideoFrameBuffer& dst = slot->buffers[target_write_idx];
    if (!CopyFrameToBuffer(frame, dst)) {
        return false;
    }

    uint64_t seq = 0;
    {
        std::lock_guard<std::mutex> slock(slot->swap_mutex);
        seq = slot->next_seq++;
        dst.sequence = seq;
        std::swap(slot->write_idx, slot->latest_idx);
        slot->has_new_latest = true;
    }

    slot->published_seq.store(seq, std::memory_order_release);
    global_revision_.fetch_add(1, std::memory_order_release);
    return true;
}

void VideoFrameHub::RemoveStream(const std::string& user_id) {
    std::lock_guard<std::mutex> lock(map_mutex_);
    slots_.erase(user_id);
    global_revision_.fetch_add(1, std::memory_order_release);
}

void VideoFrameHub::SetAllowedStreams(const std::vector<std::string>& allowed_ids) {
    std::lock_guard<std::mutex> lock(map_mutex_);
    allowed_filter_enabled_ = true;
    allowed_streams_.clear();
    allowed_streams_.reserve(allowed_ids.size());
    for (const auto& id : allowed_ids) {
        allowed_streams_.insert(id);
    }
    bool pruned = false;
    for (auto it = slots_.begin(); it != slots_.end();) {
        if (allowed_streams_.find(it->first) == allowed_streams_.end()) {
            it = slots_.erase(it);
            pruned = true;
        } else {
            ++it;
        }
    }
    if (pruned) {
        global_revision_.fetch_add(1, std::memory_order_release);
    }
}

void VideoFrameHub::Clear() {
    std::lock_guard<std::mutex> lock(map_mutex_);
    slots_.clear();
    allowed_streams_.clear();
    allowed_filter_enabled_ = false;
    global_revision_.fetch_add(1, std::memory_order_release);
}

uint64_t VideoFrameHub::GetLatestSequence(const std::string& user_id) const {
    auto slot = FindSlot(user_id);
    if (!slot) return 0;
    return slot->published_seq.load(std::memory_order_acquire);
}

const VideoFrameBuffer* VideoFrameHub::AcquireLatestFrame(const std::string& user_id,
                                                          uint64_t* out_sequence) {
    auto slot = FindSlot(user_id);
    if (!slot) {
        if (out_sequence) *out_sequence = 0;
        return nullptr;
    }

    int read_idx = 0;
    {
        std::lock_guard<std::mutex> slock(slot->swap_mutex);
        if (slot->has_new_latest) {
            std::swap(slot->read_idx, slot->latest_idx);
            slot->has_new_latest = false;
        }
        read_idx = slot->read_idx;
    }

    const VideoFrameBuffer& buf = slot->buffers[read_idx];
    if (!buf.IsValid()) {
        if (out_sequence) *out_sequence = 0;
        return nullptr;
    }
    if (out_sequence) *out_sequence = buf.sequence;
    return &buf;
}

}  // namespace nim_video
