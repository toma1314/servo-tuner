#include "imfw/ui/button.h"

#include "detail/dialog.h"

#include "imfw/i18n.h"
#include "imfw/ui/scoped.h"

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <string>

namespace imfw::ui {

namespace {

ImVec4 AdjustBrightness(const ImVec4& c, float delta) noexcept {
    return ImVec4(std::clamp(c.x + delta, 0.0f, 1.0f), std::clamp(c.y + delta, 0.0f, 1.0f),
                  std::clamp(c.z + delta, 0.0f, 1.0f), c.w);
}

// 实心底色上的文字：在 textOnAccent 与深色之间取对比度更高者。
ImVec4 ReadableOn(const ImVec4& bg, const ThemeTokens& t) noexcept {
    const ImVec4 ink(0.055f, 0.070f, 0.095f, 1.0f);
    return ContrastRatio(bg, t.textOnAccent) >= ContrastRatio(bg, ink) ? t.textOnAccent : ink;
}

ImVec4 WithAlpha(const ImVec4& c, float alpha) noexcept {
    return ImVec4(c.x, c.y, c.z, alpha);
}

} // namespace

ButtonColors ResolveButtonColors(ButtonVariant variant, const ThemeTokens& t) noexcept {
    const auto solid = [&t](const ImVec4& bg) {
        return ButtonColors{bg, AdjustBrightness(bg, 0.08f), AdjustBrightness(bg, -0.07f), ReadableOn(bg, t),
                            t.border};
    };
    switch (variant) {
    case ButtonVariant::Primary:
        return {t.accent, t.accentHover, t.accentActive, ReadableOn(t.accent, t), t.border};
    case ButtonVariant::Success:
        return solid(t.success);
    case ButtonVariant::Warning:
        return solid(t.warning);
    case ButtonVariant::Danger:
        return {t.danger, t.dangerHover, t.dangerActive, ReadableOn(t.danger, t), t.border};
    case ButtonVariant::DangerOutline: {
        const ImVec4 fg = ReadableForeground(t.danger, t);
        return {WithAlpha(t.danger, 0.14f), WithAlpha(t.danger, 0.24f), WithAlpha(t.danger, 0.34f), fg, fg};
    }
    case ButtonVariant::Secondary:
        break;
    }
    return {t.bgElevated, WithAlpha(t.accent, 0.22f), WithAlpha(t.accent, 0.34f), t.text, t.border};
}

bool Button(const char* label, ButtonVariant variant, ImVec2 size) {
    const ThemeTokens& t = ActiveTokens();
    ButtonColors       c = ResolveButtonColors(variant, t);
    // 禁用态统一转为中性色，避免实心语义按钮禁用后仍然醒目。
    if ((ImGui::GetItemFlags() & ImGuiItemFlags_Disabled) != 0) {
        c = {t.bgElevated, t.bgElevated, t.bgElevated, t.textMuted, t.border};
    }
    const ScopedStyleColor colors{
        {ImGuiCol_Button, c.base}, {ImGuiCol_ButtonHovered, c.hovered}, {ImGuiCol_ButtonActive, c.active},
        {ImGuiCol_Text, c.text},   {ImGuiCol_Border, c.border},
    };
    const ImGuiStyle& style = ImGui::GetStyle();
    ScopedStyleVar    vars;
    vars.Push(ImGuiStyleVar_FrameBorderSize, variant == ButtonVariant::DangerOutline ? 1.0f : 0.0f)
        .Push(ImGuiStyleVar_FramePadding, ImVec2(Em(1.0f), style.FramePadding.y));
    return ImGui::Button(label, size);
}

bool Button(const char* label, ButtonVariant variant, ControlSize size) {
    const ControlMetrics& m = ActiveTokens().metrics;
    const float           heightEm =
        size == ControlSize::Sm ? m.heightSmEm : (size == ControlSize::Lg ? m.heightLgEm : m.heightMdEm);
    const float textW = ImGui::CalcTextSize(label, nullptr, true).x + ImGui::GetStyle().FramePadding.x * 2.0f;
    return Button(label, variant, ImVec2(std::max(Em(m.buttonMinWidthEm), textW), Em(heightEm)));
}

bool ColoredButton(const char* label, const ImVec4& bgColor, const ImVec4& textColor, ImVec2 size) {
    const ScopedStyleColor colors{
        {ImGuiCol_Button, bgColor},
        {ImGuiCol_ButtonHovered, AdjustBrightness(bgColor, 0.08f)},
        {ImGuiCol_ButtonActive, AdjustBrightness(bgColor, -0.07f)},
        {ImGuiCol_Text, textColor},
    };
    return ImGui::Button(label, size);
}

bool OutlineButton(const char* label, const ImVec4& color, ImVec2 size) {
    const ScopedStyleColor colors{
        {ImGuiCol_Button, ImVec4(color.x, color.y, color.z, 0.14f)},
        {ImGuiCol_ButtonHovered, ImVec4(color.x, color.y, color.z, 0.24f)},
        {ImGuiCol_ButtonActive, ImVec4(color.x, color.y, color.z, 0.34f)},
        {ImGuiCol_Border, color},
        {ImGuiCol_Text, color},
    };
    const ScopedStyleVar border(ImGuiStyleVar_FrameBorderSize, 1.0f);
    return ImGui::Button(label, size);
}

bool DangerButton(const char* label, const char* confirmMessage) {
    const ScopedId idGuard(label);
    bool           confirmed = false;

    if (Button(label, ButtonVariant::Danger)) {
        ImGui::OpenPopup("###confirm");
    }

    const std::string title = std::string(Tr("imfw.confirm.title")) + "###confirm";
    if (detail::BeginDialog(title.c_str())) {
        ImGui::TextWrapped("%s", confirmMessage != nullptr ? confirmMessage : Tr("imfw.confirm.default"));
        const ImVec2 size(Em(6.0f), 0.0f);
        detail::DialogActions(size.x * 2.0f + ImGui::GetStyle().ItemSpacing.x);

        if (Button(Tr("imfw.ok"), ButtonVariant::Danger, size)) {
            confirmed = true;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (Button(Tr("imfw.cancel"), ButtonVariant::Secondary, size) || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    return confirmed;
}

} // namespace imfw::ui
