#include "imfw/ui/layout.h"

#include "detail/status_color.h"
#include "imfw/theme.h"
#include "imfw/ui/metrics.h"
#include "imfw/ui/text.h"

#include <imgui.h>

#include <algorithm>
#include <cfloat>

namespace imfw::ui {

PropertyGrid::PropertyGrid(const char* id, float labelWidthEm) {
    const ImGuiTableFlags flags = ImGuiTableFlags_SizingFixedFit;
    began_                      = ImGui::BeginTable(id, 2, flags); // vibo-ignore: RAII scope guard ctor
    if (began_) {
        ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthFixed,
                                Em(labelWidthEm > 0.0f ? labelWidthEm : ActiveTokens().metrics.labelWidthEm));
        ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthStretch);
    }
}

PropertyGrid::~PropertyGrid() noexcept {
    if (began_) {
        ImGui::EndTable(); // vibo-ignore: RAII scope guard dtor
    }
}

void PropertyGrid::Row(const char* label, const char* help) {
    if (!began_) {
        return;
    }
    ImGui::TableNextRow();
    ImGui::TableSetColumnIndex(0);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label != nullptr ? label : "");
    if (help != nullptr && help[0] != '\0') {
        ImGui::SetItemTooltip("%s", help);
    }
    ImGui::TableSetColumnIndex(1);
    ImGui::SetNextItemWidth(
        std::min(ImGui::GetContentRegionAvail().x, Em(ActiveTokens().metrics.fieldMaxWidthEm)));
}

Card::Card(const char* id, ImVec2 size, bool autoResizeY) {
    const ThemeTokens& t = ActiveTokens();
    colorGuard_.Push(ImGuiCol_ChildBg, t.bgSurface).Push(ImGuiCol_Border, t.border);
    varGuard_.Push(ImGuiStyleVar_ChildRounding, t.rounding)
        .Push(ImGuiStyleVar_ChildBorderSize, 1.0f)
        .Push(ImGuiStyleVar_WindowPadding, ImVec2(Em(t.metrics.cardPadXEm), Em(t.metrics.cardPadYEm)));
    const ImGuiChildFlags childFlags = ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding |
                                       (autoResizeY ? ImGuiChildFlags_AutoResizeY : 0);
    const ImGuiWindowFlags winFlags = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
    open_ = ImGui::BeginChild(id, size, childFlags, winFlags); // vibo-ignore: RAII scope guard ctor
}

Card::~Card() noexcept {
    ImGui::EndChild(); // vibo-ignore: RAII scope guard dtor
}

void KpiCard(const char* id, const char* label, const char* value, const char* subtext, Status subtextStatus,
             float heightEm) {
    const ThemeTokens& t = ActiveTokens();
    // heightEm 是最小高度：内容更高时卡片随内容增长，避免数值被裁切。
    if (heightEm > 0.0f) {
        ImGui::SetNextWindowSizeConstraints(ImVec2(0.0f, Em(heightEm)), ImVec2(FLT_MAX, FLT_MAX));
    }
    Card card(id, ImVec2(0.0f, 0.0f), true);
    if (!card) {
        return;
    }

    {
        const ScopedStyleColor muted(ImGuiCol_Text, t.textMuted);
        ImGui::TextUnformatted(label != nullptr ? label : "");
    }
    ImGui::Spacing();
    {
        const ScopedText bigFont(TextRole::Display);
        ImGui::TextUnformatted(value != nullptr ? value : "");
    }
    if (subtext != nullptr && subtext[0] != '\0') {
        const ImVec4 subColor =
            subtextStatus == Status::Offline ? t.textMuted : detail::StatusColor(subtextStatus);
        const ScopedStyleColor sc(ImGuiCol_Text, ReadableForeground(subColor, t));
        ImGui::TextUnformatted(subtext);
    }
}

Section::Section(const char* title, const SectionOptions& options) {
    const ThemeTokens& t = ActiveTokens();
    const ScopedText   heading(TextRole::Subtitle);
    if (options.collapsible) {
        // 分组标题不铺底色，仅悬停时提示可点击。
        const ScopedStyleColor colors{{ImGuiCol_Header, ImVec4(0.0f, 0.0f, 0.0f, 0.0f)},
                                      {ImGuiCol_HeaderHovered, t.accentSubtle},
                                      {ImGuiCol_HeaderActive, t.accentSubtle}};
        const ScopedStyleVar   flat(ImGuiStyleVar_FrameBorderSize, 0.0f);
        const ScopedStyleVar   compact(ImGuiStyleVar_FramePadding,
                                       ImVec2(t.spacingSm, ImGui::GetStyle().FramePadding.y - 1.0f));
        open_ = ImGui::CollapsingHeader(title, options.defaultOpen ? ImGuiTreeNodeFlags_DefaultOpen : 0);
    } else {
        ImGui::TextUnformatted(title);
    }
    ImGui::Separator();
}

Section::~Section() noexcept {
    ImGui::Spacing();
}

Toolbar::Toolbar(const char* id) {
    ImGui::PushID(id);   // vibo-ignore: RAII scope guard ctor
    ImGui::BeginGroup(); // vibo-ignore: RAII scope guard ctor
}

Toolbar::~Toolbar() noexcept {
    ImGui::EndGroup(); // vibo-ignore: RAII scope guard dtor
    ImGui::PopID();    // vibo-ignore: RAII scope guard dtor
    ImGui::Spacing();
}

void Toolbar::AlignRight(float widthEm) {
    ImGui::SameLine();
    const float target = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - Em(widthEm);
    if (target > ImGui::GetCursorPosX()) {
        ImGui::SetCursorPosX(target);
    }
}

TabItem::TabItem(const char* label) : open_(ImGui::BeginTabItem(label)) { // vibo-ignore: RAII scope guard ctor
    if (open_) {
        const ImVec2 min = ImGui::GetItemRectMin();
        const ImVec2 max = ImGui::GetItemRectMax();
        ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(min.x, max.y - 2.0f), max,
                                                  ImGui::GetColorU32(ActiveTokens().accent));
    }
}

TabItem::~TabItem() noexcept {
    if (open_) {
        ImGui::EndTabItem(); // vibo-ignore: RAII scope guard dtor
    }
}

Tabs::Tabs(const char* id) : open_(ImGui::BeginTabBar(id)) { // vibo-ignore: RAII scope guard ctor
}

Tabs::~Tabs() noexcept {
    if (open_) {
        ImGui::EndTabBar(); // vibo-ignore: RAII scope guard dtor
    }
}

} // namespace imfw::ui
