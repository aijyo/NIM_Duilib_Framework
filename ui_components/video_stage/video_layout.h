#pragma once

#include "video_types.h"
#include <string>
#include <vector>

namespace nim_video {

struct TilePlacement {
    std::string user_id;
    RECT rect = {0, 0, 0, 0};  // Stage-local pixel coordinates (0..stage_w, 0..stage_h)
    float corner_radius = 8.0f;
    bool is_primary = false;
};

struct VideoLayoutConfig {
    VideoLayoutMode mode = VideoLayoutMode::Grid;
    int padding = 8;
    int gap = 8;
    float corner_radius = 8.0f;
    int max_tiles_per_page = 9;
    int page_index = 0;
    std::string primary_user_id;  // Optional explicit spotlight/speaker override
};

struct VideoLayoutResult {
    std::vector<TilePlacement> placements;
    int page_index = 0;
    int page_count = 1;
};

class IVideoLayoutEngine {
public:
    virtual ~IVideoLayoutEngine() = default;
    virtual VideoLayoutResult Compute(int stage_width,
                                      int stage_height,
                                      const std::vector<VideoParticipantInfo>& participants,
                                      const VideoLayoutConfig& config) const = 0;
};

class DefaultVideoLayoutEngine : public IVideoLayoutEngine {
public:
    VideoLayoutResult Compute(int stage_width,
                              int stage_height,
                              const std::vector<VideoParticipantInfo>& participants,
                              const VideoLayoutConfig& config) const override;
};

}  // namespace nim_video
