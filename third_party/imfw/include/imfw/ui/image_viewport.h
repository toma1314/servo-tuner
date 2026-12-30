#pragma once

#include "imfw/texture.h"

#include <imgui.h>

#include <optional>

namespace imfw::ui {

// 等比适配 + 滚轮以光标为中心缩放 + 左/中键拖动平移 + 双击恢复适配。
class ImageViewport {
public:
    void Draw(const char* id, const Texture& tex, ImVec2 size = ImVec2(0.0f, 0.0f));
    void ResetView() noexcept;

    [[nodiscard]] float                 Zoom() const noexcept { return zoom_; }
    [[nodiscard]] std::optional<ImVec2> HoveredPixel() const noexcept { return hoveredPixel_; }

private:
    bool                  fitMode_ = true;
    float                 zoom_    = 1.0f;
    ImVec2                pan_{0.0f, 0.0f};
    std::optional<ImVec2> hoveredPixel_;
};

} // namespace imfw::ui
