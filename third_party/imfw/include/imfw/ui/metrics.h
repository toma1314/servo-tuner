#pragma once

#include <imgui.h>

#include <cstdint>

namespace imfw::ui {

[[nodiscard]] inline float Em(float factor) noexcept {
    const float fontSize = ImGui::GetFontSize();
    return (fontSize > 0.0f ? fontSize : 16.0f) * factor;
}

enum class ControlSize : std::uint8_t {
    Sm,
    Md,
    Lg,
};

} // namespace imfw::ui
