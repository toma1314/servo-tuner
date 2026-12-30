#pragma once

#include "imfw/theme.h"
#include "imfw/ui/metrics.h"

#include <imgui.h>

#include <cstdint>

namespace imfw::ui {

// 语义按钮变体：业务代码只表达意图，颜色由当前主题决定。
enum class ButtonVariant : std::uint8_t {
    Secondary,
    Primary,
    Success,
    Warning,
    Danger,
    DangerOutline,
};

struct ButtonColors {
    ImVec4 base;
    ImVec4 hovered;
    ImVec4 active;
    ImVec4 text;
    ImVec4 border;
};

[[nodiscard]] ButtonColors ResolveButtonColors(ButtonVariant variant, const ThemeTokens& tokens) noexcept;

// 项目内按钮的首选入口。
[[nodiscard]] bool Button(const char* label, ButtonVariant variant = ButtonVariant::Secondary,
                          ImVec2 size = ImVec2(0.0f, 0.0f));
// 按主题度量给定高度与最小宽度。
[[nodiscard]] bool Button(const char* label, ButtonVariant variant, ControlSize size);

// 逃生口：自定义底色实心按钮（自动派生 hover/active 亮度微调）。
[[nodiscard]] bool ColoredButton(const char* label, const ImVec4& bgColor, const ImVec4& textColor,
                                 ImVec2 size = ImVec2(0.0f, 0.0f));

// 柔和透明底色 + 描边语义按钮。
[[nodiscard]] bool OutlineButton(const char* label, const ImVec4& color, ImVec2 size = ImVec2(0.0f, 0.0f));

// 带二次确认模态框的危险操作按钮；仅在用户点击确认当帧返回 true。
[[nodiscard]] bool DangerButton(const char* label, const char* confirmMessage);

} // namespace imfw::ui
