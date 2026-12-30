#pragma once

#include <cstdint>

namespace imfw::ui {

enum class Status : std::uint8_t {
    Ok,
    Warning,
    Alarm,
    Info,
    Offline,
};

// 语义状态指示徽标：形状 + 颜色 + 文字，颜色不作为唯一语义。
void StatusBadge(Status status, const char* text);

// 圆角胶囊状态指示徽标（柔和底色 + 描边 + 几何图形 + 语义文字）。
void StatusPill(Status status, const char* text);

// 次要说明文字（使用主题 textMuted）。
void TextMuted(const char* text);

} // namespace imfw::ui
