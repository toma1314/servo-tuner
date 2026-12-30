#include "imfw/ui/text.h"

namespace imfw::ui {

namespace {

ImFont* g_headingFont = nullptr;

} // namespace

float TextScale(TextRole role) noexcept {
    switch (role) {
    case TextRole::Caption:
        return 0.875f;
    case TextRole::Subtitle:
        return 1.125f;
    case TextRole::Title:
        return 1.375f;
    case TextRole::Display:
        return 1.75f;
    case TextRole::Body:
        break;
    }
    return 1.0f;
}

void SetHeadingFont(ImFont* font) noexcept {
    g_headingFont = font;
}

ScopedText::ScopedText(TextRole role) noexcept {
    const float base    = ImGui::GetStyle().FontSizeBase;
    const bool  heading = role == TextRole::Subtitle || role == TextRole::Title || role == TextRole::Display;
    ImGui::PushFont(heading ? g_headingFont : nullptr, // vibo-ignore: RAII scope guard ctor
                    (base > 0.0f ? base : 16.0f) * TextScale(role));
}

ScopedText::~ScopedText() noexcept {
    ImGui::PopFont(); // vibo-ignore: RAII scope guard dtor
}

} // namespace imfw::ui
