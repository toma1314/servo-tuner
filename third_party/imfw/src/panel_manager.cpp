#include "imfw/panel_manager.h"

#include "imfw/ui/scoped.h"

#include <algorithm>

namespace imfw {

Panel* PanelManager::Find(std::string_view id) noexcept {
    for (const auto& p : panels_) {
        if (p->Id() == id) {
            return p.get();
        }
    }
    return nullptr;
}

const Panel* PanelManager::Find(std::string_view id) const noexcept {
    for (const auto& p : panels_) {
        if (p->Id() == id) {
            return p.get();
        }
    }
    return nullptr;
}

bool PanelManager::Remove(std::string_view id) {
    if (rendering_) {
        if (Find(id) == nullptr) {
            return false;
        }
        pendingRemovals_.emplace_back(id);
        return true;
    }

    const auto it = std::find_if(panels_.begin(), panels_.end(),
                                 [id](const std::unique_ptr<Panel>& p) { return p->Id() == id; });
    if (it == panels_.end()) {
        return false;
    }
    panels_.erase(it);
    return true;
}

void PanelManager::RenderAll() {
    rendering_              = true;
    const std::size_t count = panels_.size();
    for (std::size_t i = 0; i < count; ++i) {
        panels_[i]->Render();
    }
    rendering_ = false;
    FlushPendingRemovals();
}

void PanelManager::FlushPendingRemovals() {
    if (pendingRemovals_.empty()) {
        return;
    }
    std::vector<std::string> removals;
    removals.swap(pendingRemovals_);
    for (const auto& id : removals) {
        Remove(id);
    }
}

void PanelManager::DrawViewMenuItems() {
    for (const auto& panel : panels_) {
        panel->RefreshLocalizedTitle();
        const ui::ScopedId       guard(panel->Id());
        const ui::ScopedDisabled disabled(!panel->IsClosable());
        bool                     visible = panel->IsVisible();
        if (ImGui::MenuItem(panel->Title().c_str(), nullptr, &visible)) {
            panel->SetVisible(visible);
        }
    }
}

void PanelManager::Clear() noexcept {
    pendingRemovals_.clear();
    panels_.clear();
}

std::size_t PanelManager::Count() const noexcept {
    return panels_.size();
}

std::span<const std::unique_ptr<Panel>> PanelManager::All() const noexcept {
    return panels_;
}

void PanelManager::SetPersistedVisibility(std::string id, bool visible) {
    if (Panel* existing = Find(id); existing != nullptr) {
        existing->SetVisible(visible);
        return;
    }
    persistedVisibility_[std::move(id)] = visible;
}

void PanelManager::SetPersistedPanelState(std::string id, std::string state) {
    if (Panel* existing = Find(id); existing != nullptr) {
        existing->ApplyPersistedState(state);
        return;
    }
    persistedStates_[std::move(id)] = std::move(state);
}

} // namespace imfw
