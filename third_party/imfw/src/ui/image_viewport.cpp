#include "imfw/ui/image_viewport.h"

#include "imfw/i18n.h"
#include "imfw/theme.h"
#include "imfw/ui/scoped.h"

#include <algorithm>
#include <cmath>

namespace imfw::ui {

void ImageViewport::ResetView() noexcept {
    fitMode_ = true;
    zoom_    = 1.0f;
    pan_     = ImVec2(0.0f, 0.0f);
}

void ImageViewport::Draw(const char* id, const Texture& tex, ImVec2 size) {
    hoveredPixel_.reset();
    const ScopedId guard(id);

    ImVec2 avail = ImGui::GetContentRegionAvail();
    if (size.x <= 0.0f) {
        size.x = std::max(1.0f, avail.x);
    }
    if (size.y <= 0.0f) {
        size.y = std::max(1.0f, avail.y);
    }

    const ImVec2 canvasPos = ImGui::GetCursorScreenPos();
    const ImVec2 canvasMax(canvasPos.x + size.x, canvasPos.y + size.y);
    ImDrawList*  dl = ImGui::GetWindowDrawList();

    dl->AddRectFilled(canvasPos, canvasMax, ImGui::ColorConvertFloat4ToU32(ActiveTokens().bgBase));
    dl->AddRect(canvasPos, canvasMax, ImGui::ColorConvertFloat4ToU32(ActiveTokens().border));

    ImGui::InvisibleButton("##viewport", size,
                           ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonMiddle);
    const bool hovered = ImGui::IsItemHovered();
    const bool active  = ImGui::IsItemActive();

    if (!tex.Valid() || tex.Width() <= 0 || tex.Height() <= 0) {
        const char*  placeholder = Tr("imfw.image.none");
        const ImVec2 textSize    = ImGui::CalcTextSize(placeholder);
        dl->AddText(
            ImVec2(canvasPos.x + (size.x - textSize.x) * 0.5f, canvasPos.y + (size.y - textSize.y) * 0.5f),
            ImGui::ColorConvertFloat4ToU32(ActiveTokens().textMuted), placeholder);
        return;
    }

    const float imgW = static_cast<float>(tex.Width());
    const float imgH = static_cast<float>(tex.Height());

    if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
        ResetView();
    }

    if (fitMode_) {
        const float fitScale = std::min(size.x / imgW, size.y / imgH);
        zoom_                = std::clamp(fitScale, 0.05f, 64.0f);
        pan_                 = ImVec2((size.x - imgW * zoom_) * 0.5f, (size.y - imgH * zoom_) * 0.5f);
    }

    ImGuiIO& io = ImGui::GetIO();
    if (hovered && std::fabs(io.MouseWheel) > 1e-4f) {
        const ImVec2 localMouse(io.MousePos.x - canvasPos.x, io.MousePos.y - canvasPos.y);
        const ImVec2 imgPt((localMouse.x - pan_.x) / zoom_, (localMouse.y - pan_.y) / zoom_);
        const float  factor = io.MouseWheel > 0.0f ? 1.15f : (1.0f / 1.15f);
        zoom_               = std::clamp(zoom_ * factor, 0.05f, 64.0f);
        pan_                = ImVec2(localMouse.x - imgPt.x * zoom_, localMouse.y - imgPt.y * zoom_);
        fitMode_            = false;
    }

    if (active &&
        (ImGui::IsMouseDragging(ImGuiMouseButton_Left) || ImGui::IsMouseDragging(ImGuiMouseButton_Middle))) {
        pan_.x += io.MouseDelta.x;
        pan_.y += io.MouseDelta.y;
        fitMode_ = false;
    }

    const ImVec2 imgMin(canvasPos.x + pan_.x, canvasPos.y + pan_.y);
    const ImVec2 imgMax(imgMin.x + imgW * zoom_, imgMin.y + imgH * zoom_);

    dl->PushClipRect(canvasPos, canvasMax, true);
    dl->AddImage(tex.Ref(), imgMin, imgMax);
    dl->PopClipRect();

    if (hovered) {
        const float px = (io.MousePos.x - imgMin.x) / zoom_;
        const float py = (io.MousePos.y - imgMin.y) / zoom_;
        if (px >= 0.0f && py >= 0.0f && px < imgW && py < imgH) {
            hoveredPixel_ = ImVec2(std::floor(px), std::floor(py));
        }
    }
}

} // namespace imfw::ui
