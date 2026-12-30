#pragma once

#include <imgui.h>

#include <cstdint>

namespace imfw::ui {

// 字级：业务代码按角色选用，不直接指定像素。
enum class TextRole : std::uint8_t {
    Caption,  // 说明、单位、面包屑
    Body,     // 控件与正文
    Subtitle, // 卡片与分组标题
    Title,    // 页面标题
    Display,  // 关键数值
};

[[nodiscard]] float TextScale(TextRole role) noexcept;

// Subtitle 及以上使用的半粗体字体；宿主加载后设置，空指针回退当前字体。
void SetHeadingFont(ImFont* font) noexcept;

class [[nodiscard]] ScopedText {
public:
    explicit ScopedText(TextRole role) noexcept;
    ~ScopedText() noexcept;

    ScopedText(const ScopedText&)            = delete;
    ScopedText& operator=(const ScopedText&) = delete;
    ScopedText(ScopedText&&)                 = delete;
    ScopedText& operator=(ScopedText&&)      = delete;
};

} // namespace imfw::ui
