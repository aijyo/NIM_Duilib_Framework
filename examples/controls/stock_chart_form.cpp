#include "stdafx.h"
#include "stock_chart_form.h"
#include "ui_components/advanced_controls.h"
#include "../stock_chart/sample_data.h"

namespace {

class StockChartForm : public ui::WindowImplBase {
public:
    std::wstring GetWindowClassName() const override { return L"ControlsStockChart"; }
    std::wstring GetSkinFolder() override { return L"stock_chart"; }
    std::wstring GetSkinFile() override { return L"chart.xml"; }

    void InitWindow() override
    {
        chart_ = static_cast<ui::StockChart*>(FindControl(L"chart"));
        dates_ = static_cast<ui::DateRangePicker*>(FindControl(L"dates"));
        chart_->SetDisplayUtcOffsetMinutes(480);

        static_cast<ui::Option*>(FindControl(L"minutes"))->AttachSelect([this](ui::EventArgs*) {
            chart_->SetEventMarkers({});
            chart_->SetIntradayPoints(stock_example::Minutes());
            chart_->SetSessions(stock_example::Sessions());
            chart_->SetPreviousClose(58.0);
            chart_->SetViewport(chart_->GetData().Domain());
            dates_->SetEnabled(false);
            return true;
        });

        for (const auto name : { L"days", L"years" }) {
            const bool yearly = std::wstring(name) == L"years";
            static_cast<ui::Option*>(FindControl(name))->AttachSelect([this, yearly](ui::EventArgs*) {
                LoadBars(yearly);
                return true;
            });
        }

        static_cast<ui::Option*>(FindControl(L"cpu"))->AttachSelect([this](ui::EventArgs*) {
            SelectBackend(ui::ChartBackend::Cpu);
            return true;
        });
        static_cast<ui::Option*>(FindControl(L"d2d"))->AttachSelect([this](ui::EventArgs*) {
            SelectBackend(ui::ChartBackend::Direct2D);
            return true;
        });
        static_cast<ui::Option*>(FindControl(L"d2d_gpu"))->AttachSelect([this](ui::EventArgs*) {
            SelectBackend(ui::ChartBackend::Direct2DHardware);
            return true;
        });

        static_cast<ui::Button*>(FindControl(L"latest"))->AttachClick([this](ui::EventArgs*) {
            const auto domain = chart_->GetData().Domain();
            const auto view = chart_->GetViewport();
            chart_->SetViewport({ domain.end - (view.end - view.begin), domain.end });
            return true;
        });

        dates_->AttachValueChange([this](ui::EventArgs*) {
            const auto first = Midnight(dates_->GetStartDate());
            const auto last = Midnight(dates_->GetEndDate());
            if (first >= 0 && last >= first && !chart_->SetTimeRange(first, last + 86399)) {
                dates_->SetValue(L"", L"", false);
            }
            return true;
        });

        LoadBars(false);
    }

private:
    void SelectBackend(ui::ChartBackend requested)
    {
        chart_->SetRenderer(requested);
        ::UpdateWindow(m_hWnd);
        std::wstring status = L"模拟行情 · ";
        switch (chart_->GetActualRenderTarget()) {
        case ui::ChartRenderTarget::CpuDib:
            status += L"CPU";
            break;
        case ui::ChartRenderTarget::Direct2DSharedBitmap:
            status += L"Direct2D 位图";
            break;
        case ui::ChartRenderTarget::Direct2DDeviceContext:
            status += L"Direct2D DC";
            break;
        case ui::ChartRenderTarget::Direct2DHardwareTexture:
            status += L"Direct2D GPU  " + chart_->GetRendererAdapterName();
            break;
        default:
            status += L"等待绘制";
            break;
        }
        if (requested == ui::ChartBackend::Direct2DHardware && FAILED(chart_->GetHardwareResult())) {
            status += L"（硬件渲染不可用）";
        }
        if (auto* label = static_cast<ui::Label*>(FindControl(L"chart_status"))) {
            label->SetText(status);
        }
    }

    static int64_t Midnight(const std::wstring& value)
    {
        int year = 0, month = 0, day = 0;
        if (swscanf_s(value.c_str(), L"%d-%d-%d", &year, &month, &day) != 3) {
            return -1;
        }
        return stock_example::Utc(year, month, day) - 8 * 3600;
    }

    void LoadBars(bool yearly)
    {
        auto bars = stock_example::Daily(yearly);
        const size_t count = bars.size();
        const int64_t marker = bars[count - (std::min)(count, size_t(13))].time;
        chart_->SetBars(std::move(bars));
        chart_->SetBarPeriod(yearly ? ui::StockBarPeriod::Year : ui::StockBarPeriod::Day);
        chart_->SetMovingAverages({ { 5, 0xffa97e22 }, { 20, 0xff6966b0 } });
        chart_->SetVisibleRange(yearly ? 0 : count - (std::min)(count, size_t(150)), count);
        chart_->SetEventMarkers({ { marker, L"Event" } });
        dates_->SetEnabled(true);
        dates_->SetValue(L"", L"", false);
    }

    ui::StockChart* chart_ = nullptr;
    ui::DateRangePicker* dates_ = nullptr;
};

} // namespace

void ShowStockChartForm(HWND owner)
{
    auto* window = new StockChartForm;
    if (window->Create(owner, L"行情图表 StockChart", WS_OVERLAPPEDWINDOW, 0, false)) {
        window->CenterWindow();
        window->ShowWindow();
    }
}
