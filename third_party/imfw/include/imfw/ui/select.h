#pragma once

#include <cstdint>
#include <span>
#include <string>

namespace imfw::ui {

// 以下选择类控件：值由调用方持有，发生变化的当帧返回 true。

// 开关。支持鼠标点击与键盘导航激活。
bool Toggle(const char* label, bool& on);

bool CheckBox(const char* label, bool& checked);

// 横向单选组。
bool RadioGroup(const char* id, int& index, std::span<const char* const> labels);

// 分段按钮：选中项用主色；segmentWidthEm <= 0 时按文字自适应。
bool SegmentedControl(const char* id, int& index, std::span<const char* const> labels,
                      float segmentWidthEm = 0.0f);

struct ComboOptions {
    bool        filterable = false;
    const char* preview    = nullptr; // index 越界时显示的占位文字
};

bool ComboBox(const char* label, int& index, std::span<const std::string> items,
              const ComboOptions& options = {});

} // namespace imfw::ui
