#include "imfw/ui/select.h"

#include "detail/field_style.h"

#include "imfw/i18n.h"
#include "imfw/theme.h"
#include "imfw/ui/button.h"
#include "imfw/ui/metrics.h"
#include "imfw/ui/scoped.h"

#include <imgui.h>

#include <array>
#include <cfloat>
#include <cstring>

namespace imfw::ui {

namespace {

struct Hit {
    bool   clicked = false;
    bool   hovered = false;
    bool   held    = false;
    ImVec2 box{}; // 指示器左上角
};

const char* LabelEnd(const char* label) noexcept {
    const char* suffix = std::strstr(label, "##");
    return suffix != nullptr ? suffix : label + std::strlen(label);
}

// 指示器 + 文字整体作为点击区域，行高与其他控件一致。
Hit IndicatorItem(const char* label, float indicatorWidth) {
    const char*  end    = LabelEnd(label);
    const float  textW  = end != label ? ImGui::CalcTextSize(label, end).x : 0.0f;
    const float  width  = indicatorWidth + (textW > 0.0f ? ImGui::GetStyle().ItemInnerSpacing.x + textW : 0.0f);
    const float  height = ImGui::GetFrameHeight();
    const ImVec2 pos    = ImGui::GetCursorScreenPos();

    Hit hit;
    hit.clicked = ImGui::InvisibleButton(label, ImVec2(width, height), ImGuiButtonFlags_EnableNav);
    hit.hovered = ImGui::IsItemHovered();
    hit.held    = ImGui::IsItemActive();
    hit.box     = ImVec2(pos.x, pos.y + (height - Em(ActiveTokens().metrics.indicatorEm)) * 0.5f);
    return hit;
}

void DrawIndicatorLabel(const char* label, const Hit& hit, float indicatorWidth) {
    const char* end = LabelEnd(label);
    if (end == label) {
        return;
    }
    const float y = (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y - ImGui::GetTextLineHeight()) * 0.5f;
    ImGui::GetWindowDrawList()->AddText(
        ImVec2(hit.box.x + indicatorWidth + ImGui::GetStyle().ItemInnerSpacing.x, y),
        ImGui::GetColorU32(ImGuiCol_Text), label, end);
}

} // namespace

bool Toggle(const char* label, bool& on) {
    const float height = Em(ActiveTokens().metrics.indicatorEm);
    const float width  = height * 1.8f;
    const Hit   hit    = IndicatorItem(label, width);
    if (hit.clicked) {
        on = !on;
    }

    const ThemeTokens& t      = ActiveTokens();
    const float        radius = height * 0.5f;
    const float        knobX  = on ? hit.box.x + width - radius : hit.box.x + radius;
    const ImVec4&      track =
        on ? (hit.hovered ? t.accentHover : t.accent) : (hit.hovered ? t.accentSubtle : t.fieldBg);
    ImDrawList*  dl = ImGui::GetWindowDrawList();
    const ImVec2 max(hit.box.x + width, hit.box.y + height);
    dl->AddRectFilled(hit.box, max, ImGui::GetColorU32(track), radius);
    if (!on) {
        dl->AddRect(hit.box, max, ImGui::GetColorU32(hit.hovered ? t.accent : t.borderStrong), radius);
    }
    dl->AddCircleFilled(ImVec2(knobX, hit.box.y + radius), radius * 0.7f,
                        ImGui::GetColorU32(on ? t.textOnAccent : t.textMuted));
    DrawIndicatorLabel(label, hit, width);
    return hit.clicked;
}

bool CheckBox(const char* label, bool& checked) {
    const ThemeTokens& t    = ActiveTokens();
    const float        side = Em(t.metrics.indicatorEm);
    const Hit          hit  = IndicatorItem(label, side);
    if (hit.clicked) {
        checked = !checked;
    }

    ImDrawList*  dl = ImGui::GetWindowDrawList();
    const ImVec2 max(hit.box.x + side, hit.box.y + side);
    const float  rounding = ImGui::GetStyle().FrameRounding;
    if (checked) {
        const ImVec4& fill = hit.held ? t.accentActive : (hit.hovered ? t.accentHover : t.accent);
        dl->AddRectFilled(hit.box, max, ImGui::GetColorU32(fill), rounding);
        const std::array<ImVec2, 3> tick = {ImVec2(hit.box.x + side * 0.22f, hit.box.y + side * 0.52f),
                                            ImVec2(hit.box.x + side * 0.42f, hit.box.y + side * 0.72f),
                                            ImVec2(hit.box.x + side * 0.78f, hit.box.y + side * 0.30f)};
        dl->AddPolyline(tick.data(), static_cast<int>(tick.size()), ImGui::GetColorU32(t.textOnAccent), 0,
                        side * 0.12f);
    } else {
        dl->AddRectFilled(hit.box, max, ImGui::GetColorU32(hit.hovered ? t.accentSubtle : t.fieldBg), rounding);
        dl->AddRect(hit.box, max, ImGui::GetColorU32(hit.hovered ? t.accent : t.borderStrong), rounding);
    }
    DrawIndicatorLabel(label, hit, side);
    return hit.clicked;
}

bool RadioGroup(const char* id, int& index, std::span<const char* const> labels) {
    const ScopedId     guard(id);
    const ThemeTokens& t       = ActiveTokens();
    const float        side    = Em(t.metrics.indicatorEm);
    bool               changed = false;
    for (std::size_t i = 0; i < labels.size(); ++i) {
        const int option = static_cast<int>(i);
        if (i > 0) {
            ImGui::SameLine(0.0f, Em(1.0f));
        }
        const ScopedId item(option);
        const Hit      hit = IndicatorItem(labels[i], side);
        if (hit.clicked && index != option) {
            index   = option;
            changed = true;
        }
        const bool   selected = index == option;
        const float  radius   = side * 0.5f;
        const ImVec2 center(hit.box.x + radius, hit.box.y + radius);
        ImDrawList*  dl = ImGui::GetWindowDrawList();
        dl->AddCircleFilled(center, radius, ImGui::GetColorU32(hit.hovered ? t.accentSubtle : t.fieldBg));
        dl->AddCircle(center, radius - 0.5f,
                      ImGui::GetColorU32(selected || hit.hovered ? t.accent : t.borderStrong), 0, 1.5f);
        if (selected) {
            dl->AddCircleFilled(center, radius * 0.5f, ImGui::GetColorU32(ReadableForeground(t.accent, t)));
        }
        DrawIndicatorLabel(labels[i], hit, side);
    }
    return changed;
}

bool SegmentedControl(const char* id, int& index, std::span<const char* const> labels, float segmentWidthEm) {
    const ScopedId     guard(id);
    const ThemeTokens& t     = ActiveTokens();
    const ImGuiStyle&  style = ImGui::GetStyle();
    const auto         width = [&](const char* label) {
        return segmentWidthEm > 0.0f
                           ? Em(segmentWidthEm)
                           : ImGui::CalcTextSize(label, nullptr, true).x + style.FramePadding.x * 2.0f;
    };

    float total = 0.0f;
    for (const char* label : labels) {
        total += width(label);
    }
    const ImVec2 min = ImGui::GetCursorScreenPos();
    const ImVec2 max(min.x + total, min.y + ImGui::GetFrameHeight());
    ImDrawList*  dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(min, max, ImGui::GetColorU32(t.fieldBg), style.FrameRounding);

    bool changed = false;
    {
        const ScopedStyleVar border(ImGuiStyleVar_FrameBorderSize, 0.0f);
        for (std::size_t i = 0; i < labels.size(); ++i) {
            const int option = static_cast<int>(i);
            if (i > 0) {
                ImGui::SameLine(0.0f, 0.0f);
            }
            const ScopedId         item(option);
            const bool             selected = index == option;
            const ScopedStyleColor colors{
                {ImGuiCol_Button, selected ? t.accent : ImVec4(0.0f, 0.0f, 0.0f, 0.0f)},
                {ImGuiCol_ButtonHovered, selected ? t.accentHover : t.accentSubtle},
                {ImGuiCol_ButtonActive, selected ? t.accentActive : t.accentSubtle},
                {ImGuiCol_Text, selected ? t.textOnAccent : t.text},
            };
            if (ImGui::Button(labels[i], ImVec2(width(labels[i]), 0.0f)) && !selected) {
                index   = option;
                changed = true;
            }
        }
    }
    dl->AddRect(min, max, ImGui::GetColorU32(t.border), style.FrameRounding);
    return changed;
}

bool ComboBox(const char* label, int& index, std::span<const std::string> items, const ComboOptions& options) {
    const bool   valid      = index >= 0 && static_cast<std::size_t>(index) < items.size();
    const char*  preview    = valid ? items[static_cast<std::size_t>(index)].c_str()
                                    : (options.preview != nullptr ? options.preview : "");
    const ImVec2 fieldPos   = ImGui::GetCursorScreenPos();
    const float  fieldWidth = ImGui::CalcItemWidth();
    bool         open       = false;
    {
        // 箭头区域与输入框同色，下拉框呈现为一个整体。
        const ThemeTokens&     theme = ActiveTokens();
        const ScopedStyleColor arrow{{ImGuiCol_Button, theme.fieldBg}, {ImGuiCol_ButtonHovered, theme.fieldBg}};
        open = ImGui::BeginCombo(label, preview);
    }
    if (!open) {
        detail::DrawFieldOutline(fieldPos, fieldWidth);
        return false;
    }
    const ScopedStyleVar rowAlign(ImGuiStyleVar_SelectableTextAlign, ImVec2(0.0f, 0.5f));

    // 同一时刻只会有一个下拉框展开，过滤器可共用。
    static ImGuiTextFilter filter;
    if (options.filterable) {
        if (ImGui::IsWindowAppearing()) {
            filter.Clear();
            ImGui::SetKeyboardFocusHere();
        }
        filter.Draw("##filter", -FLT_MIN);
        ImGui::SetItemTooltip("%s", Tr("imfw.search"));
    }

    bool changed = false;
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (options.filterable && !filter.PassFilter(items[i].c_str())) {
            continue;
        }
        const int      option   = static_cast<int>(i);
        const bool     selected = index == option;
        const ScopedId item(option);
        if (ImGui::Selectable(items[i].c_str(), selected, ImGuiSelectableFlags_None,
                              ImVec2(0.0f, Em(ActiveTokens().metrics.heightMdEm))) &&
            !selected) {
            index   = option;
            changed = true;
        }
        if (selected) {
            ImGui::SetItemDefaultFocus();
        }
    }
    ImGui::EndCombo();
    return changed;
}

} // namespace imfw::ui
