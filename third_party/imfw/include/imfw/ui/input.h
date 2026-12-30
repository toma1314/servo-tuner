#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace imfw::ui {

enum class EditState : std::uint8_t {
    Idle,
    Previewing,
    Committed,
};

// 失活提交式数值编辑：拖动期间仅更新预览值，松手或回车确认后才返回 Committed。
[[nodiscard]] EditState DragFloatDeferred(const char* label, float modelValue, float& outValue,
                                          float speed = 0.1f, float vMin = 0.0f, float vMax = 0.0f,
                                          const char* format = "%.3f");

[[nodiscard]] EditState SliderFloatDeferred(const char* label, float modelValue, float& outValue, float vMin,
                                            float vMax, const char* format = "%.3f");

[[nodiscard]] EditState DragIntDeferred(const char* label, int modelValue, int& outValue, float speed = 1.0f,
                                        int vMin = 0, int vMax = 0, const char* format = "%d");

struct TextOptions {
    const char* hint      = nullptr;
    bool        password  = false;
    bool        readOnly  = false;
    int         maxLength = 0; // UTF-8 字节数上限，0 = 不限
};

// 单行文本框：编辑中返回 Previewing，回车或失去焦点且内容有变化时返回 Committed。
[[nodiscard]] EditState TextField(const char* label, std::string_view modelValue, std::string& outValue,
                                  const TextOptions& options = {});

template <class T> struct NumberOptions {
    std::optional<T> min{};
    std::optional<T> max{};
    T                step{};           // 0 = 不显示步进按钮
    const char*      format = nullptr; // printf 格式，空则按类型默认
    const char*      unit   = nullptr; // 显示在输入框内右侧，如 "mm"
};

// 数值框：T 支持 int / float / double。结果总是钳制在 [min, max] 内。
template <class T>
[[nodiscard]] EditState NumberField(const char* label, T modelValue, T& outValue,
                                    const NumberOptions<T>& options = {});

// 带清除按钮的搜索框；内容变化当帧返回 true。
[[nodiscard]] bool SearchBox(const char* id, std::string& text);

struct Validation {
    enum class Level : std::uint8_t {
        None,
        Warning,
        Error,
    };
    Level       level = Level::None;
    std::string message{};
};

// 紧跟字段显示校验结果（图形 + 颜色 + 文字）；Level::None 时不占位。
void FieldMessage(const Validation& validation);

} // namespace imfw::ui
