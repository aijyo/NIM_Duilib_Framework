#pragma once
#include "duilib/UIlib.h"

namespace ui {

// Horizontal flow. Children keep their measured width; childmargin separates items and rows.
class WrapPanel : public Box {
public:
    WrapPanel();
    CSize EstimateSize(CSize available) override;
private:
    CSize lastAvailable_;
};

} // namespace ui
