#include "stdafx.h"
#include "stock_chart_form.h"
#include "studio_controls.h"
#include "ui_components/advanced_controls.h"
#include "../stock_chart/sample_data.h"

namespace
{

class StockChartForm : public ui::WindowImplBase
{
  public:
    std::wstring GetWindowClassName() const override
    {
        return L"ControlsStockChart";
    }
    std::wstring GetSkinFolder() override
    {
        return L"stock_chart";
    }
    std::wstring GetSkinFile() override
    {
        return L"chart.xml";
    }

    void InitWindow() override
    {
        chart_ = static_cast<ui::StockChart *>(FindControl(L"chart"));
        dates_ = static_cast<ui::DateRangePicker *>(FindControl(L"dates"));
        auto *heading = FindControl(L"chart_status")->GetParent();
        heading->GetItemAt(0)->SetFixedWidth(DUI_LENGTH_AUTO);
        heading->GetItemAt(0)->SetMargin({0, 0, 18, 0});
        FindControl(L"chart_status")->SetMargin({0, 0, 18, 0});
        price_ = new ui::Label;
        price_->SetFixedWidth(86);
        price_->SetAttribute(L"valign", L"center");
        price_->SetAttribute(L"font", L"system_bold_18");
        heading->AddAt(price_, 2);
        auto *refresh = new ui::Button;
        heading->AddAt(refresh, 3);
        refresh->SetClass(L"chart_action");
        refresh->SetFixedWidth(116);
        refresh->SetText(L"刷新报价");
        refresh->SetStateColor(ui::kControlStateNormal, L"workspace_tint");
        refresh->AttachClick([this](ui::EventArgs *) {
            RefreshPrice();
            return true;
        });
        ApplyChartSkin();
        auto *tools = new gallery::ChartTools;
        tools->SetAttribute(L"float", L"true");
        tools->SetAttribute(L"halign", L"right");
        tools->SetAttribute(L"valign", L"center");
        tools->SetFixedWidth(142);
        tools->SetFixedHeight(50);
        chart_->GetParent()->Add(tools);
        tools->action = [this](int action) {
            if (action == 3)
                chart_->SetViewport(chart_->GetData().Domain());
            else
                chart_->ZoomAt(action == 1 ? 1.3 : 1.0 / 1.3, 0.5);
        };
        chart_->SetDisplayUtcOffsetMinutes(480);

        static_cast<ui::Option *>(FindControl(L"minutes"))->AttachSelect([this](ui::EventArgs *) {
            chart_->SetEventMarkers({});
            chart_->SetIntradayPoints(stock_example::Minutes());
            chart_->SetSessions(stock_example::Sessions());
            chart_->SetPreviousClose(58.0);
            chart_->SetViewport(chart_->GetData().Domain());
            SnapPrice();
            dates_->SetEnabled(false);
            return true;
        });

        for (const auto name : {L"days", L"years"})
        {
            const bool yearly = std::wstring(name) == L"years";
            static_cast<ui::Option *>(FindControl(name))->AttachSelect([this, yearly](ui::EventArgs *) {
                LoadBars(yearly);
                return true;
            });
        }

        static_cast<ui::Option *>(FindControl(L"cpu"))->AttachSelect([this](ui::EventArgs *) {
            SelectBackend(ui::ChartBackend::Cpu);
            return true;
        });
        static_cast<ui::Option *>(FindControl(L"d2d"))->AttachSelect([this](ui::EventArgs *) {
            SelectBackend(ui::ChartBackend::Direct2D);
            return true;
        });
        static_cast<ui::Option *>(FindControl(L"d2d_gpu"))->AttachSelect([this](ui::EventArgs *) {
            SelectBackend(ui::ChartBackend::Direct2DHardware);
            return true;
        });

        static_cast<ui::Button *>(FindControl(L"latest"))->AttachClick([this](ui::EventArgs *) {
            const auto domain = chart_->GetData().Domain();
            const auto view = chart_->GetViewport();
            chart_->SetViewport({domain.end - (view.end - view.begin), domain.end});
            return true;
        });

        dates_->AttachValueChange([this](ui::EventArgs *) {
            const auto first = Midnight(dates_->GetStartDate());
            const auto last = Midnight(dates_->GetEndDate());
            if (first >= 0 && last >= first && !chart_->SetTimeRange(first, last + 86399))
            {
                dates_->SetValue(L"", L"", false);
            }
            return true;
        });

        LoadBars(false);
    }

