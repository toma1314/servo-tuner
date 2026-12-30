#include "pages/page_util.h"
#include "pages/pages.h"

#include <imfw/plot/charts.h>
#include <implot.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <span>

namespace st {

using imfw::ui::ButtonVariant;
using imfw::ui::Em;
using imfw::ui::ScopedDisabled;
using imfw::ui::Status;

namespace {

struct Channel {
    const char* label;
    double Sample::* member;
    ImVec4           color;
};

// 直接按结构体步长绘制，不复制数据。
void Plot(const Channel& c, std::span<const Sample> s, float alpha = 1.0f, const char* suffix = "") {
    if (s.empty()) {
        return;
    }
    ImPlotSpec spec;
    spec.LineColor   = ImVec4(c.color.x, c.color.y, c.color.z, alpha);
    spec.LineWeight  = std::max(1.0f, Em(0.1f));
    spec.Stride      = static_cast<int>(sizeof(Sample));
    const auto label = std::string(c.label) + suffix;
    ImPlot::PlotLine(label.c_str(), &s.front().t, &(s.front().*(c.member)), static_cast<int>(s.size()), spec);
}

// 自动量程上下留白，避免曲线贴边。
struct FitPadding {
    FitPadding() { ImPlot::PushStyleVar(ImPlotStyleVar_FitPadding, ImVec2(0.0f, 0.08f)); }
    ~FitPadding() { ImPlot::PopStyleVar(); }
    FitPadding(const FitPadding&)            = delete;
    FitPadding& operator=(const FitPadding&) = delete;
};

void Band(double band) {
    ImPlotSpec spec;
    spec.LineColor                 = imfw::ActiveTokens().success;
    spec.LineColor.w               = 0.6f;
    const std::array<double, 2> ys = {band, -band};
    spec.Flags                     = ImPlotInfLinesFlags_Horizontal;
    ImPlot::PlotInfLines("到位误差带", ys.data(), 2, spec);
}

} // namespace

void ScopePage::OnGui() {
    DrawTestBar();
    ImGui::Spacing();
    const float height =
        std::max(Em(26.0f), ImGui::GetContentRegionAvail().y - ImGui::GetStyle().CellPadding.y * 2);
    if (!ImGui::BeginTable("scope_grid", 2, ImGuiTableFlags_None)) {
        return;
    }
    ImGui::TableSetupColumn("plots", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn("side", ImGuiTableColumnFlags_WidthFixed, Em(23.0f));
    ImGui::TableNextColumn();
    if (mode_ == 0) {
        DrawCapture(height);
    } else {
        DrawLive(height);
    }
    ImGui::TableNextColumn();
    if (ImGui::BeginChild("side_scroll", ImVec2(0.0f, height))) {
        DrawMetrics();
        ImGui::Spacing();
        DrawAdvice();
        ImGui::Spacing();
        DrawGains();
    }
    ImGui::EndChild();
    ImGui::EndTable();
}

void ScopePage::DrawTestBar() {
    const std::array modes{"单次捕获", "实时"};
    imfw::ui::SegmentedControl("##mode", mode_, modes);
    ImGui::SameLine(0.0f, Em(1.5f));
    CycleSpec& c = m_.cycle;
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("A");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(Em(7.0f));
    EditNumber("##a", c.a, "mm", -1e6, 1e6, "%.2f");
    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("B");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(Em(7.0f));
    EditNumber("##b", c.b, "mm", -1e6, 1e6, "%.2f");
    ImGui::SameLine();
    {
        const ScopedDisabled off(!m_.MotionReady());
        // 去往离当前位置较远的一端，保证每次测试都有完整行程。
        const double at     = m_.snap.latest.cmdPos;
        const double target = std::abs(at - c.a) > std::abs(at - c.b) ? c.a : c.b;
        if (imfw::ui::Button("单程测试", ButtonVariant::Primary)) {
            m_.session.MoveTo(target, m_.profile, m_.goal.settleBand);
        }
        Tooltip("以“运动调试”页的速度曲线走到较远的一端，并捕获响应");
    }
    ImGui::SameLine();
    {
        const ScopedDisabled off(!m_.latest);
        if (imfw::ui::Button("设为对比基准")) {
            m_.UseLatestAsBaseline();
        }
    }
    ImGui::SameLine();
    {
        const ScopedDisabled off(!m_.baseline);
        if (imfw::ui::Button("清除基准")) {
            m_.baseline.reset();
        }
    }
    if (!m_.MotionReady()) {
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        imfw::ui::TextMuted(!m_.Connected()              ? "未连接"
                            : m_.snap.estopLatched       ? "急停未复位"
                            : !m_.snap.status.enabled    ? "未使能"
                            : !m_.snap.status.referenced ? "零点未建立"
                                                         : "运行中");
    }
}

void ScopePage::DrawCapture(float height) {
    if (!m_.latest) {
        const imfw::ui::Card card("empty", ImVec2(0.0f, height));
        if (card) {
            WrappedMuted("还没有捕获数据。使能并建立零点后，点击“单程测试”；任何定位或往复运动也会自动捕获。");
        }
        return;
    }
    const auto&                        t   = imfw::ActiveTokens();
    const Capture&                     now = *m_.latest;
    const imfw::plot::ScopedChartStyle style;
    // 往返测试方向交替：方向相反时把基准镜像后再叠加，形状才可比较。
    if (m_.baseline && baselineKey_ != now.sequence * 1000003u + m_.baseline->sequence) {
        baselineKey_ = now.sequence * 1000003u + m_.baseline->sequence;
        mirrored_    = (now.target - now.start) * (m_.baseline->target - m_.baseline->start) < 0.0;
        baseline_    = m_.baseline->samples;
        if (mirrored_) {
            for (Sample& s : baseline_) {
                s.followErr = -s.followErr;
                s.actVel    = -s.actVel;
                s.cmdVel    = -s.cmdVel;
                s.torquePct = -s.torquePct;
            }
        }
    }
    const FitPadding pad;
    const bool       fit = fitted_ != now.sequence;
    fitted_              = now.sequence;
    if (!ImPlot::BeginSubplots("##capture", 3, 1, ImVec2(-1.0f, height),
                               ImPlotSubplotFlags_LinkCols | ImPlotSubplotFlags_NoTitle)) {
        return;
    }
    const auto begin = [&](const char* id, const char* yLabel, bool last) {
        if (fit) {
            ImPlot::SetNextAxesToFit();
        }
        if (!ImPlot::BeginPlot(id, ImVec2(-1, 0), ImPlotFlags_NoTitle)) {
            return false;
        }
        ImPlot::SetupAxes(last ? "时间 (s)" : nullptr, yLabel, last ? 0 : ImPlotAxisFlags_NoTickLabels);
        ImPlot::SetupLegend(ImPlotLocation_NorthEast, ImPlotLegendFlags_Horizontal | ImPlotLegendFlags_Outside);
        return true;
    };
    const auto draw = [&](const Channel& c) {
        if (m_.baseline && m_.baseline != m_.latest) {
            Plot(c, baseline_, 0.35f, mirrored_ ? "（基准，已镜像）" : "（基准）");
        }
        Plot(c, now.samples);
    };
    if (begin("##err", "跟随误差 (mm)", false)) {
        Band(now.settleBand);
        draw({"跟随误差", &Sample::followErr, t.warning});
        ImPlot::EndPlot();
    }
    if (begin("##vel", "速度 (mm/s)", false)) {
        Plot({"指令", &Sample::cmdVel, t.textMuted}, now.samples);
        draw({"实际", &Sample::actVel, t.info});
        ImPlot::EndPlot();
    }
    if (begin("##tq", "转矩 (%)", true)) {
        draw({"转矩", &Sample::torquePct, t.success});
        ImPlot::EndPlot();
    }
    ImPlot::EndSubplots();
}

void ScopePage::DrawLive(float height) {
    constexpr double kWindow = 5.0;
    m_.session.CopyRecent(kWindow, live_);
    const auto&                        t = imfw::ActiveTokens();
    const FitPadding                   pad;
    const imfw::plot::ScopedChartStyle style;
    if (!ImPlot::BeginSubplots("##live", 3, 1, ImVec2(-1.0f, height), ImPlotSubplotFlags_NoTitle)) {
        return;
    }
    const double end   = live_.empty() ? kWindow : live_.back().t;
    const auto   begin = [&](const char* id, const char* yLabel) {
        if (!ImPlot::BeginPlot(id, ImVec2(-1, 0), ImPlotFlags_NoTitle)) {
            return false;
        }
        ImPlot::SetupAxes(nullptr, yLabel, 0, ImPlotAxisFlags_AutoFit);
        ImPlot::SetupAxisLimits(ImAxis_X1, end - kWindow, end, ImPlotCond_Always);
        ImPlot::SetupLegend(ImPlotLocation_NorthEast, ImPlotLegendFlags_Horizontal | ImPlotLegendFlags_Outside);
        return true;
    };
    if (begin("##pos", "位置 (mm)")) {
        Plot({"指令", &Sample::cmdPos, t.textMuted}, live_);
        Plot({"实际", &Sample::actPos, t.info}, live_);
        ImPlot::EndPlot();
    }
    if (begin("##ferr", "跟随误差 (mm)")) {
        Plot({"跟随误差", &Sample::followErr, t.warning}, live_);
        ImPlot::EndPlot();
    }
    if (begin("##torque", "转矩 (%)")) {
        Plot({"转矩", &Sample::torquePct, t.success}, live_);
        ImPlot::EndPlot();
    }
    ImPlot::EndSubplots();
}

void ScopePage::DrawMetrics() {
    const imfw::ui::Card card("metrics", ImVec2(0, 0), true);
    if (!card) {
        return;
    }
    CardTitle("响应指标");
    const MoveMetrics  none;
    const MoveMetrics& a = m_.latest ? m_.latest->metrics : none;
    const MoveMetrics& b = m_.baseline ? m_.baseline->metrics : none;
    if (m_.latest && !a.valid) {
        imfw::ui::StatusBadge(Status::Warning, a.invalidReason.c_str());
    }
    if (ImGui::BeginTable("metric_table", 3, ImGuiTableFlags_BordersInnerH)) {
        ImGui::TableSetupColumn("指标", ImGuiTableColumnFlags_WidthStretch, 1.3f);
        ImGui::TableSetupColumn("本次", ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableSetupColumn("基准", ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableHeadersRow();
        const auto row = [](const char* name, const std::string& now, const std::string& base,
                            const char* help) {
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(name);
            Tooltip(help);
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(now.c_str());
            ImGui::TableNextColumn();
            imfw::ui::TextMuted(base.c_str());
        };
        const auto settle = [](const MoveMetrics& m) {
            return m.valid && !m.settled ? std::string("未到位") : Fmt(m.settlingTime * 1e3, 1, "ms");
        };
        row("整定时间", settle(a), settle(b), "指令结束到最后一次离开误差带的时间");
        row("超调", Fmt(a.overshoot * 1e3, 1, "µm"), Fmt(b.overshoot * 1e3, 1, "µm"),
            "沿运动方向越过目标的最大量");
        row("峰值误差", Fmt(a.peakFollowError, 3, "mm"), Fmt(b.peakFollowError, 3, "mm"),
            "指令与实际位置之差的最大值");
        row("稳态误差", Fmt(a.steadyError * 1e3, 1, "µm"), Fmt(b.steadyError * 1e3, 1, "µm"),
            "记录末段的平均误差");
        row("峰值转矩", Fmt(a.peakTorquePct, 0, "%"), Fmt(b.peakTorquePct, 0, "%"), "额定转矩百分比");
        row("静止纹波", Fmt(a.tailTorqueRipple, 1, "%"), Fmt(b.tailTorqueRipple, 1, "%"),
            "停止后转矩波动的一半；超过 10% 通常伴随啸叫，说明速度环接近失稳");
        row("残余振荡", Fmt(a.residualFrequency, 0, "Hz"), Fmt(b.residualFrequency, 0, "Hz"),
            "停止后的振荡频率。1 kHz 采样只能分辨 500 Hz 以下，更高频率会混叠成假频率");
        ImGui::EndTable();
    }
}

void ScopePage::DrawAdvice() {
    const imfw::ui::Card card("advice", ImVec2(0, 0), true);
    if (!card) {
        return;
    }
    CardTitle("整定建议");
    {
        imfw::ui::PropertyGrid grid("goal", 8.0f);
        if (grid) {
            grid.Row("到位误差带", "修改后对下一次捕获生效");
            double um = m_.goal.settleBand * 1e3;
            if (EditNumber("##band", um, "µm", 0.01, 1e6, "%.1f")) {
                m_.goal.settleBand = um * 1e-3;
            }
            grid.Row("目标整定时间");
            double ms = m_.goal.settlingTime * 1e3;
            if (EditNumber("##settle", ms, "ms", 0.1, 1e5, "%.1f")) {
                m_.goal.settlingTime = ms * 1e-3;
            }
            grid.Row("允许峰值误差");
            EditNumber("##fe", m_.goal.followError, "mm", 0.0001, 1e4);
        }
    }
    ImGui::Spacing();
    if (!m_.advice) {
        WrappedMuted(m_.latest ? "参数已改变，请重新测试后再看建议。" : "完成一次测试后给出建议。");
        return;
    }
    const TuningAdvice& a = *m_.advice;
    if (a.goalMet) {
        imfw::ui::StatusBadge(Status::Ok, "目标已达成");
    }
    ImGui::TextWrapped("%s", a.summary.c_str());
    for (const TuningSuggestion& s : a.suggestions) {
        const ParamDef& d = m_.params.Catalog().params[s.paramIndex];
        ImGui::Spacing();
        ImGui::TextColored(imfw::ActiveTokens().info, "%s  %s → %s", d.name.c_str(),
                           Fmt(d.ToDisplay(s.from), d.Decimals()).c_str(),
                           Fmt(d.ToDisplay(s.to), d.Decimals(), d.unit.c_str()).c_str());
        WrappedMuted(s.reason.c_str());
    }
    if (!a.suggestions.empty()) {
        ImGui::Spacing();
        const ScopedDisabled off(m_.writing || m_.snap.activity != Activity::Idle);
        if (imfw::ui::Button("采纳为暂存")) {
            m_.StageSuggestions();
        }
    }
}

void ScopePage::DrawGains() {
    const imfw::ui::Card card("gains", ImVec2(0, 0), true);
    if (!card) {
        return;
    }
    CardTitle("常用增益");
    std::size_t visibleStaged = 0;
    const bool  editable      = m_.snap.activity == Activity::Idle && !m_.writing;
    {
        imfw::ui::PropertyGrid grid("gain_grid", 8.0f);
        if (grid) {
            struct Item {
                const char* role;
                const char* label;
            };
            for (const Item& item : {Item{"inertia_ratio", "惯量比"}, Item{"position_gain", "位置环增益"},
                                     Item{"velocity_gain", "速度环增益"}, Item{"velocity_integral", "速度积分"},
                                     Item{"torque_filter", "转矩滤波"}, Item{"velocity_ff", "速度前馈"},
                                     Item{"torque_ff", "转矩前馈"}, Item{"notch_frequency", "陷波频率"}}) {
                const auto index = m_.params.Catalog().IndexOfRole(item.role);
                if (!index) {
                    continue;
                }
                const ParamDef&          d = m_.params.Catalog().params[*index];
                const ParamEntry&        e = m_.params.Entries()[*index];
                const imfw::ui::ScopedId id(item.role);
                grid.Row(item.label, d.code.c_str());
                const ScopedDisabled       off(!editable || !e.device);
                double                     v = d.ToDisplay(e.staged.value_or(e.device.value_or(d.min)));
                char                       format[8];
                imfw::ui::ScopedStyleColor color;
                std::snprintf(format, sizeof(format), "%%.%df", d.Decimals());
                if (e.staged) {
                    ++visibleStaged;
                    color.Push(ImGuiCol_Text, imfw::ActiveTokens().warning);
                }
                if (EditNumber("##v", v, d.unit.c_str(), d.ToDisplay(d.min), d.ToDisplay(d.max), format)) {
                    if (const Result r = m_.params.Stage(*index, d.ToRaw(v)); !r) {
                        m_.Log(imfw::LogLevel::Warn, r.message);
                    }
                }
            }
        }
    }
    ImGui::Spacing();
    const auto blocker = m_.WriteBlocker();
    {
        const ScopedDisabled off(blocker.has_value());
        const std::string    label = "写入 " + std::to_string(m_.params.StagedCount()) + " 项###write";
        if (imfw::ui::Button(label.c_str(), ButtonVariant::Primary)) {
            // 本页看不到的暂存项（例如导入的）必须先列出来确认。
            if (visibleStaged == m_.params.StagedCount()) {
                m_.WriteStaged();
            } else {
                ImGui::OpenPopup(kWriteConfirmId);
            }
        }
        Tooltip(blocker ? blocker->c_str() : "写入前自动备份，失败自动回滚");
    }
    ImGui::SameLine();
    {
        const ScopedDisabled off(m_.params.StagedCount() == 0 || m_.writing);
        if (imfw::ui::Button("放弃")) {
            m_.params.UnstageAll();
        }
    }
    DrawWriteConfirm(m_);
}

} // namespace st
