#include "detail/shell.h"

#include "imfw/i18n.h"
#include "imfw/panel_manager.h"
#include "imfw/theme.h"
#include "imfw/ui/scoped.h"
#include "imfw/ui/widgets.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <string>

namespace imfw::detail {

namespace {

// 菜单用 ###稳定 ID，切换语言时展开状态不丢失。
std::string Label(const char* key) {
    return std::string(Tr(key)) + "###" + key;
}

} // namespace

void Shell::Draw() {
    DrawMainMenuBar();
    DrawWorkspace();
}

void Shell::DrawMainMenuBar() {
    if (!config_.showMainMenuBar) {
        return;
    }
    if (ImGui::BeginMainMenuBar()) {
        if (ImGui::BeginMenu(Label("imfw.menu.file").c_str())) {
            if (ImGui::MenuItem(Label("imfw.menu.exit").c_str(), "Alt+F4")) {
                delegate_.RequestClose();
            }
            ImGui::EndMenu();
        }

        delegate_.OnMenuBar();

        if (ImGui::BeginMenu(Label("imfw.menu.view").c_str())) {
            panels_.DrawViewMenuItems();
            ImGui::Separator();
            if (ImGui::BeginMenu(Label("imfw.menu.theme").c_str())) {
                if (ImGui::MenuItem(Label("imfw.menu.theme_dark").c_str(), nullptr,
                                    delegate_.CurrentTheme() == ThemeKind::Dark)) {
                    delegate_.SetTheme(ThemeKind::Dark);
                }
                if (ImGui::MenuItem(Label("imfw.menu.theme_light").c_str(), nullptr,
                                    delegate_.CurrentTheme() == ThemeKind::Light)) {
                    delegate_.SetTheme(ThemeKind::Light);
                }
                ImGui::EndMenu();
            }
            const Localization& l10n      = ActiveLocalization();
            const auto          languages = l10n.Languages();
            if (languages.size() > 1 && ImGui::BeginMenu(Label("imfw.menu.language").c_str())) {
                for (const LanguageInfo& language : languages) {
                    if (ImGui::MenuItem(language.displayName.c_str(), nullptr,
                                        l10n.Language() == language.code)) {
                        delegate_.SetLanguage(language.code);
                    }
                }
                ImGui::EndMenu();
            }
#if defined(IMGUI_HAS_DOCK)
            if (config_.enableDocking) {
                if (ImGui::MenuItem(Label("imfw.menu.reset_layout").c_str())) {
                    resetLayoutPending_ = true;
                }
            }
#endif
            ImGui::EndMenu();
        }
        ImGui::EndMainMenuBar();
    }
}

void Shell::BuildDockSpaceInRegion(ImVec2 dockSize) {
#if defined(IMGUI_HAS_DOCK)
    if (!config_.enableDocking) {
        ImGui::Dummy(dockSize);
        return;
    }

    const ImGuiID dockId = ImHashStr("imfw.MainDockSpace");

    if (ImGui::DockBuilderGetNode(dockId) == nullptr || resetLayoutPending_) {
        resetLayoutPending_ = false;
        ImGui::DockBuilderRemoveNode(dockId);
        ImGui::DockBuilderAddNode(dockId, ImGuiDockNodeFlags_DockSpace);
        ImGui::DockBuilderSetNodeSize(dockId, dockSize);

        bool hasLeft   = false;
        bool hasRight  = false;
        bool hasBottom = false;
        for (const auto& panel : panels_.All()) {
            switch (panel->Slot()) {
            case DockSlot::Left:
                hasLeft = true;
                break;
            case DockSlot::Right:
                hasRight = true;
                break;
            case DockSlot::Bottom:
                hasBottom = true;
                break;
            default:
                break;
            }
        }

        ImGuiID centerNode = dockId;
        ImGuiID leftNode   = 0;
        ImGuiID rightNode  = 0;
        ImGuiID bottomNode = 0;

        if (hasLeft) {
            leftNode = ImGui::DockBuilderSplitNode(centerNode, ImGuiDir_Left, 0.20f, nullptr, &centerNode);
        }
        if (hasRight) {
            rightNode = ImGui::DockBuilderSplitNode(centerNode, ImGuiDir_Right, 0.25f, nullptr, &centerNode);
        }
        if (hasBottom) {
            bottomNode = ImGui::DockBuilderSplitNode(centerNode, ImGuiDir_Down, 0.28f, nullptr, &centerNode);
        }

        for (const auto& panel : panels_.All()) {
            ImGuiID target = 0;
            switch (panel->Slot()) {
            case DockSlot::Left:
                target = leftNode;
                break;
            case DockSlot::Right:
                target = rightNode;
                break;
            case DockSlot::Bottom:
                target = bottomNode;
                break;
            case DockSlot::Center:
                target = centerNode;
                break;
            case DockSlot::Floating:
                target = 0;
                break;
            }
            if (target != 0) {
                ImGui::DockBuilderDockWindow(panel->WindowName().c_str(), target);
            }
        }

        ImGui::DockBuilderFinish(dockId);
    }

    ImGui::DockSpace(dockId, dockSize, ImGuiDockNodeFlags_None);
#else
    ImGui::Dummy(dockSize);
#endif
}

void Shell::DrawWorkspace() {
    const bool hasHeader = config_.headerBarHeightEm > 0.0f;
    const bool hasStatus = config_.statusBarHeightEm > 0.0f;
    if (!config_.enableDocking && !hasHeader && !hasStatus) {
        return;
    }

    ImGuiViewport*     viewport   = ImGui::GetMainViewport();
    const ThemeTokens& t          = ActiveTokens();
    const float        headerH    = hasHeader ? std::floor(ui::Em(config_.headerBarHeightEm)) : 0.0f;
    const float        statusH    = hasStatus ? std::floor(ui::Em(config_.statusBarHeightEm)) : 0.0f;
    const float        middleH    = std::max(1.0f, viewport->WorkSize.y - headerH - statusH);
    const ImVec2       savedPad   = ImGui::GetStyle().WindowPadding;
    const ImVec2       savedSpace = ImGui::GetStyle().ItemSpacing;

    ImGui::SetNextWindowPos(viewport->WorkPos);
    ImGui::SetNextWindowSize(viewport->WorkSize);
#if defined(IMGUI_HAS_DOCK)
    ImGui::SetNextWindowViewport(viewport->ID);
#endif
    constexpr ImGuiWindowFlags shellFlags =
        ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse |
        ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBringToFrontOnFocus |
        ImGuiWindowFlags_NoNavFocus | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse |
        ImGuiWindowFlags_NoSavedSettings;

    ui::ScopedStyleVar shellVars;
    shellVars.Push(ImGuiStyleVar_WindowRounding, 0.0f)
        .Push(ImGuiStyleVar_WindowBorderSize, 0.0f)
        .Push(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f))
        .Push(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
    const ui::ScopedStyleColor shellBg(ImGuiCol_WindowBg, t.bgBase);

    const bool shellOpen = ImGui::Begin("##imfw_shell_host", nullptr, shellFlags);
    if (shellOpen) {
        ImDrawList*  dl        = ImGui::GetWindowDrawList();
        const ImU32  borderCol = ImGui::ColorConvertFloat4ToU32(t.border);
        const ImVec2 winPos    = ImGui::GetWindowPos();

        if (hasHeader) {
            ImGui::SetCursorPos(ImVec2(0.0f, 0.0f));
            const ui::ScopedStyleColor hdrBg(ImGuiCol_ChildBg, t.bgSurface);
            ui::ScopedStyleVar         hdrVars;
            hdrVars.Push(ImGuiStyleVar_WindowPadding, ImVec2(ui::Em(0.95f), ui::Em(0.45f)))
                .Push(ImGuiStyleVar_ItemSpacing, savedSpace);
            if (ImGui::BeginChild("##imfw_header_bar", ImVec2(viewport->WorkSize.x, headerH),
                                  ImGuiChildFlags_AlwaysUseWindowPadding,
                                  ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
                delegate_.OnHeaderBar();
            }
            ImGui::EndChild();
            dl->AddLine(ImVec2(winPos.x, winPos.y + headerH - 1.0f),
                        ImVec2(winPos.x + viewport->WorkSize.x, winPos.y + headerH - 1.0f), borderCol, 1.0f);
        }

        {
            ImGui::SetCursorPos(ImVec2(0.0f, headerH));
            ui::ScopedStyleVar dockVars;
            dockVars.Push(ImGuiStyleVar_WindowPadding, savedPad).Push(ImGuiStyleVar_ItemSpacing, savedSpace);
            BuildDockSpaceInRegion(ImVec2(viewport->WorkSize.x, middleH));
        }

        if (hasStatus) {
            const float statusY = headerH + middleH;
            ImGui::SetCursorPos(ImVec2(0.0f, statusY));
            const ui::ScopedStyleColor stBg(ImGuiCol_ChildBg, t.bgSurface);
            ui::ScopedStyleVar         stVars;
            stVars.Push(ImGuiStyleVar_WindowPadding, ImVec2(ui::Em(0.95f), 0.0f))
                .Push(ImGuiStyleVar_ItemSpacing, savedSpace);
            if (ImGui::BeginChild("##imfw_status_bar", ImVec2(viewport->WorkSize.x, statusH),
                                  ImGuiChildFlags_AlwaysUseWindowPadding,
                                  ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
                delegate_.OnStatusBar();
            }
            ImGui::EndChild();
            dl->AddLine(ImVec2(winPos.x, winPos.y + statusY),
                        ImVec2(winPos.x + viewport->WorkSize.x, winPos.y + statusY), borderCol, 1.0f);
        }
    }
    ImGui::End();
}

} // namespace imfw::detail