    LRESULT HandleMessage(UINT message, WPARAM w, LPARAM l) override
    {
        if (message == ui::GlobalManager::GetSkinChangedMessage() && chart_)
            ApplyChartSkin();
        return WindowImplBase::HandleMessage(message, w, l);
    }

  private:
    double LastPrice() const
    {
        const auto &data = chart_->GetData();
        const auto last = data.Size() - 1;
        return data.IsMinute() ? data.Minute(last).price : data.Bar(last).close;
    }
    void ShowPrice(double price)
    {
        display_price_ = price;
        price_->SetText(nbase::StringPrintf(L"%.2f", price));
    }
    void SnapPrice()
    {
        quote_motion_.Cancel();
        price_->SetStateTextColor(ui::kControlStateNormal, L"workspace_ink");
        if (chart_->GetData().Size())
            ShowPrice(LastPrice());
    }
    void RefreshPrice()
    {
        const auto &data = chart_->GetData();
        if (!data.Size())
            return;
        const auto last = data.Size() - 1;
        const double goal = LastPrice() + (up_tick_ ? 0.68 : -0.52);
        if (data.IsMinute())
        {
            auto point = data.Minute(last);
            point.price = goal;
            if (!chart_->UpsertMinute(point))
                return;
        }
        else
        {
            auto bar = data.Bar(last);
            bar.close = goal;
            bar.high = (std::max)(bar.high, goal);
            bar.low = (std::min)(bar.low, goal);
            if (!chart_->UpsertBar(bar))
                return;
        }
        up_tick_ = !up_tick_;
        const double from = display_price_;
        price_->SetStateTextColor(ui::kControlStateNormal, goal >= from ? L"studio_success" : L"studio_alert");
        quote_motion_.Play(
            620, ui::MotionEasing::EaseOut, [this, from, goal](double t) { ShowPrice(from + (goal - from) * t); },
            [this]() { price_->SetStateTextColor(ui::kControlStateNormal, L"workspace_ink"); });
    }
    void ApplyChartSkin()
    {
        auto style = chart_->GetStyle();
        style.background = ui::GlobalManager::GetTextColor(L"studio_surface");
        style.text = ui::GlobalManager::GetTextColor(L"workspace_ink");
        style.grid = ui::GlobalManager::GetTextColor(L"workspace_line");
        style.line = ui::GlobalManager::GetTextColor(L"workspace_accent");
        chart_->SetStyle(style);
    }
    void SelectBackend(ui::ChartBackend requested)
    {
        chart_->SetRenderer(requested);
        ::UpdateWindow(m_hWnd);
        std::wstring status = L"模拟行情 · ";
        switch (chart_->GetActualRenderTarget())
        {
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
        if (requested == ui::ChartBackend::Direct2DHardware && FAILED(chart_->GetHardwareResult()))
        {
            status += L"（硬件渲染不可用）";
        }
        if (auto *label = static_cast<ui::Label *>(FindControl(L"chart_status")))
        {
            label->SetText(status);
        }
    }

    static int64_t Midnight(const std::wstring &value)
    {
        int year = 0, month = 0, day = 0;
        if (swscanf_s(value.c_str(), L"%d-%d-%d", &year, &month, &day) != 3)
        {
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
        chart_->SetMovingAverages({{5, 0xffa97e22}, {20, 0xff6966b0}});
        chart_->SetVisibleRange(yearly ? 0 : count - (std::min)(count, size_t(150)), count);
        chart_->SetEventMarkers({{marker, L"Event"}});
        SnapPrice();
        dates_->SetEnabled(true);
        dates_->SetValue(L"", L"", false);
    }

    ui::Label *price_ = nullptr;
    double display_price_ = 0;
    bool up_tick_ = true;
    ui::MotionTimeline quote_motion_;
    ui::StockChart *chart_ = nullptr;
    ui::DateRangePicker *dates_ = nullptr;
};

} // namespace

ui::WindowImplBase *CreateStockChartForm()
{
    return new StockChartForm;
}
