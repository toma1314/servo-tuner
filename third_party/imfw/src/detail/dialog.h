#pragma once

#include "imfw/theme.h"
#include "imfw/ui/metrics.h"
#include "imfw/ui/scoped.h"

#include <imgui.h>

#include <algorithm>

namespace imfw::detail {

inline constexpr float kDialogMinWidthEm = 22.0f;

// 模态框统一留白与最小宽度。返回 true 时调用方需 EndPopup。
[[nodiscard]] inline bool BeginDialog(const char* title) {
    const ThemeTokens&       t = ActiveTokens();
    const ui::ScopedStyleVar padding(ImGuiStyleVar_WindowPadding, ImVec2(t.spacingXl, t.spacingLg));
    ImGui::SetNextWindowSizeConstraints(ImVec2(ui::Em(kDialogMinWidthEm), 0.0f),
                                        ImVec2(ui::Em(kDialogMinWidthEm * 2.0f), ui::Em(40.0f)));
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    return ImGui::BeginPopupModal(title, nullptr, // vibo-ignore: caller ends popup
                                  ImGuiWindowFlags_AlwaysAutoResize);
}

// 正文与按钮之间的间隔，并把后续总宽 totalWidth 的按钮组靠右对齐。
inline void DialogActions(float totalWidth) {
    ImGui::Dummy(ImVec2(0.0f, ActiveTokens().spacingMd));
    const float offset = ImGui::GetContentRegionAvail().x - totalWidth;
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, offset));
}

} // namespace imfw::detail
