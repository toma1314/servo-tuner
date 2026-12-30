#pragma once

#include "imfw/panel.h"

#include <concepts>
#include <cstddef>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace imfw {

// 持有 Panel 实例并管理注册、查找、延迟移除与显隐持久化。
class PanelManager {
public:
    template <std::derived_from<Panel> T, class... Args> T& Add(Args&&... args) {
        auto panel = std::make_unique<T>(std::forward<Args>(args)...);
        if (Find(panel->Id()) != nullptr) {
            throw std::invalid_argument("Duplicate panel id: " + panel->Id());
        }
        if (const auto it = persistedVisibility_.find(panel->Id()); it != persistedVisibility_.end()) {
            panel->SetVisible(it->second);
            persistedVisibility_.erase(it);
        }
        if (const auto it = persistedStates_.find(panel->Id()); it != persistedStates_.end()) {
            panel->ApplyPersistedState(it->second);
            persistedStates_.erase(it);
        }
        T& ref = *panel;
        panels_.push_back(std::move(panel));
        return ref;
    }

    [[nodiscard]] Panel*       Find(std::string_view id) noexcept;
    [[nodiscard]] const Panel* Find(std::string_view id) const noexcept;

    template <std::derived_from<Panel> T> [[nodiscard]] T* FindAs(std::string_view id) noexcept {
        return dynamic_cast<T*>(Find(id));
    }

    template <std::derived_from<Panel> T> [[nodiscard]] const T* FindAs(std::string_view id) const noexcept {
        return dynamic_cast<const T*>(Find(id));
    }

    bool Remove(std::string_view id);
    void RenderAll();
    void DrawViewMenuItems();
    void Clear() noexcept;

    [[nodiscard]] std::size_t                             Count() const noexcept;
    [[nodiscard]] std::span<const std::unique_ptr<Panel>> All() const noexcept;

    void SetPersistedVisibility(std::string id, bool visible);
    void SetPersistedPanelState(std::string id, std::string state);

private:
    void FlushPendingRemovals();

    std::vector<std::unique_ptr<Panel>>          panels_;
    std::vector<std::string>                     pendingRemovals_;
    std::unordered_map<std::string, bool>        persistedVisibility_;
    std::unordered_map<std::string, std::string> persistedStates_;
    bool                                         rendering_ = false;
};

} // namespace imfw
