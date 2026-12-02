#pragma once

#include "stock/calc.hpp"

#include <algorithm>
#include <cstdint>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace stock_example {

enum class IndicatorPane { Main, Secondary };

struct ParameterField {
    std::wstring label;
    int value;
    int maximum;
};

struct LegendField {
    std::string formula;
    std::string field; // The exact IndicatorLine::name returned by stock_calc.
    IndicatorPane pane;
    bool histogram;
    std::uint32_t color; // ARGB, stable across pane switches and output order changes.
};

class IndicatorSettings {
  public:
    // The desktop editor caps parameters; the calculation library is independently usable.
    static constexpr int maximum_parameter = 10000;

    static const std::vector<std::string> &choices(IndicatorPane pane) {
        static const std::vector<std::string> main{"NONE", "SMA", "EMA", "BOLL"};
        static const std::vector<std::string> secondary{"VOL", "MACD", "RSI", "KDJ"};
        return pane == IndicatorPane::Main ? main : secondary;
    }

    const std::string &selected(IndicatorPane pane) const {
        return pane == IndicatorPane::Main ? main_ : secondary_;
    }

    bool select(IndicatorPane pane, std::string_view id) {
        const auto &options = choices(pane);
        if (std::find(options.begin(), options.end(), id) == options.end())
            throw std::invalid_argument("indicator is unavailable in this pane");
        auto &current = pane == IndicatorPane::Main ? main_ : secondary_;
        if (current == id)
            return false;
        current.assign(id);
        return true;
    }

    std::vector<ParameterField> fields(IndicatorPane pane) const {
        const auto &name = selected(pane);
        const auto &definition = definitions().at(name);
        auto edit = saved_.find(name);
        auto result = definition.parameters;
        if (edit != saved_.end()) {
            for (std::size_t i = 0; i < result.size(); ++i)
                result[i].value = edit->second[i];
        }
        return result;
    }

    std::wstring parameter_text(IndicatorPane pane) const {
        std::wstring result;
        for (const auto &field : fields(pane)) {
            if (!result.empty())
                result += L", ";
            result += std::to_wstring(field.value);
        }
        return result;
    }

    // Empty return means success. Invalid edits never partially update remembered values.
    std::wstring apply_text(IndicatorPane pane, std::wstring_view text) {
        const auto &name = selected(pane);
        const auto &parameters = definitions().at(name).parameters;
        text = trim(text);
        if (parameters.empty())
            return text.empty() ? L"" : L"该指标没有可编辑的参数。";
        std::vector<int> values;
        for (;;) {
            if (values.size() == parameters.size())
                return count_error(parameters.size());
            const auto comma = text.find_first_of(L",，");
            const auto token = trim(text.substr(0, comma));
            const auto &parameter = parameters[values.size()];
            int value = 0;
            for (wchar_t ch : token) {
                if (ch < L'0' || ch > L'9' || value > (parameter.maximum - (ch - L'0')) / 10)
                    return value_error(parameter);
                value = value * 10 + (ch - L'0');
            }
            if (value == 0)
                return value_error(parameter);
            values.push_back(value);
            if (comma == std::wstring_view::npos)
                break;
            text.remove_prefix(comma + 1);
        }
        if (values.size() != parameters.size())
            return count_error(parameters.size());
        if (name == "MACD" && values[0] >= values[1])
            return L"MACD 的快线周期须小于慢线周期。";
        saved_[name] = std::move(values);
        return {};
    }

    std::vector<stock::IndicatorSpec> specs() const {
        std::vector<stock::IndicatorSpec> result;
        for (auto pane : {IndicatorPane::Main, IndicatorPane::Secondary}) {
            const auto &name = selected(pane);
            if (name == "NONE")
                continue;
            stock::IndicatorSpec spec{name, {}};
            for (const auto &field : fields(pane))
                spec.periods.push_back(field.value);
            result.push_back(std::move(spec));
        }
        return result;
    }

    std::vector<LegendField> legend() const {
        std::vector<LegendField> result;
        for (auto pane : {IndicatorPane::Main, IndicatorPane::Secondary}) {
            const auto &name = selected(pane);
            for (const auto &line : definitions().at(name).lines)
                result.push_back({name, line.field, pane, line.histogram, line.color});
        }
        return result;
    }

  private:
    struct Line {
        const char *field;
        bool histogram;
        std::uint32_t color;
    };
    struct Definition {
        std::vector<ParameterField> parameters;
        std::vector<Line> lines;
    };

    static const std::map<std::string, Definition> &definitions() {
        constexpr auto cap = maximum_parameter;
        static const std::map<std::string, Definition> options{
            {"NONE", {{}, {}}},
            {"SMA", {{{L"均线周期", 5, cap}}, {{"SMA", false, 0xff985f0c}}}},
            {"EMA", {{{L"均线周期", 12, cap}}, {{"EMA", false, 0xff7b55b2}}}},
            {"BOLL",
             {{{L"均线周期", 20, cap}, {L"标准差倍数", 2, cap}},
              {{"MID", false, 0xff985f0c}, {"UPPER", false, 0xff7b55b2}, {"LOWER", false, 0xff2885a1}}}},
            {"VOL", {{}, {{"VOL", true, 0xff49758d}}}},
            {"MACD",
             {{{L"快线", 12, cap}, {L"慢线", 26, cap}, {L"信号线", 9, cap}},
              {{"DIF", false, 0xff985f0c}, {"DEA", false, 0xff7b55b2}, {"MACD", true, 0xff417f73}}}},
            {"RSI", {{{L"强弱周期", 14, cap}}, {{"RSI", false, 0xff7b55b2}}}},
            {"KDJ",
             {{{L"周期", 9, cap}, {L"K 平滑", 3, cap}, {L"D 平滑", 3, cap}},
              {{"K", false, 0xff985f0c}, {"D", false, 0xff7b55b2}, {"J", false, 0xff2885a1}}}}};
        return options;
    }

    static std::wstring_view trim(std::wstring_view value) {
        constexpr auto space = L" \t\n\r\u3000";
        const auto begin = value.find_first_not_of(space);
        if (begin == std::wstring_view::npos)
            return {};
        return value.substr(begin, value.find_last_not_of(space) - begin + 1);
    }
    static std::wstring count_error(std::size_t n) {
        return L"请输入 " + std::to_wstring(n) + L" 个参数，使用逗号分隔。";
    }
    static std::wstring value_error(const ParameterField &field) {
        return field.label + L"须为 1 至 " + std::to_wstring(field.maximum) + L" 的整数。";
    }

    std::string main_ = "SMA";
    std::string secondary_ = "VOL";
    std::map<std::string, std::vector<int>> saved_;
};

} // namespace stock_example
