#include "imfw/page.h"

#include "detail/dialog.h"
#include "imfw/ui/text.h"

#include "detail/id_validation.h"
#include "imfw/i18n.h"
#include "imfw/theme.h"
#include "imfw/ui/scoped.h"
#include "imfw/ui/widgets.h"

#include <imgui_internal.h>

#include <algorithm>
#include <utility>

namespace imfw {

Page::Page(std::string id, std::string title, std::string group)
    : id_(std::move(id)), title_(std::move(title)), group_(std::move(group)) {
    detail::RequireValidIniIdentifier(
        id_, "Invalid page id: must be non-empty and must not contain '=', '\\n', or '\\r'");
}

const std::string& Page::Id() const noexcept {
    return id_;
}

const std::string& Page::Title() const noexcept {
    return title_;
}

void Page::SetTitle(std::string title) {
    titleKey_.clear();
    title_ = std::move(title);
}

void Page::SetTitleKeys(std::string titleKey, std::string groupKey) {
    titleKey_      = std::move(titleKey);
    groupKey_      = std::move(groupKey);
    titleRevision_ = 0;
    RefreshLocalizedTitle();
}

void Page::RefreshLocalizedTitle() {
    const Localization& l10n = ActiveLocalization();
    if (titleRevision_ == l10n.Revision()) {
        return;
    }
    titleRevision_ = l10n.Revision();
    if (!titleKey_.empty()) {
        title_ = l10n.Tr(titleKey_.c_str());
    }
    if (!groupKey_.empty()) {
        group_ = l10n.Tr(groupKey_.c_str());
    }
}

const std::string& Page::Group() const noexcept {
    return group_;
}

PageRouter::PageRouter(PageRouterConfig cfg) : config_(cfg) {
}

std::optional<std::size_t> PageRouter::FindIndex(std::string_view id) const noexcept {
    for (std::size_t i = 0; i < pages_.size(); ++i) {
        if (pages_[i]->Id() == id) {
            return i;
        }
    }
    return std::nullopt;
}

Page* PageRouter::Find(std::string_view id) noexcept {
    if (const auto idx = FindIndex(id); idx.has_value()) {
        return pages_[*idx].get();
    }
    return nullptr;
}

const Page* PageRouter::Find(std::string_view id) const noexcept {
    if (const auto idx = FindIndex(id); idx.has_value()) {
        return pages_[*idx].get();
    }
    return nullptr;
}

void PageRouter::EnsureInitialEntered() {
    if (activeIndex_.has_value() && !initialEntered_) {
        initialEntered_ = true;
        pages_[*activeIndex_]->OnEnter();
    }
}

void PageRouter::CommitSwitch(std::size_t targetIdx, bool invokeDiscard) {
    if (activeIndex_.has_value()) {
        if (invokeDiscard) {
            pages_[*activeIndex_]->OnDiscardChanges();
        }
        pages_[*activeIndex_]->OnLeave();
    }

    activeIndex_ = targetIdx;
    pendingTargetId_.clear();
    pendingBlockReason_.clear();
    openInterceptPopup_  = false;
    closeInterceptPopup_ = true;

    if (ImGui::GetCurrentContext() != nullptr) {
        ImGui::MarkIniSettingsDirty();
    }

    pages_[targetIdx]->OnEnter();
}

void PageRouter::FlushDeferredSwitch() {
    if (!deferredTargetIdx_.has_value()) {
        return;
    }
    const std::size_t targetIdx     = *deferredTargetIdx_;
    const bool        invokeDiscard = deferredInvokeDiscard_;
    deferredTargetIdx_.reset();
    deferredInvokeDiscard_ = false;
    if (targetIdx < pages_.size() && (!activeIndex_.has_value() || *activeIndex_ != targetIdx)) {
        CommitSwitch(targetIdx, invokeDiscard);
    }
}

NavigateResult PageRouter::NavigateTo(std::string_view id, bool force, bool invokeDiscardOnForce) {
    EnsureInitialEntered();

    const auto targetIdx = FindIndex(id);
    if (!targetIdx.has_value()) {
        return NavigateResult::NotFound;
    }

    if (activeIndex_.has_value() && *activeIndex_ == *targetIdx) {
        pendingTargetId_.clear();
        pendingBlockReason_.clear();
        openInterceptPopup_  = false;
        closeInterceptPopup_ = true;
        return NavigateResult::AlreadyActive;
    }

    if (!force && activeIndex_.has_value()) {
        std::string reason;
        if (!pages_[*activeIndex_]->CanLeave(reason)) {
            pendingTargetId_     = std::string(id);
            pendingBlockReason_  = std::move(reason);
            openInterceptPopup_  = true;
            closeInterceptPopup_ = false;
            return NavigateResult::Blocked;
        }
    }

    const bool doDiscard = force && invokeDiscardOnForce;
    if (deferSwitch_) {
        deferredTargetIdx_     = *targetIdx;
        deferredInvokeDiscard_ = doDiscard;
        return NavigateResult::Switched;
    }

    CommitSwitch(*targetIdx, doDiscard);
    return NavigateResult::Switched;
}

Page* PageRouter::ActivePage() noexcept {
    if (!activeIndex_.has_value() || *activeIndex_ >= pages_.size()) {
        return nullptr;
    }
    return pages_[*activeIndex_].get();
}

const Page* PageRouter::ActivePage() const noexcept {
    if (!activeIndex_.has_value() || *activeIndex_ >= pages_.size()) {
        return nullptr;
    }
    return pages_[*activeIndex_].get();
}

std::string_view PageRouter::ActivePageId() const noexcept {
    if (const Page* active = ActivePage(); active != nullptr) {
        return active->Id();
    }
    return {};
}

std::size_t PageRouter::Count() const noexcept {
    return pages_.size();
}

std::span<const std::unique_ptr<Page>> PageRouter::All() const noexcept {
    return pages_;
}

PageNavLayout PageRouter::NavLayout() const noexcept {
    return config_.navLayout;
}

void PageRouter::SetNavLayout(PageNavLayout layout) noexcept {
    config_.navLayout = layout;
}

void PageRouter::SetPersistedActivePage(std::string id) {
    persistedActiveId_ = std::move(id);
    if (const auto idx = FindIndex(persistedActiveId_); idx.has_value()) {
        if (!initialEntered_) {
            activeIndex_ = *idx;
        } else {
            NavigateTo(persistedActiveId_, true, false);
        }
    }
}

void PageRouter::Clear() noexcept {
    deferredTargetIdx_.reset();
    deferredInvokeDiscard_ = false;
    pendingTargetId_.clear();
    pendingBlockReason_.clear();
    openInterceptPopup_  = false;
    closeInterceptPopup_ = true;
    activeIndex_.reset();
    initialEntered_ = false;
    pages_.clear();
}

void PageRouter::DrawLeftSidebar() {
    const ThemeTokens& t          = ActiveTokens();
    const float        sidebarW   = std::max(ui::Em(8.0f), ui::Em(config_.sidebarWidthEm));
    const float        indicatorW = std::max(3.0f, ui::Em(0.20f));

    const ui::ScopedStyleColor sbBg(ImGuiCol_ChildBg, t.bgSurface);
    ui::ScopedStyleVar         sbVars;
    sbVars.Push(ImGuiStyleVar_WindowPadding, ImVec2(ui::Em(0.65f), ui::Em(0.75f)))
        .Push(ImGuiStyleVar_ItemSpacing, ImVec2(ui::Em(0.35f), ui::Em(0.28f)));

    if (ImGui::BeginChild("##imfw_page_sidebar", ImVec2(sidebarW, 0.0f), ImGuiChildFlags_AlwaysUseWindowPadding,
                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        std::string lastGroup;
        ImDrawList* dl = ImGui::GetWindowDrawList();
        for (std::size_t i = 0; i < pages_.size(); ++i) {
            const Page& page     = *pages_[i];
            const bool  isActive = activeIndex_.has_value() && *activeIndex_ == i;

            if (!page.Group().empty() && page.Group() != lastGroup) {
                if (!lastGroup.empty()) {
                    ImGui::Spacing();
                    ImGui::Spacing();
                }
                {
                    const ui::ScopedStyleColor muted(ImGuiCol_Text, t.textMuted);
                    const ui::ScopedIndent     indent(ui::Em(0.35f));
                    ImGui::TextUnformatted(page.Group().c_str());
                }
                ImGui::Spacing();
                lastGroup = page.Group();
            }

            const ui::ScopedId   itemId(page.Id());
            ui::ScopedStyleColor colors;
            if (isActive) {
                colors.Push(ImGuiCol_Button, t.accent)
                    .Push(ImGuiCol_ButtonHovered, t.accentHover)
                    .Push(ImGuiCol_ButtonActive, t.accentActive)
                    .Push(ImGuiCol_Text, t.textOnAccent);
            } else {
                colors.Push(ImGuiCol_Button, ImVec4(0.0f, 0.0f, 0.0f, 0.0f))
                    .Push(ImGuiCol_ButtonHovered, t.bgElevated)
                    .Push(ImGuiCol_ButtonActive, t.accent)
                    .Push(ImGuiCol_Text, t.text);
            }

            const ui::ScopedStyleVar align(ImGuiStyleVar_ButtonTextAlign, ImVec2(0.08f, 0.5f));
            const ui::ScopedStyleVar rounding(ImGuiStyleVar_FrameRounding, t.rounding);
            const ui::ScopedStyleVar borderOff(ImGuiStyleVar_FrameBorderSize, 0.0f);
            if (ImGui::Button(page.Title().c_str(), ImVec2(-1.0f, ui::Em(2.25f)))) {
                NavigateTo(page.Id());
            }

            const ImVec2 rMin = ImGui::GetItemRectMin();
            const ImVec2 rMax = ImGui::GetItemRectMax();
            const float  midY = (rMin.y + rMax.y) * 0.5f;

            if (isActive) {
                dl->AddRectFilled(ImVec2(rMin.x, rMin.y + ui::Em(0.25f)),
                                  ImVec2(rMin.x + indicatorW, rMax.y - ui::Em(0.25f)),
                                  ImGui::ColorConvertFloat4ToU32(t.textOnAccent), 2.0f);
            }

            const PageBadge badge = page.Badge();
            if (badge.kind == PageBadgeKind::DotWarning || badge.kind == PageBadgeKind::DotDanger) {
                const ImVec4 dotVec = badge.kind == PageBadgeKind::DotDanger ? t.danger : t.warning;
                const float  rad    = std::max(3.5f, ui::Em(0.24f));
                const ImVec2 center(rMax.x - ui::Em(0.75f), midY);
                dl->AddCircleFilled(center, rad, ImGui::ColorConvertFloat4ToU32(dotVec));
                if (isActive) {
                    dl->AddCircle(center, rad, ImGui::ColorConvertFloat4ToU32(t.textOnAccent), 0, 1.2f);
                }
            } else if (badge.kind == PageBadgeKind::Count && !badge.text.empty()) {
                const ImVec2 txtSz = ImGui::CalcTextSize(badge.text.c_str());
                const float  padX  = ui::Em(0.38f);
                const float  pillH = txtSz.y + ui::Em(0.16f);
                const float  pillW = std::max(pillH, txtSz.x + padX * 2.0f);
                const ImVec2 pMax(rMax.x - ui::Em(0.45f), midY + pillH * 0.5f);
                const ImVec2 pMin(pMax.x - pillW, midY - pillH * 0.5f);
                const ImVec4 bgCol =
                    isActive ? ImVec4(t.textOnAccent.x, t.textOnAccent.y, t.textOnAccent.z, 0.22f) : t.bgBase;
                const ImVec4 bdCol =
                    isActive ? ImVec4(t.textOnAccent.x, t.textOnAccent.y, t.textOnAccent.z, 0.45f) : t.border;
                const ImVec4 txCol = isActive ? t.textOnAccent : t.textMuted;
                dl->AddRectFilled(pMin, pMax, ImGui::ColorConvertFloat4ToU32(bgCol), pillH * 0.5f);
                dl->AddRect(pMin, pMax, ImGui::ColorConvertFloat4ToU32(bdCol), pillH * 0.5f, 0, 1.0f);
                dl->AddText(ImVec2(pMin.x + (pillW - txtSz.x) * 0.5f, pMin.y + (pillH - txtSz.y) * 0.5f),
                            ImGui::ColorConvertFloat4ToU32(txCol), badge.text.c_str());
            }
        }
    }
    ImGui::EndChild();
    const ImVec2 sbMin = ImGui::GetItemRectMin();
    const ImVec2 sbMax = ImGui::GetItemRectMax();
    ImGui::GetWindowDrawList()->AddLine(ImVec2(sbMax.x - 1.0f, sbMin.y), ImVec2(sbMax.x - 1.0f, sbMax.y),
                                        ImGui::ColorConvertFloat4ToU32(t.border), 1.0f);
    ImGui::SameLine(0.0f, 0.0f);
}

void PageRouter::DrawTopBar() {
    const ThemeTokens& t          = ActiveTokens();
    const float        indicatorH = std::max(2.0f, ui::Em(0.14f));

    for (std::size_t i = 0; i < pages_.size(); ++i) {
        const Page& page     = *pages_[i];
        const bool  isActive = activeIndex_.has_value() && *activeIndex_ == i;

        if (i > 0) {
            ImGui::SameLine();
        }

        const ui::ScopedId   itemId(page.Id());
        ui::ScopedStyleColor colors;
        if (isActive) {
            colors.Push(ImGuiCol_Button, t.accent)
                .Push(ImGuiCol_ButtonHovered, t.accentHover)
                .Push(ImGuiCol_ButtonActive, t.accentActive)
                .Push(ImGuiCol_Text, t.textOnAccent);
        } else {
            colors.Push(ImGuiCol_Button, t.bgElevated)
                .Push(ImGuiCol_ButtonHovered, t.bgSurface)
                .Push(ImGuiCol_ButtonActive, t.accent)
                .Push(ImGuiCol_Text, t.text);
        }

        if (ImGui::Button(page.Title().c_str(), ImVec2(0.0f, ui::Em(t.metrics.heightMdEm)))) {
            NavigateTo(page.Id());
        }
        if (isActive) {
            const ImVec2 rMin = ImGui::GetItemRectMin();
            const ImVec2 rMax = ImGui::GetItemRectMax();
            ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(rMin.x, rMax.y - indicatorH), rMax,
                                                      ImGui::ColorConvertFloat4ToU32(t.textOnAccent));
        }
    }
    ImGui::Separator();
}

void PageRouter::DrawContentArea() {
    const ThemeTokens&         t = ActiveTokens();
    const ui::ScopedStyleColor bg(ImGuiCol_ChildBg, t.bgBase);
    const ui::ScopedStyleVar   pad(ImGuiStyleVar_WindowPadding, ImVec2(t.spacingXl, t.spacingLg));

    if (ImGui::BeginChild("##imfw_page_content", ImVec2(0.0f, 0.0f), ImGuiChildFlags_AlwaysUseWindowPadding)) {
        if (Page* active = ActivePage(); active != nullptr) {
            // 页头与正文回调中发起的切页一律延迟到本页绘制结束后提交。
            deferSwitch_ = true;
            if (config_.showPageHeader) {
                if (!active->Group().empty()) {
                    const ui::ScopedText       caption(ui::TextRole::Caption);
                    const ui::ScopedStyleColor muted(ImGuiCol_Text, t.textMuted);
                    ImGui::TextUnformatted(active->Group().c_str());
                }
                {
                    const ui::ScopedText title(ui::TextRole::Title);
                    ImGui::TextUnformatted(active->Title().c_str());
                }
                active->OnHeaderRight();
                ImGui::Spacing();
                ImGui::Separator();
                ImGui::Spacing();
            }

            active->OnGui();
            deferSwitch_ = false;
            FlushDeferredSwitch();
        } else {
            const ui::ScopedStyleColor muted(ImGuiCol_Text, t.textMuted);
            ImGui::TextUnformatted(Tr("imfw.page.none"));
        }
    }
    ImGui::EndChild();
}

void PageRouter::DrawInterceptModal() {
    if (openInterceptPopup_) {
        ImGui::OpenPopup("###imfw_page_leave");
        openInterceptPopup_ = false;
    }

    const std::string title = std::string(Tr("imfw.page.leave_title")) + "###imfw_page_leave";
    if (detail::BeginDialog(title.c_str())) {
        if (closeInterceptPopup_) {
            closeInterceptPopup_ = false;
            ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
            return;
        }
        ImGui::TextWrapped("%s", pendingBlockReason_.empty() ? Tr("imfw.page.leave_default")
                                                             : pendingBlockReason_.c_str());
        const float discardW = ui::Em(9.0f);
        const float stayW    = ui::Em(7.0f);
        detail::DialogActions(discardW + stayW + ImGui::GetStyle().ItemSpacing.x);

        if (ui::Button(Tr("imfw.page.discard"), ui::ButtonVariant::Danger, ImVec2(discardW, 0.0f))) {
            const std::string target = pendingTargetId_;
            ImGui::CloseCurrentPopup();
            NavigateTo(target, true, true);
        }
        ImGui::SameLine();
        if (ui::Button(Tr("imfw.page.stay"), ui::ButtonVariant::Secondary, ImVec2(stayW, 0.0f)) ||
            ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            pendingTargetId_.clear();
            pendingBlockReason_.clear();
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

void PageRouter::Render() {
    EnsureInitialEntered();
    for (const auto& page : pages_) {
        page->RefreshLocalizedTitle();
    }

    if (config_.navLayout == PageNavLayout::LeftSidebar) {
        DrawLeftSidebar();
    } else {
        DrawTopBar();
    }

    DrawContentArea();
    DrawInterceptModal();
}

PageHostPanel::PageHostPanel(std::string id, std::string title, PageRouterConfig cfg, DockSlot slot)
    : Panel(std::move(id), std::move(title), slot), router_(cfg) {
    SetClosable(false);
    if (Title().empty()) {
        SetTitleKey("imfw.workspace");
    }
}

PageRouter& PageHostPanel::Router() noexcept {
    return router_;
}

const PageRouter& PageHostPanel::Router() const noexcept {
    return router_;
}

void PageHostPanel::OnBeforeBegin() {
#if defined(IMGUI_HAS_DOCK)
    ImGuiWindowClass wc{};
    wc.DockNodeFlagsOverrideSet = static_cast<ImGuiDockNodeFlags>(ImGuiDockNodeFlags_AutoHideTabBar) |
                                  static_cast<ImGuiDockNodeFlags>(ImGuiDockNodeFlags_NoWindowMenuButton);
    ImGui::SetNextWindowClass(&wc);
#endif
}

std::optional<ImVec2> PageHostPanel::CustomWindowPadding() const noexcept {
    return ImVec2(0.0f, 0.0f);
}

void PageHostPanel::OnGui() {
    router_.Render();
}

ImGuiWindowFlags PageHostPanel::WindowFlags() const noexcept {
    return ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
}

std::string PageHostPanel::GetPersistedState() const {
    return std::string(router_.ActivePageId());
}

void PageHostPanel::ApplyPersistedState(std::string_view state) {
    if (!state.empty()) {
        router_.SetPersistedActivePage(std::string(state));
    }
}

} // namespace imfw
