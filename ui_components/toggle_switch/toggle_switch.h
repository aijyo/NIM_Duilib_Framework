#pragma once

#include "duilib/UIlib.h"
#include "../motion/motion.h"

namespace ui {

class ToggleSwitch : public CheckBox {
public:
    ToggleSwitch();
    void Selected(bool selected, bool notify = false) override;
    void SetAttribute(const std::wstring& name, const std::wstring& value) override;
    CSize EstimateText(CSize available, bool& reestimate) override;

private:
    void PaintText(IRenderContext* render) override;
    int track_width_ = 40, track_height_ = 22, thumb_gap_ = 3, label_gap_ = 9;
    int duration_ = 130;
    std::wstring on_color_, off_color_, thumb_color_, disabled_color_, focus_color_;
    double position_ = 0;
    MotionTimeline motion_;
};

} // namespace ui
