#include "imfw/ui/feedback.h"

#include "detail/status_color.h"
#include "imfw/theme.h"
#include "imfw/ui/metrics.h"
#include "imfw/ui/scoped.h"

#include <imgui.h>

#include <algorithm>

namespace imfw::detail {

ImVec4 StatusColor(ui::Status status) noexcept {
    const ThemeTokens& t = ActiveTokens();
    switch (status) {
    case ui::Status::Ok:
        return t.success;
    case ui::Status::Warning:
        return t.warning;
    case ui::Status::Alarm:
        return t.danger;
    case ui::Status::Info:
        return t.info;
    case ui::Status::Offline:
        return t.textMuted;
    }
    return t.textMuted;
}

} // namespace imfw::detail

namespace imfw::ui {

namespace {

void DrawStatusGlyph(ImDrawList* dl, Status status, ImVec2 center, float radius, ImU32 col) {
    switch (status) {
    case Status::Ok:
        dl->AddCircleFilled(center, radius, col);
        break;
    case Status::Warning:
        dl->AddTriangleFilled(ImVec2(center.x, center.y - radius), ImVec2(center.x + radius, center.y + radius),
                              ImVec2(center.x - radius, center.y + radius), col);
        break;
    case Status::Alarm:
        dl->AddRectFilled(ImVec2(center.x - radius, center.y - radius),
                          ImVec2(center.x + radius, center.y + radius), col, 1.0f);
        break;
    case Status::Info:
        dl->AddQuadFilled(ImVec2(center.x, center.y - radius), ImVec2(center.x + radius, center.y),
                          ImVec2(center.x, center.y + radius), ImVec2(center.x - radius, center.y), col);
        break;
    case Status::Offline:
        dl->AddCircle(center, radius, col, 0, 1.5f);
        break;
    }
}

} // namespace

void StatusBadge(Status status, const char* text) {
    const ImU32  col    = ImGui::ColorConvertFloat4ToU32(detail::StatusColor(status));
    const float  radius = Em(0.25f);
    const float  lineH  = ImGui::GetFrameHeight();
    const ImVec2 pos    = ImGui::GetCursorScreenPos();
    const ImVec2 center(pos.x + radius, pos.y + lineH * 0.5f);
    DrawStatusGlyph(ImGui::GetWindowDrawList(), status, center, radius, col);

    ImGui::Dummy(ImVec2(radius * 2.0f + Em(0.35f), lineH));
    ImGui::SameLine(0.0f, 0.0f);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(text != nullptr ? text : "");
}

void StatusPill(Status status, const char* text) {
    const char*  label   = text != nullptr ? text : "";
    const ImVec4 color   = detail::StatusColor(status);
    const ImVec4 fg      = ReadableForeground(color, ActiveTokens());
    const ImVec4 bg      = ImVec4(color.x, color.y, color.z, 0.16f);
    const float  radius  = Em(0.25f);
    const ImVec2 txtSize = ImGui::CalcTextSize(label);
    const float  padX    = Em(0.70f);
    const float  gap     = Em(0.42f);
    const float  pillH   = Em(1.5f);
    const float  pillW   = padX * 2.0f + radius * 2.0f + gap + txtSize.x;

    // 胶囊 24px 高，在标准控件行内垂直居中。
    const float  rowH = std::max(pillH, ImGui::GetFrameHeight());
    const ImVec2 row  = ImGui::GetCursorScreenPos();
    const ImVec2 pos(row.x, row.y + (rowH - pillH) * 0.5f);
    const ImVec2 maxPos(pos.x + pillW, pos.y + pillH);
    ImDrawList*  dl = ImGui::GetWindowDrawList();

    dl->AddRectFilled(pos, maxPos, ImGui::ColorConvertFloat4ToU32(bg), pillH * 0.5f);
    dl->AddRect(pos, maxPos, ImGui::ColorConvertFloat4ToU32(color), pillH * 0.5f, 0, 1.0f);

    const ImVec2 center(pos.x + padX + radius, pos.y + pillH * 0.5f);
    DrawStatusGlyph(dl, status, center, radius, ImGui::ColorConvertFloat4ToU32(color));

    dl->AddText(ImVec2(pos.x + padX + radius * 2.0f + gap, pos.y + (pillH - txtSize.y) * 0.5f),
                ImGui::ColorConvertFloat4ToU32(fg), label);

    ImGui::Dummy(ImVec2(pillW, rowH));
}

void TextMuted(const char* text) {
    const ScopedStyleColor muted(ImGuiCol_Text, ActiveTokens().textMuted);
    ImGui::TextUnformatted(text != nullptr ? text : "");
}

} // namespace imfw::ui
