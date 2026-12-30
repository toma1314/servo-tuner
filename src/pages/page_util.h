#pragma once
// 页面共用的小工具。

#include <imfw/theme.h>
#include <imfw/ui/widgets.h>
#include <imgui.h>

#include <cmath>
#include <cstdio>
#include <string>

namespace st {

// NaN 显示为 "--"，绝不显示成 0。
inline std::string Fmt(double v, int decimals, const char* unit = "") {
    if (!std::isfinite(v)) {
        return "--";
    }
    char buf[64];
    // 四舍五入后为零时去掉负号，避免显示 "-0.0"。
    if (std::abs(v) < 0.5 * std::pow(10.0, -decimals)) {
        v = 0.0;
    }
    std::snprintf(buf, sizeof(buf), "%.*f%s%s", decimals, v, *unit != '\0' ? " " : "", unit);
    return buf;
}

// 提交式数值框：回车或失焦才生效。
inline bool EditNumber(const char* label, double& value, const char* unit, double min, double max,
                       const char* format = "%.3f") {
    imfw::ui::NumberOptions<double> o;
    o.min      = min;
    o.max      = max;
    o.format   = format;
    o.unit     = unit;
    double out = value;
    if (imfw::ui::NumberField<double>(label, value, out, o) == imfw::ui::EditState::Committed) {
        value = out;
        return true;
    }
    return false;
}

inline void CardTitle(const char* title) {
    const imfw::ui::ScopedText role(imfw::ui::TextRole::Subtitle);
    ImGui::TextUnformatted(title);
    ImGui::Spacing();
}

inline void Tooltip(const char* text) {
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled | ImGuiHoveredFlags_DelayShort)) {
        ImGui::SetTooltip("%s", text);
    }
}

inline void WrappedMuted(const char* text) {
    const imfw::ui::ScopedStyleColor color(ImGuiCol_Text, imfw::ActiveTokens().textMuted);
    ImGui::TextWrapped("%s", text);
}

} // namespace st
