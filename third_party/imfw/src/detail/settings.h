#pragma once

#include "imfw/app_config.h"

#include <cstdint>
#include <functional>
#include <string>

namespace imfw {
class PanelManager;
}

namespace imfw::detail {

enum class SettingsSection : std::uint8_t {
    None,
    Panels,
    PanelState,
    App,
};

struct SettingsTarget {
    PanelManager*                           panels = nullptr;
    std::function<ThemeKind()>              getTheme;
    std::function<void(ThemeKind)>          setTheme;
    SettingsSection                         activeSection = SettingsSection::None;
    std::function<std::string()>            getLanguage{};
    std::function<void(const std::string&)> setLanguage{};
};

// 必须在首次 ImGui::NewFrame() 之前调用；target 的生命周期必须覆盖 ImGui 上下文。
void InstallSettingsHandler(SettingsTarget* target);

} // namespace imfw::detail
