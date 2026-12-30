#include "detail/settings.h"

#include "imfw/panel_manager.h"

#include <imgui_internal.h>

#include <string>
#include <string_view>

namespace imfw::detail {

namespace {

void* SettingsReadOpen(ImGuiContext*, ImGuiSettingsHandler* handler, const char* name) {
    auto* target = static_cast<SettingsTarget*>(handler->UserData);
    if (target == nullptr || name == nullptr) {
        return nullptr;
    }
    const std::string_view sectionName(name);
    if (sectionName == "Panels") {
        target->activeSection = SettingsSection::Panels;
        return target;
    }
    if (sectionName == "PanelState") {
        target->activeSection = SettingsSection::PanelState;
        return target;
    }
    if (sectionName == "App") {
        target->activeSection = SettingsSection::App;
        return target;
    }
    target->activeSection = SettingsSection::None;
    return nullptr;
}

void SettingsReadLine(ImGuiContext*, ImGuiSettingsHandler* handler, void*, const char* line) {
    auto* target = static_cast<SettingsTarget*>(handler->UserData);
    if (target == nullptr || line == nullptr) {
        return;
    }
    const std::string_view sv(line);
    const std::size_t      eq = sv.find('=');
    if (eq == std::string_view::npos || eq == 0) {
        return;
    }
    const std::string_view key = sv.substr(0, eq);
    const std::string_view val = sv.substr(eq + 1);

    if (target->activeSection == SettingsSection::Panels && target->panels != nullptr) {
        if (val == "0") {
            target->panels->SetPersistedVisibility(std::string(key), false);
        } else if (val == "1") {
            target->panels->SetPersistedVisibility(std::string(key), true);
        }
    } else if (target->activeSection == SettingsSection::PanelState && target->panels != nullptr) {
        if (!val.empty()) {
            target->panels->SetPersistedPanelState(std::string(key), std::string(val));
        }
    } else if (target->activeSection == SettingsSection::App) {
        if (key == "Language" && target->setLanguage) {
            target->setLanguage(std::string(val));
        } else if (key == "Theme" && target->setTheme) {
            if (val == "Light") {
                target->setTheme(ThemeKind::Light);
            } else if (val == "Dark") {
                target->setTheme(ThemeKind::Dark);
            }
        }
    }
}

void SettingsWriteAll(ImGuiContext*, ImGuiSettingsHandler* handler, ImGuiTextBuffer* buf) {
    auto* target = static_cast<SettingsTarget*>(handler->UserData);
    if (target == nullptr || buf == nullptr) {
        return;
    }
    if (target->panels != nullptr) {
        buf->append("[imfw][Panels]\n");
        for (const auto& panel : target->panels->All()) {
            buf->appendf("%s=%d\n", panel->Id().c_str(), panel->IsVisible() ? 1 : 0);
        }
        buf->append("\n");

        bool hasState = false;
        for (const auto& panel : target->panels->All()) {
            const std::string pState = panel->GetPersistedState();
            if (pState.empty()) {
                continue;
            }
            if (!hasState) {
                buf->append("[imfw][PanelState]\n");
                hasState = true;
            }
            buf->appendf("%s=%s\n", panel->Id().c_str(), pState.c_str());
        }
        if (hasState) {
            buf->append("\n");
        }
    }
    if (target->getTheme || target->getLanguage) {
        buf->append("[imfw][App]\n");
        if (target->getTheme) {
            buf->appendf("Theme=%s\n", target->getTheme() == ThemeKind::Light ? "Light" : "Dark");
        }
        if (target->getLanguage) {
            buf->appendf("Language=%s\n", target->getLanguage().c_str());
        }
        buf->append("\n");
    }
}

} // namespace

void InstallSettingsHandler(SettingsTarget* target) {
    if (target != nullptr) {
        target->activeSection = SettingsSection::None;
    }

    ImGuiSettingsHandler handler{};
    handler.TypeName   = "imfw";
    handler.TypeHash   = ImHashStr("imfw");
    handler.ReadOpenFn = SettingsReadOpen;
    handler.ReadLineFn = SettingsReadLine;
    handler.WriteAllFn = SettingsWriteAll;
    handler.UserData   = target;
    ImGui::AddSettingsHandler(&handler);
}

} // namespace imfw::detail
