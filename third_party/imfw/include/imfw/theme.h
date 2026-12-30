#pragma once

#include "imfw/app_config.h"

#include <imgui.h>

namespace imfw {

// 控件尺寸（Em 单位，随字号与 DPI 自动缩放）。
struct ControlMetrics {
    float heightSmEm       = 1.5f;
    float heightMdEm       = 2.0f;
    float heightLgEm       = 2.75f;
    float buttonMinWidthEm = 5.5f;
    float labelWidthEm     = 10.0f;
    float cardPadXEm       = 1.0f;
    float indicatorEm      = 1.125f; // 复选框、单选框、开关指示器
    float fieldMaxWidthEm  = 22.0f;  // PropertyGrid 中控件的最大宽度
    float cardPadYEm       = 1.0f;
};

struct ThemeTokens {
    ControlMetrics metrics{};

    float spacingXs     = 4.0f;
    float spacingSm     = 8.0f;
    float spacingMd     = 12.0f;
    float spacingLg     = 16.0f;
    float spacingXl     = 24.0f;
    float rounding      = 8.0f;
    float frameRounding = 4.0f;
    float borderSize    = 1.0f;

    ImVec4 bgBase{};
    ImVec4 bgSurface{};
    ImVec4 bgElevated{};
    ImVec4 border{};
    ImVec4 text{};
    ImVec4 textMuted{};
    ImVec4 textOnAccent{};
    ImVec4 accent{};
    ImVec4 accentHover{};
    ImVec4 accentActive{};
    ImVec4 success{};
    ImVec4 warning{};
    ImVec4 danger{};
    ImVec4 dangerHover{};
    ImVec4 dangerActive{};
    ImVec4 info{};
    ImVec4 borderStrong{}; // 输入框悬停
    ImVec4 accentSubtle{}; // 选中页签、悬停行
    ImVec4 fieldBg{};      // 输入框、复选框底色
};

[[nodiscard]] ThemeTokens MakeTokens(ThemeKind kind) noexcept;

// 一套项目级配色与度量。默认值为内置主题；跨项目统一品牌时只改这里。
struct ThemePalettes {
    ThemeTokens dark  = MakeTokens(ThemeKind::Dark);
    ThemeTokens light = MakeTokens(ThemeKind::Light);

    [[nodiscard]] const ThemeTokens& Of(ThemeKind kind) const noexcept {
        return kind == ThemeKind::Light ? light : dark;
    }
};

// baseFontSizePx 用于由控件高度推导内边距，使默认控件高度等于 metrics.heightMdEm。
void ApplyTheme(const ThemeTokens& tokens, float dpiScale, float baseFontSizePx = 16.0f);
[[nodiscard]] const ThemeTokens& ActiveTokens() noexcept;
[[nodiscard]] float              ContrastRatio(ImVec4 a, ImVec4 b) noexcept;
// 把语义色调整到可在当前表面上作为文字使用（对比度 >= 4.5），保留色相。
[[nodiscard]] ImVec4 ReadableForeground(ImVec4 color, const ThemeTokens& tokens) noexcept;

} // namespace imfw
