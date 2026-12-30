#pragma once

// 图表模块（可选目标 imfw::plot，基于 ImPlot）。配色跟随当前主题。

#include "imfw/plot/series.h"
#include "imfw/theme.h"

#include <cstdint>
#include <optional>
#include <span>

struct ImPlotContext;

namespace imfw::plot {

// ImPlot 上下文 RAII：在 OnStartup() 中创建，OnShutdown() 中释放。
class Context {
public:
    Context();
    ~Context() noexcept;

    Context(const Context&)            = delete;
    Context& operator=(const Context&) = delete;
    Context(Context&&)                 = delete;
    Context& operator=(Context&&)      = delete;

private:
    ImPlotContext* context_ = nullptr;
};

// 把主题配色应用到 ImPlot。内置图表已自动使用；直接调用 ImPlot 原生接口时用它保持一致。
class [[nodiscard]] ScopedChartStyle {
public:
    ScopedChartStyle();
    ~ScopedChartStyle() noexcept;

    ScopedChartStyle(const ScopedChartStyle&)            = delete;
    ScopedChartStyle& operator=(const ScopedChartStyle&) = delete;
    ScopedChartStyle(ScopedChartStyle&&)                 = delete;
    ScopedChartStyle& operator=(ScopedChartStyle&&)      = delete;
};

enum class SeriesTone : std::uint8_t {
    Auto, // 按系列序号轮换主题色
    Primary,
    Success,
    Warning,
    Danger,
    Neutral,
};

[[nodiscard]] ImVec4 ResolveSeriesColor(SeriesTone tone, std::size_t index, const ThemeTokens& tokens) noexcept;

struct Series {
    const char*       label = "";
    const TimeSeries* data  = nullptr;
    SeriesTone        tone  = SeriesTone::Auto;
};

struct ChartOptions {
    float                 heightEm = 14.0f;
    const char*           xLabel   = nullptr;
    const char*           yLabel   = nullptr;
    std::optional<double> yMin{}; // 与 yMax 同时给定时固定纵轴，否则自适应
    std::optional<double> yMax{};
    double                xWindow = 0.0; // >0 时只显示最新的这段横轴范围
};

void TrendChart(const char* id, std::span<const Series> series, const ChartOptions& options = {});

void BarChart(const char* id, std::span<const char* const> categories, std::span<const double> values,
              const ChartOptions& options = {}, SeriesTone tone = SeriesTone::Primary);

} // namespace imfw::plot
