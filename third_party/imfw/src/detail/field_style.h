#pragma once

#include "imfw/theme.h"

#include <imgui.h>

namespace imfw::detail {

// 为上一个输入类控件补充悬停 / 编辑边框（ImGui 的输入框本身没有悬停反馈）。
inline void DrawFieldOutline(ImVec2 min, float width) {
    const bool active = ImGui::IsItemActive();
    if (!active && !ImGui::IsItemHovered()) {
        return;
    }
    const ThemeTokens& t = ActiveTokens();
    ImGui::GetWindowDrawList()->AddRect(min, ImVec2(min.x + width, min.y + ImGui::GetFrameHeight()),
                                        ImGui::GetColorU32(active ? t.accent : t.borderStrong),
                                        ImGui::GetStyle().FrameRounding, 0, active ? 1.5f : 1.0f);
}

} // namespace imfw::detail
