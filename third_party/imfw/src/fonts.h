#pragma once

#include <imgui.h>

#include <string_view>

namespace imfw::detail {

struct LoadedFonts {
    ImFont* ui      = nullptr;
    ImFont* mono    = nullptr;
    ImFont* heading = nullptr; // 半粗体，缺字体时为空
};

// Dear ImGui 1.92+ 动态字形按需加载，不传 glyph ranges。
LoadedFonts LoadWindowsFonts(ImGuiIO& io, float baseFontSizePx, std::string_view cjkFontPath,
                             std::string_view monoFontPath);

} // namespace imfw::detail
