#include "video_layout.h"
#include <algorithm>
#include <cmath>

namespace nim_video {
namespace {

int FindPrimaryIndex(const std::vector<VideoParticipantInfo>& participants,
                     const std::string& explicit_id) {
    if (participants.empty()) return -1;
    if (!explicit_id.empty()) {
        for (size_t i = 0; i < participants.size(); ++i) {
            if (participants[i].user_id == explicit_id) return static_cast<int>(i);
        }
    }
    for (size_t i = 0; i < participants.size(); ++i) {
        if (participants[i].is_pinned) return static_cast<int>(i);
    }
    for (size_t i = 0; i < participants.size(); ++i) {
        if (participants[i].is_screen_share) return static_cast<int>(i);
    }
    for (size_t i = 0; i < participants.size(); ++i) {
        if (participants[i].is_speaking) return static_cast<int>(i);
    }
    return 0;
}

float ResolveRadius(const VideoParticipantInfo& p, float default_radius) {
    return p.corner_radius >= 0.0f ? p.corner_radius : default_radius;
}

void ChooseGridDimensions(int count, int area_w, int area_h, int& out_cols, int& out_rows) {
    if (count <= 1) {
        out_cols = 1;
        out_rows = 1;
        return;
    }
    const double target_aspect = 16.0 / 9.0;
    double best_score = -1.0;
    int best_cols = 1;
    int best_rows = count;

    for (int cols = 1; cols <= count; ++cols) {
        int rows = (count + cols - 1) / cols;
        double cell_w = static_cast<double>(area_w) / cols;
        double cell_h = static_cast<double>(area_h) / rows;
        if (cell_w <= 0 || cell_h <= 0) continue;

        double fit_w = cell_w;
        double fit_h = cell_w / target_aspect;
        if (fit_h > cell_h) {
            fit_h = cell_h;
            fit_w = cell_h * target_aspect;
        }
        double score = fit_w * fit_h;
        // Slightly prefer balanced rows over awkward sparse last rows.
        int empty_slots = cols * rows - count;
        score *= (1.0 - 0.02 * empty_slots);
        if (score > best_score) {
            best_score = score;
            best_cols = cols;
            best_rows = rows;
        }
    }
    out_cols = best_cols;
    out_rows = best_rows;
}

}  // namespace

VideoLayoutResult DefaultVideoLayoutEngine::Compute(
    int stage_width,
    int stage_height,
    const std::vector<VideoParticipantInfo>& participants,
    const VideoLayoutConfig& config) const {
    VideoLayoutResult result;
    if (stage_width <= 0 || stage_height <= 0 || participants.empty()) {
        return result;
    }

    const int pad = (std::max)(0, config.padding);
    const int gap = (std::max)(0, config.gap);
    const int avail_w = (std::max)(1, stage_width - pad * 2);
    const int avail_h = (std::max)(1, stage_height - pad * 2);
    const int total = static_cast<int>(participants.size());

    if (config.mode == VideoLayoutMode::Grid) {
        const int per_page = (std::max)(1, (std::min)(25, config.max_tiles_per_page));
        result.page_count = (total + per_page - 1) / per_page;
        result.page_index = (std::max)(0, (std::min)(config.page_index, result.page_count - 1));

        const int start = result.page_index * per_page;
        const int count = (std::min)(per_page, total - start);
        int cols = 1, rows = 1;
        ChooseGridDimensions(count, avail_w, avail_h, cols, rows);

        const int cell_w = (std::max)(1, (avail_w - gap * (cols - 1)) / cols);
        const int cell_h = (std::max)(1, (avail_h - gap * (rows - 1)) / rows);

        for (int i = 0; i < count; ++i) {
            int row = i / cols;
            int col = i % cols;
            // Center the last row when it has fewer items than cols.
            int items_in_row = (row == rows - 1) ? (count - row * cols) : cols;
            int row_width = items_in_row * cell_w + (items_in_row - 1) * gap;
            int row_offset_x = pad + (avail_w - row_width) / 2;

            TilePlacement tp;
            const auto& p = participants[start + i];
            tp.user_id = p.user_id;
            tp.rect.left = row_offset_x + col * (cell_w + gap);
            tp.rect.top = pad + row * (cell_h + gap);
            tp.rect.right = tp.rect.left + cell_w;
            tp.rect.bottom = tp.rect.top + cell_h;
            tp.corner_radius = ResolveRadius(p, config.corner_radius);
            tp.is_primary = (count == 1) || p.is_pinned || p.is_screen_share;
            result.placements.push_back(std::move(tp));
        }
        return result;
    }

    const int primary_idx = FindPrimaryIndex(participants, config.primary_user_id);

    if (config.mode == VideoLayoutMode::Spotlight || total == 1) {
        result.page_count = 1;
        result.page_index = 0;

        TilePlacement main_tp;
        const auto& primary = participants[primary_idx];
        main_tp.user_id = primary.user_id;
        main_tp.rect = {pad, pad, pad + avail_w, pad + avail_h};
        main_tp.corner_radius = ResolveRadius(primary, config.corner_radius);
        main_tp.is_primary = true;
        result.placements.push_back(std::move(main_tp));

        // Optional local self PiP in bottom-right corner if another participant is spotlighted.
        if (total > 1) {
            int pip_idx = -1;
            for (int i = 0; i < total; ++i) {
                if (i == primary_idx) continue;
                if (participants[i].is_local_self) {
                    pip_idx = i;
                    break;
                }
            }
            if (pip_idx >= 0) {
                int pip_w = (std::max)(140, (std::min)(260, avail_w / 4));
                int pip_h = (std::max)(84, pip_w * 9 / 16);
                int margin = 16;
                if (pip_w + margin * 2 < avail_w && pip_h + margin * 2 < avail_h) {
                    TilePlacement pip;
                    pip.user_id = participants[pip_idx].user_id;
                    pip.rect.right = pad + avail_w - margin;
                    pip.rect.bottom = pad + avail_h - margin;
                    pip.rect.left = pip.rect.right - pip_w;
                    pip.rect.top = pip.rect.bottom - pip_h;
                    pip.corner_radius = ResolveRadius(participants[pip_idx], config.corner_radius);
                    pip.is_primary = false;
                    result.placements.push_back(std::move(pip));
                }
            }
        }
        return result;
    }

    // SpeakerFilmstrip: top thumbnail strip + large primary speaker area below.
    std::vector<int> others;
    others.reserve(total - 1);
    for (int i = 0; i < total; ++i) {
        if (i != primary_idx) others.push_back(i);
    }

    const int max_strip = 5;
    result.page_count = (std::max)(1, (static_cast<int>(others.size()) + max_strip - 1) / max_strip);
    result.page_index = (std::max)(0, (std::min)(config.page_index, result.page_count - 1));

    const int strip_start = result.page_index * max_strip;
    const int strip_count = (std::min)(max_strip, static_cast<int>(others.size()) - strip_start);

    const int strip_h = (std::max)(92, (std::min)(156, avail_h / 4));
    const int main_top = pad + strip_h + gap;
    const int main_h = (std::max)(1, pad + avail_h - main_top);

    if (strip_count > 0) {
        const int max_thumb_w = (avail_w - gap * (strip_count - 1)) / strip_count;
        const int ideal_thumb_w = strip_h * 16 / 9;
        const int thumb_w = (std::max)(1, (std::min)(max_thumb_w, ideal_thumb_w));
        const int total_strip_w = thumb_w * strip_count + gap * (strip_count - 1);
        const int strip_x = pad + (avail_w - total_strip_w) / 2;

        for (int i = 0; i < strip_count; ++i) {
            const auto& p = participants[others[strip_start + i]];
            TilePlacement tp;
            tp.user_id = p.user_id;
            tp.rect.left = strip_x + i * (thumb_w + gap);
            tp.rect.top = pad;
            tp.rect.right = tp.rect.left + thumb_w;
            tp.rect.bottom = pad + strip_h;
            tp.corner_radius = ResolveRadius(p, config.corner_radius);
            tp.is_primary = false;
            result.placements.push_back(std::move(tp));
        }
    }

    TilePlacement primary_tp;
    const auto& primary = participants[primary_idx];
    primary_tp.user_id = primary.user_id;
    primary_tp.rect = {pad, main_top, pad + avail_w, main_top + main_h};
    primary_tp.corner_radius = ResolveRadius(primary, config.corner_radius);
    primary_tp.is_primary = true;
    result.placements.push_back(std::move(primary_tp));
    return result;
}

}  // namespace nim_video
