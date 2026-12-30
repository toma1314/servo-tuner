#include "imfw/theme.h"

#include <algorithm>
#include <cmath>

namespace imfw {

namespace {

ThemeTokens g_activeTokens = MakeTokens(ThemeKind::Dark);

float SrgbChannelToLinear(float c) noexcept {
    c = std::clamp(c, 0.0f, 1.0f);
    if (c <= 0.04045f) {
        return c / 12.92f;
    }
    return std::pow((c + 0.055f) / 1.055f, 2.4f);
}

float RelativeLuminance(ImVec4 color) noexcept {
    return 0.2126f * SrgbChannelToLinear(color.x) + 0.7152f * SrgbChannelToLinear(color.y) +
           0.0722f * SrgbChannelToLinear(color.z);
}

ImVec4 Mix(const ImVec4& a, const ImVec4& b, float amount) noexcept {
    return ImVec4(a.x + (b.x - a.x) * amount, a.y + (b.y - a.y) * amount, a.z + (b.z - a.z) * amount, a.w);
}

} // namespace

ThemeTokens MakeTokens(ThemeKind kind) noexcept {
    ThemeTokens t{};
    if (kind == ThemeKind::Light) {
        t.bgBase       = ImVec4(0.941f, 0.949f, 0.961f, 1.0f); // #F0F2F5
        t.bgSurface    = ImVec4(1.000f, 1.000f, 1.000f, 1.0f); // #FFFFFF
        t.bgElevated   = ImVec4(0.910f, 0.925f, 0.945f, 1.0f); // #E8ECF1
        t.border       = ImVec4(0.760f, 0.790f, 0.835f, 1.0f);
        t.text         = ImVec4(0.090f, 0.110f, 0.145f, 1.0f);
        t.textMuted    = ImVec4(0.320f, 0.365f, 0.435f, 1.0f);
        t.textOnAccent = ImVec4(1.000f, 1.000f, 1.000f, 1.0f);
        t.accent       = ImVec4(0.055f, 0.360f, 0.720f, 1.0f);
        t.accentHover  = ImVec4(0.075f, 0.430f, 0.840f, 1.0f);
        t.accentActive = ImVec4(0.040f, 0.290f, 0.600f, 1.0f);
        t.success      = ImVec4(0.095f, 0.525f, 0.275f, 1.0f);
        t.warning      = ImVec4(0.730f, 0.430f, 0.020f, 1.0f);
        t.danger       = ImVec4(0.720f, 0.140f, 0.160f, 1.0f);
        t.dangerHover  = ImVec4(0.820f, 0.170f, 0.190f, 1.0f);
        t.dangerActive = ImVec4(0.600f, 0.105f, 0.125f, 1.0f);
        t.info         = ImVec4(0.060f, 0.435f, 0.720f, 1.0f);
    } else {
        t.bgBase       = ImVec4(0.055f, 0.070f, 0.095f, 1.0f);
        t.bgSurface    = ImVec4(0.082f, 0.102f, 0.137f, 1.0f);
        t.bgElevated   = ImVec4(0.118f, 0.145f, 0.192f, 1.0f);
        t.border       = ImVec4(0.220f, 0.260f, 0.325f, 0.90f);
        t.text         = ImVec4(0.925f, 0.950f, 0.985f, 1.0f);
        t.textMuted    = ImVec4(0.655f, 0.710f, 0.790f, 1.0f);
        t.textOnAccent = ImVec4(1.000f, 1.000f, 1.000f, 1.0f);
        t.accent       = ImVec4(0.055f, 0.340f, 0.650f, 1.0f);
        t.accentHover  = ImVec4(0.075f, 0.415f, 0.770f, 1.0f);
        t.accentActive = ImVec4(0.040f, 0.275f, 0.545f, 1.0f);
        t.success      = ImVec4(0.250f, 0.805f, 0.545f, 1.0f);
        t.warning      = ImVec4(1.000f, 0.700f, 0.240f, 1.0f);
        t.danger       = ImVec4(0.660f, 0.130f, 0.160f, 1.0f);
        t.dangerHover  = ImVec4(0.760f, 0.160f, 0.190f, 1.0f);
        t.dangerActive = ImVec4(0.550f, 0.100f, 0.130f, 1.0f);
        t.info         = ImVec4(0.320f, 0.690f, 1.000f, 1.0f);
    }
    t.borderStrong = Mix(t.border, t.text, 0.35f);
    t.accentSubtle = Mix(t.bgSurface, t.accent, 0.24f);
    t.fieldBg      = kind == ThemeKind::Light ? t.bgSurface : t.bgElevated;
    return t;
}

float ContrastRatio(ImVec4 a, ImVec4 b) noexcept {
    const float la     = RelativeLuminance(a);
    const float lb     = RelativeLuminance(b);
    const float bright = std::max(la, lb);
    const float dark   = std::min(la, lb);
    return (bright + 0.05f) / (dark + 0.05f);
}

ImVec4 ReadableForeground(ImVec4 color, const ThemeTokens& t) noexcept {
    // 语义色常带自身的浅色底衬，以抬升表面为基准最保守。
    ImVec4 result = color;
    for (int step = 1; step <= 10 && ContrastRatio(result, t.bgElevated) < 4.5f; ++step) {
        result = Mix(color, t.text, 0.1f * static_cast<float>(step));
    }
    return result;
}

void ApplyTheme(const ThemeTokens& t, float dpiScale, float baseFontSizePx) {
    const float scale = std::clamp(dpiScale, 0.75f, 4.0f);
    g_activeTokens    = t;

    ImGuiStyle& style = ImGui::GetStyle();
    style             = ImGuiStyle{};

    const float fontPx = baseFontSizePx > 4.0f ? baseFontSizePx : 16.0f;
    const float padY   = std::max(2.0f, std::floor((t.metrics.heightMdEm - 1.0f) * fontPx * 0.5f));

    style.WindowPadding       = ImVec2(t.spacingMd, t.spacingMd);
    style.FramePadding        = ImVec2(t.spacingMd, padY);
    style.CellPadding         = ImVec2(t.spacingSm, t.spacingXs);
    style.ItemSpacing         = ImVec2(t.spacingSm, t.spacingSm);
    style.ItemInnerSpacing    = ImVec2(t.spacingSm, t.spacingXs);
    style.IndentSpacing       = t.spacingXl;
    style.DisabledAlpha       = 0.55f;
    style.ScrollbarSize       = 14.0f;
    style.GrabMinSize         = 11.0f;
    style.WindowRounding      = t.frameRounding;
    style.ChildRounding       = t.rounding;
    style.FrameRounding       = t.frameRounding;
    style.PopupRounding       = t.rounding;
    style.ScrollbarRounding   = t.rounding;
    style.GrabRounding        = t.frameRounding;
    style.TabRounding         = t.frameRounding;
    style.WindowBorderSize    = t.borderSize;
    style.ChildBorderSize     = t.borderSize;
    style.PopupBorderSize     = t.borderSize;
    style.FrameBorderSize     = t.borderSize;
    style.TabBorderSize       = 0.0f;
    style.ButtonTextAlign     = ImVec2(0.5f, 0.5f);
    style.SelectableTextAlign = ImVec2(0.0f, 0.5f);

    ImVec4* c                        = style.Colors;
    c[ImGuiCol_Text]                 = t.text;
    c[ImGuiCol_TextDisabled]         = t.textMuted;
    c[ImGuiCol_WindowBg]             = t.bgSurface;
    c[ImGuiCol_ChildBg]              = t.bgBase;
    c[ImGuiCol_PopupBg]              = t.bgElevated;
    c[ImGuiCol_Border]               = t.border;
    c[ImGuiCol_BorderShadow]         = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
    c[ImGuiCol_FrameBg]              = t.fieldBg;
    c[ImGuiCol_FrameBgHovered]       = Mix(t.fieldBg, t.accent, 0.10f);
    c[ImGuiCol_FrameBgActive]        = Mix(t.fieldBg, t.accent, 0.18f);
    c[ImGuiCol_TitleBg]              = t.bgBase;
    c[ImGuiCol_TitleBgActive]        = t.bgElevated;
    c[ImGuiCol_TitleBgCollapsed]     = t.bgBase;
    c[ImGuiCol_MenuBarBg]            = t.bgElevated;
    c[ImGuiCol_ScrollbarBg]          = t.bgBase;
    c[ImGuiCol_ScrollbarGrab]        = t.border;
    c[ImGuiCol_ScrollbarGrabHovered] = t.textMuted;
    c[ImGuiCol_ScrollbarGrabActive]  = t.accentActive;
    c[ImGuiCol_CheckMark]            = ReadableForeground(t.accent, t);
    c[ImGuiCol_CheckboxSelectedBg]   = t.fieldBg;
    c[ImGuiCol_InputTextCursor]      = t.text;
    c[ImGuiCol_TextLink]             = t.info;
    c[ImGuiCol_SliderGrab]           = t.accent;
    c[ImGuiCol_SliderGrabActive]     = t.accentHover;
    // 普通次级按钮使用中性抬升表面 + 深/浅适配文字（保证 Light/Dark 双主题高对比度）；
    // 主操作按钮请显式使用 ui::ColoredButton(..., t.accent, t.textOnAccent)。
    c[ImGuiCol_Button]              = t.bgElevated;
    c[ImGuiCol_ButtonHovered]       = ImVec4(t.accent.x, t.accent.y, t.accent.z, 0.22f);
    c[ImGuiCol_ButtonActive]        = ImVec4(t.accent.x, t.accent.y, t.accent.z, 0.34f);
    c[ImGuiCol_Header]              = t.accentSubtle;
    c[ImGuiCol_HeaderHovered]       = Mix(t.bgSurface, t.accent, 0.30f);
    c[ImGuiCol_HeaderActive]        = Mix(t.bgSurface, t.accent, 0.36f);
    c[ImGuiCol_Separator]           = t.border;
    c[ImGuiCol_SeparatorHovered]    = t.accentHover;
    c[ImGuiCol_SeparatorActive]     = t.accent;
    c[ImGuiCol_ResizeGrip]          = ImVec4(t.accent.x, t.accent.y, t.accent.z, 0.22f);
    c[ImGuiCol_ResizeGripHovered]   = ImVec4(t.accent.x, t.accent.y, t.accent.z, 0.55f);
    c[ImGuiCol_ResizeGripActive]    = t.accent;
    c[ImGuiCol_Tab]                 = t.bgBase;
    c[ImGuiCol_TabHovered]          = t.accentSubtle;
    c[ImGuiCol_TabSelected]         = t.bgElevated;
    c[ImGuiCol_TabSelectedOverline] = t.accentHover;
    c[ImGuiCol_TabDimmed]           = t.bgBase;
    c[ImGuiCol_TabDimmedSelected]   = t.bgElevated;
#if defined(IMGUI_HAS_DOCK)
    c[ImGuiCol_DockingPreview] = ImVec4(t.accent.x, t.accent.y, t.accent.z, 0.55f);
    c[ImGuiCol_DockingEmptyBg] = t.bgBase;
#endif
    c[ImGuiCol_TableHeaderBg]     = t.bgElevated;
    c[ImGuiCol_TableBorderStrong] = t.border;
    c[ImGuiCol_TableBorderLight]  = ImVec4(t.border.x, t.border.y, t.border.z, 0.5f);
    c[ImGuiCol_TableRowBg]        = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
    c[ImGuiCol_TableRowBgAlt]     = ImVec4(t.bgElevated.x, t.bgElevated.y, t.bgElevated.z, 0.30f);
    c[ImGuiCol_TextSelectedBg]    = ImVec4(t.accent.x, t.accent.y, t.accent.z, 0.32f);
    c[ImGuiCol_NavCursor]         = t.accentHover;
    c[ImGuiCol_ModalWindowDimBg]  = ImVec4(0.0f, 0.0f, 0.0f, 0.50f);

    style.ScaleAllSizes(scale);
    style.FontScaleDpi = scale;
}

const ThemeTokens& ActiveTokens() noexcept {
    return g_activeTokens;
}

} // namespace imfw
