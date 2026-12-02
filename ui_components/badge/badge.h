#pragma once

#include "duilib/UIlib.h"

namespace ui {

class Badge : public Label {
public:
    Badge();
    void SetValue(int value);
    int GetValue() const { return value_; }
    void SetMaximum(int maximum);
    void SetDot(bool dot);
    void SetShowZero(bool show);
    bool IsVisible() const override;
    UINT GetControlFlags() const override { return UIFLAG_DEFAULT; }
    void SetAttribute(const std::wstring& name, const std::wstring& value) override;
    CSize EstimateText(CSize available, bool& reestimate) override;

private:
    void Refresh();
    int value_ = 0;
    int maximum_ = 99;
    int dot_size_ = 8;
    bool dot_ = false;
    bool show_zero_ = false;
};

} // namespace ui
