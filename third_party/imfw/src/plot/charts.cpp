#include "imfw/plot/charts.h"

#include "imfw/ui/metrics.h"
#include "imfw/ui/scoped.h"

#include <implot.h>

#include <algorithm>
#include <array>
#include <vector>

namespace imfw::plot {

namespace {

constexpr int kStyleColorCount = 10;

void SetupValueAxis(const ChartOptions& options) {
    if (options.yMin.has_value() && options.yMax.has_value()) {
        ImPlot::SetupAxisLimits(ImAxis_Y1, *options.yMin, *options.yMax, ImPlotCond_Always);
    }
}

ImPlotAxisFlags ValueAxisFlags(const ChartOptions& options) noexcept {
    return options.yMin.has_value() && options.yMax.has_value() ? ImPlotAxisFlags_None
                                                                : ImPlotAxisFlags_AutoFit;
}

} // namespace

Context::Context() : context_(ImPlot::CreateContext()) {
    ImPlot::SetCurrentContext(context_);
}

Context::~Context() noexcept {
    ImPlot::DestroyContext(context_);
}

ScopedChartStyle::ScopedChartStyle() {
    const ThemeTokens& t = ActiveTokens();
    const ImVec4       grid(t.border.x, t.border.y, t.border.z, 0.55f);
    ImPlot::PushStyleColor(ImPlotCol_FrameBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImPlot::PushStyleColor(ImPlotCol_PlotBg, t.bgBase);
    ImPlot::PushStyleColor(ImPlotCol_PlotBorder, t.border);
    ImPlot::PushStyleColor(ImPlotCol_LegendBg, t.bgElevated);
    ImPlot::PushStyleColor(ImPlotCol_LegendBorder, t.border);
    ImPlot::PushStyleColor(ImPlotCol_LegendText, t.text);
    ImPlot::PushStyleColor(ImPlotCol_AxisText, t.textMuted);
    ImPlot::PushStyleColor(ImPlotCol_AxisGrid, grid);
    ImPlot::PushStyleColor(ImPlotCol_InlayText, t.text);
    ImPlot::PushStyleColor(ImPlotCol_Crosshairs, t.textMuted);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f); // vibo-ignore: RAII scope guard ctor
}

ScopedChartStyle::~ScopedChartStyle() noexcept {
    ImPlot::PopStyleColor(kStyleColorCount);
    ImGui::PopStyleVar(); // vibo-ignore: RAII scope guard dtor
}

ImVec4 ResolveSeriesColor(SeriesTone tone, std::size_t index, const ThemeTokens& t) noexcept {
    switch (tone) {
    case SeriesTone::Primary:
        return t.info;
    case SeriesTone::Success:
        return t.success;
    case SeriesTone::Warning:
        return t.warning;
    case SeriesTone::Danger:
        return t.danger;
    case SeriesTone::Neutral:
        return t.textMuted;
    case SeriesTone::Auto:
        break;
    }
    const std::array<ImVec4, 4> cycle = {t.info, t.success, t.warning, t.textMuted};
    return cycle[index % cycle.size()];
}

void TrendChart(const char* id, std::span<const Series> series, const ChartOptions& options) {
    const ui::ScopedId     guard(id);
    const ScopedChartStyle style;
    if (!ImPlot::BeginPlot("##trend", ImVec2(-1.0f, ui::Em(options.heightEm)), ImPlotFlags_NoMouseText)) {
        return;
    }

    double latest = 0.0;
    bool   any    = false;
    for (const Series& s : series) {
        if (s.data != nullptr && s.data->Size() > 0) {
            latest = any ? std::max(latest, s.data->LatestX()) : s.data->LatestX();
            any    = true;
        }
    }
    const bool windowed = options.xWindow > 0.0 && any;
    ImPlot::SetupAxes(options.xLabel, options.yLabel, windowed ? ImPlotAxisFlags_None : ImPlotAxisFlags_AutoFit,
                      ValueAxisFlags(options));
    if (windowed) {
        ImPlot::SetupAxisLimits(ImAxis_X1, latest - options.xWindow, latest, ImPlotCond_Always);
    }
    SetupValueAxis(options);

    for (std::size_t i = 0; i < series.size(); ++i) {
        const Series& s = series[i];
        if (s.data == nullptr || s.data->Size() == 0) {
            continue;
        }
        ImPlotSpec spec;
        spec.LineColor  = ResolveSeriesColor(s.tone, i, ActiveTokens());
        spec.LineWeight = std::max(1.0f, ui::Em(0.1f));
        spec.Offset     = static_cast<int>(s.data->Offset());
        ImPlot::PlotLine(s.label, s.data->Xs(), s.data->Ys(), static_cast<int>(s.data->Size()), spec);
    }
    ImPlot::EndPlot();
}

void BarChart(const char* id, std::span<const char* const> categories, std::span<const double> values,
              const ChartOptions& options, SeriesTone tone) {
    const ui::ScopedId     guard(id);
    const ScopedChartStyle style;
    if (!ImPlot::BeginPlot("##bars", ImVec2(-1.0f, ui::Em(options.heightEm)),
                           ImPlotFlags_NoLegend | ImPlotFlags_NoMouseText)) {
        return;
    }

    const std::size_t   count = std::min(categories.size(), values.size());
    std::vector<double> positions(count);
    for (std::size_t i = 0; i < count; ++i) {
        positions[i] = static_cast<double>(i);
    }

    ImPlot::SetupAxes(options.xLabel, options.yLabel, ImPlotAxisFlags_None, ValueAxisFlags(options));
    ImPlot::SetupAxisLimits(ImAxis_X1, -0.5, static_cast<double>(std::max<std::size_t>(count, 1)) - 0.5,
                            ImPlotCond_Always);
    SetupValueAxis(options);
    if (count > 0) {
        ImPlot::SetupAxisTicks(ImAxis_X1, positions.data(), static_cast<int>(count), categories.data());
        ImPlotSpec spec;
        spec.FillColor = ResolveSeriesColor(tone, 0, ActiveTokens());
        spec.LineColor = spec.FillColor;
        ImPlot::PlotBars("##values", values.data(), static_cast<int>(count), 0.6, 0.0, spec);
    }
    ImPlot::EndPlot();
}

} // namespace imfw::plot
