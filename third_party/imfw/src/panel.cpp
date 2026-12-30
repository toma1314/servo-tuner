#include "imfw/panel.h"

#include "detail/id_validation.h"
#include "imfw/i18n.h"
#include "imfw/ui/scoped.h"
#include "imfw/ui/widgets.h"

#include <imgui_internal.h>

#include <utility>

namespace imfw {

Panel::Panel(std::string id, std::string title, DockSlot slot)
    : id_(std::move(id)), title_(std::move(title)), slot_(slot) {
    detail::RequireValidIniIdentifier(
        id_, "Invalid panel id: must be non-empty and must not contain '=', '\\n', or '\\r'");
    RebuildWindowName();
}

const std::string& Panel::Id() const noexcept {
    return id_;
}

const std::string& Panel::Title() const noexcept {
    return title_;
}

void Panel::SetTitle(std::string title) {
    titleKey_.clear();
    title_ = std::move(title);
    RebuildWindowName();
}

void Panel::SetTitleKey(std::string key) {
    titleKey_      = std::move(key);
    titleRevision_ = 0;
    RefreshLocalizedTitle();
}

void Panel::RefreshLocalizedTitle() {
    const Localization& l10n = ActiveLocalization();
    if (titleKey_.empty() || titleRevision_ == l10n.Revision()) {
        return;
    }
    titleRevision_ = l10n.Revision();
    title_         = l10n.Tr(titleKey_.c_str());
    RebuildWindowName();
}

const std::string& Panel::WindowName() const noexcept {
    return windowName_;
}

DockSlot Panel::Slot() const noexcept {
    return slot_;
}

bool Panel::IsVisible() const noexcept {
    return visible_;
}

void Panel::SetVisible(bool visible) {
    if (visible_ == visible) {
        return;
    }
    visible_ = visible;
    if (ImGui::GetCurrentContext() != nullptr) {
        ImGui::MarkIniSettingsDirty();
    }
}

bool Panel::IsClosable() const noexcept {
    return closable_;
}

void Panel::SetClosable(bool closable) noexcept {
    closable_ = closable;
}

void Panel::RebuildWindowName() {
    windowName_.clear();
    windowName_.reserve(title_.size() + 3 + id_.size());
    windowName_.append(title_);
    windowName_.append("###");
    windowName_.append(id_);
}

void Panel::Render() {
    if (!visible_) {
        return;
    }
    RefreshLocalizedTitle();

    ImGui::SetNextWindowSize(ImVec2(ui::Em(22.0f), ui::Em(16.0f)), ImGuiCond_FirstUseEver);
    OnBeforeBegin();
    const bool prevVisible = visible_;
    bool*      openPtr     = closable_ ? &visible_ : nullptr;
    bool       open        = false;
    {
        ui::ScopedStyleVar paddingGuard;
        if (const auto customPad = CustomWindowPadding(); customPad.has_value()) {
            paddingGuard.Push(ImGuiStyleVar_WindowPadding, *customPad);
        }
        open = ImGui::Begin(windowName_.c_str(), openPtr, WindowFlags());
    }
    if (open) {
        OnGui();
    }
    ImGui::End();

    if (visible_ != prevVisible && ImGui::GetCurrentContext() != nullptr) {
        ImGui::MarkIniSettingsDirty();
    }
}

} // namespace imfw
