#include "imfw/ui/input.h"

#include "detail/field_style.h"

#include "imfw/i18n.h"
#include "imfw/theme.h"
#include "imfw/ui/button.h"
#include "imfw/ui/feedback.h"
#include "imfw/ui/metrics.h"
#include "imfw/ui/scoped.h"
#include "imfw/ui/text.h"

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <type_traits>
#include <vector>

namespace imfw::ui {

namespace {

// ImGuiStorage 只有 32 位槽位，double 拆成两个 int 存放。
template <typename T> T LoadPreview(const ImGuiStorage& storage, ImGuiID id, T fallback) noexcept {
    static_assert(sizeof(T) <= 2 * sizeof(int));
    std::array<int, 2> words{};
    words[0] = storage.GetInt(id, 0);
    words[1] = storage.GetInt(id + 1, 0);
    T value  = fallback;
    std::memcpy(&value, words.data(), sizeof(T));
    return value;
}

template <typename T> void StorePreview(ImGuiStorage& storage, ImGuiID id, T value) {
    std::array<int, 2> words{};
    std::memcpy(words.data(), &value, sizeof(T));
    storage.SetInt(id, words[0]);
    storage.SetInt(id + 1, words[1]);
}

int ResizeString(ImGuiInputTextCallbackData* data) {
    if (data->EventFlag == ImGuiInputTextFlags_CallbackResize) {
        auto* text = static_cast<std::string*>(data->UserData);
        text->resize(static_cast<std::size_t>(data->BufTextLen));
        data->Buf = text->data();
    }
    return 0;
}

bool InputString(const char* label, const char* hint, std::string& text, ImGuiInputTextFlags flags) {
    return ImGui::InputTextWithHint(label, hint, text.data(), text.capacity() + 1,
                                    flags | ImGuiInputTextFlags_CallbackResize, ResizeString, &text);
}

template <typename T, typename DrawFn>
EditState DeferredNumericEdit(const char* label, T modelValue, T& outValue, DrawFn&& drawFn) {
    const ImGuiID id       = ImGui::GetID(label);
    const ImGuiID stateKey = id ^ 0x9e3779b9u;
    ImGuiStorage* storage  = ImGui::GetStateStorage();

    const bool wasActive = storage->GetBool(stateKey, false);
    T          preview   = wasActive ? LoadPreview(*storage, id, modelValue) : modelValue;

    drawFn(preview);

    const bool committed = ImGui::IsItemDeactivatedAfterEdit();
    const bool active    = ImGui::IsItemActive();

    StorePreview(*storage, id, preview);
    storage->SetBool(stateKey, active);

    outValue = preview;
    if (committed) {
        return EditState::Committed;
    }
    if (active) {
        return EditState::Previewing;
    }
    return EditState::Idle;
}

// ImGui 默认允许 Ctrl+点击手动输入越界值。仅在给定了范围时钳制：
// AlwaysClamp 含 ClampZeroRange，会把"不限范围"（0,0）钳成 0，故不使用。
template <typename T> ImGuiSliderFlags ClampFlags(T vMin, T vMax) noexcept {
    return vMin < vMax ? ImGuiSliderFlags_ClampOnInput : ImGuiSliderFlags_None;
}

} // namespace

EditState DragFloatDeferred(const char* label, float modelValue, float& outValue, float speed, float vMin,
                            float vMax, const char* format) {
    return DeferredNumericEdit(label, modelValue, outValue, [&](float& v) {
        ImGui::DragFloat(label, &v, speed, vMin, vMax, format, ClampFlags(vMin, vMax));
    });
}

EditState SliderFloatDeferred(const char* label, float modelValue, float& outValue, float vMin, float vMax,
                              const char* format) {
    return DeferredNumericEdit(label, modelValue, outValue, [&](float& v) {
        ImGui::SliderFloat(label, &v, vMin, vMax, format, ImGuiSliderFlags_ClampOnInput);
    });
}

EditState DragIntDeferred(const char* label, int modelValue, int& outValue, float speed, int vMin, int vMax,
                          const char* format) {
    return DeferredNumericEdit(label, modelValue, outValue, [&](int& v) {
        ImGui::DragInt(label, &v, speed, vMin, vMax, format, ClampFlags(vMin, vMax));
    });
}

EditState TextField(const char* label, std::string_view modelValue, std::string& outValue,
                    const TextOptions& options) {
    ImGuiInputTextFlags flags = ImGuiInputTextFlags_None;
    if (options.password) {
        flags |= ImGuiInputTextFlags_Password;
    }
    if (options.readOnly) {
        flags |= ImGuiInputTextFlags_ReadOnly;
    }
    const char* hint = options.hint != nullptr ? options.hint : "";

    std::string  text(modelValue);
    const ImVec2 fieldPos   = ImGui::GetCursorScreenPos();
    const float  fieldWidth = ImGui::CalcItemWidth();
    if (options.maxLength > 0) {
        // 定长缓冲区由 ImGui 按 UTF-8 字符边界截断。
        std::vector<char> buffer(static_cast<std::size_t>(options.maxLength) + 1, '\0');
        std::memcpy(buffer.data(), text.data(), std::min(text.size(), buffer.size() - 1));
        ImGui::InputTextWithHint(label, hint, buffer.data(), buffer.size(), flags);
        text = buffer.data();
    } else {
        InputString(label, hint, text, flags);
    }

    detail::DrawFieldOutline(fieldPos, fieldWidth);
    const bool committed = ImGui::IsItemDeactivatedAfterEdit();
    const bool active    = ImGui::IsItemActive();
    outValue             = std::move(text);
    if (committed) {
        return EditState::Committed;
    }
    return active ? EditState::Previewing : EditState::Idle;
}

template <class T>
EditState NumberField(const char* label, T modelValue, T& outValue, const NumberOptions<T>& options) {
    static_assert(std::is_same_v<T, int> || std::is_same_v<T, float> || std::is_same_v<T, double>);
    constexpr ImGuiDataType type  = std::is_same_v<T, int>     ? ImGuiDataType_S32
                                    : std::is_same_v<T, float> ? ImGuiDataType_Float
                                                               : ImGuiDataType_Double;
    const auto              clamp = [&options](T v) {
        if (options.min.has_value() && v < *options.min) {
            return *options.min;
        }
        if (options.max.has_value() && v > *options.max) {
            return *options.max;
        }
        return v;
    };

    const EditState state = DeferredNumericEdit(label, modelValue, outValue, [&](T& v) {
        const bool   hasStep = options.step > T{};
        const T      fast    = options.step * static_cast<T>(10);
        const ImVec2 pos     = ImGui::GetCursorScreenPos();
        const float  width   = ImGui::CalcItemWidth();
        // 标签隐藏时让步进按钮紧贴输入框，三者成为一个整体。
        const bool     hidden = label[0] == '#' && label[1] == '#';
        ScopedStyleVar joined;
        if (hasStep && hidden) {
            joined.Push(ImGuiStyleVar_ItemInnerSpacing, ImVec2(0.0f, ImGui::GetStyle().ItemInnerSpacing.y));
        }
        ImGui::InputScalar(label, type, &v, hasStep ? &options.step : nullptr, hasStep ? &fast : nullptr,
                           options.format);
        const float buttonsW =
            hasStep ? (ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x) * 2.0f : 0.0f;
        detail::DrawFieldOutline(pos, width - buttonsW);
        v = clamp(v);
        if (options.unit != nullptr) {
            const ImGuiStyle& style = ImGui::GetStyle();
            const float       x =
                pos.x + width - buttonsW - ImGui::CalcTextSize(options.unit).x - style.FramePadding.x;
            ImGui::GetWindowDrawList()->AddText(ImVec2(x, pos.y + style.FramePadding.y),
                                                ImGui::GetColorU32(ImGuiCol_TextDisabled), options.unit);
        }
    });
    outValue              = clamp(outValue);
    return state;
}

template EditState NumberField<int>(const char*, int, int&, const NumberOptions<int>&);
template EditState NumberField<float>(const char*, float, float&, const NumberOptions<float>&);
template EditState NumberField<double>(const char*, double, double&, const NumberOptions<double>&);

bool SearchBox(const char* id, std::string& text) {
    // 调用方用 SetNextItemWidth / ScopedItemWidth 设定宽度时遵从，否则取默认值。
    const ImGuiContext& g     = *ImGui::GetCurrentContext();
    const bool          sized = (g.NextItemData.HasFlags & ImGuiNextItemDataFlags_HasWidth) != 0 ||
                       g.CurrentWindow->DC.ItemWidthStack.Size > 0;
    const float width = sized ? ImGui::CalcItemWidth() : std::min(Em(14.0f), ImGui::GetContentRegionAvail().x);
    const ScopedId guard(id);

    const ThemeTokens& t       = ActiveTokens();
    const ImVec2       pos     = ImGui::GetCursorScreenPos();
    const float        height  = ImGui::GetFrameHeight();
    const float        iconW   = Em(1.9f);
    bool               changed = false;
    {
        const ScopedStyleVar padding(ImGuiStyleVar_FramePadding,
                                     ImVec2(iconW, ImGui::GetStyle().FramePadding.y));
        ImGui::SetNextItemWidth(width);
        ImGui::SetNextItemAllowOverlap();
        changed = InputString("##search", Tr("imfw.search"), text, ImGuiInputTextFlags_None);
        detail::DrawFieldOutline(pos, width);
    }

    ImDrawList*  dl    = ImGui::GetWindowDrawList();
    const ImU32  muted = ImGui::GetColorU32(t.textMuted);
    const ImVec2 lens(pos.x + iconW * 0.5f, pos.y + height * 0.5f - Em(0.06f));
    dl->AddCircle(lens, Em(0.3f), muted, 0, 1.5f);
    dl->AddLine(ImVec2(lens.x + Em(0.22f), lens.y + Em(0.22f)), ImVec2(lens.x + Em(0.45f), lens.y + Em(0.45f)),
                muted, 1.5f);

    if (!text.empty()) {
        ImGui::SetCursorScreenPos(ImVec2(pos.x + width - height, pos.y));
        if (ImGui::InvisibleButton("##clear", ImVec2(height, height), ImGuiButtonFlags_EnableNav)) {
            text.clear();
            changed = true;
        }
        const ImU32  cross = ImGui::GetColorU32(ImGui::IsItemHovered() ? t.text : t.textMuted);
        const ImVec2 c(pos.x + width - height * 0.5f, pos.y + height * 0.5f);
        const float  r = Em(0.24f);
        dl->AddLine(ImVec2(c.x - r, c.y - r), ImVec2(c.x + r, c.y + r), cross, 1.5f);
        dl->AddLine(ImVec2(c.x - r, c.y + r), ImVec2(c.x + r, c.y - r), cross, 1.5f);
    }
    return changed;
}

void FieldMessage(const Validation& validation) {
    if (validation.level == Validation::Level::None) {
        return;
    }
    const bool             isError = validation.level == Validation::Level::Error;
    const ThemeTokens&     t       = ActiveTokens();
    const ScopedStyleColor color(ImGuiCol_Text, ReadableForeground(isError ? t.danger : t.warning, t));
    const ScopedText       caption(TextRole::Caption);
    const ScopedStyleVar   compact(ImGuiStyleVar_FramePadding, ImVec2(ImGui::GetStyle().FramePadding.x, 0.0f));
    StatusBadge(isError ? Status::Alarm : Status::Warning, validation.message.c_str());
}

} // namespace imfw::ui
