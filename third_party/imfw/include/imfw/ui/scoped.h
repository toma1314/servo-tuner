#pragma once

#include <imgui.h>

#include <concepts>
#include <cstddef>
#include <initializer_list>
#include <string_view>
#include <type_traits>
#include <utility>

namespace imfw::ui {

class [[nodiscard]] ScopedId {
public:
    template <std::integral IntT>
        requires(!std::same_as<std::remove_cv_t<IntT>, bool>)
    explicit ScopedId(IntT intId) noexcept {
        if constexpr (sizeof(IntT) <= sizeof(int) && std::is_signed_v<IntT>) {
            ImGui::PushID(static_cast<int>(intId)); // vibo-ignore: RAII scope guard ctor
        } else {
            const auto* raw = reinterpret_cast<const char*>(&intId);
            ImGui::PushID(raw, raw + sizeof(IntT)); // vibo-ignore: RAII scope guard ctor
        }
    }

    explicit ScopedId(const char* strId) noexcept {
        ImGui::PushID(strId != nullptr ? strId : ""); // vibo-ignore: RAII scope guard ctor
    }

    explicit ScopedId(std::string_view sv) noexcept {
        ImGui::PushID(sv.data(), sv.data() + sv.size()); // vibo-ignore: RAII scope guard ctor
    }

    ScopedId(const char* begin, const char* end) noexcept {
        if (begin == nullptr) {
            ImGui::PushID(""); // vibo-ignore: RAII scope guard ctor
        } else if (end == nullptr) {
            ImGui::PushID(begin); // vibo-ignore: RAII scope guard ctor
        } else {
            ImGui::PushID(begin, end); // vibo-ignore: RAII scope guard ctor
        }
    }

    explicit ScopedId(const void* ptrId) noexcept {
        ImGui::PushID(ptrId); // vibo-ignore: RAII scope guard ctor
    }

    explicit ScopedId(std::nullptr_t) noexcept {
        ImGui::PushID(static_cast<const void*>(nullptr)); // vibo-ignore: RAII scope guard ctor
    }

    ~ScopedId() noexcept { ImGui::PopID(); } // vibo-ignore: RAII scope guard dtor

    ScopedId(const ScopedId&)            = delete;
    ScopedId& operator=(const ScopedId&) = delete;
    ScopedId(ScopedId&&)                 = delete;
    ScopedId& operator=(ScopedId&&)      = delete;
};

class [[nodiscard]] ScopedStyleColor {
public:
    ScopedStyleColor() noexcept = default;

    ScopedStyleColor(ImGuiCol idx, const ImVec4& col) noexcept : count_(1) {
        ImGui::PushStyleColor(idx, col); // vibo-ignore: RAII scope guard ctor
    }

    ScopedStyleColor(ImGuiCol idx, ImU32 col) noexcept : count_(1) {
        ImGui::PushStyleColor(idx, col); // vibo-ignore: RAII scope guard ctor
    }

    ScopedStyleColor(std::initializer_list<std::pair<ImGuiCol, ImVec4>> pairs) noexcept
        : count_(static_cast<int>(pairs.size())) {
        for (const auto& [idx, col] : pairs) {
            ImGui::PushStyleColor(idx, col); // vibo-ignore: RAII scope guard ctor
        }
    }

    ScopedStyleColor& Push(ImGuiCol idx, const ImVec4& col) noexcept {
        ImGui::PushStyleColor(idx, col); // vibo-ignore: RAII scope guard method
        ++count_;
        return *this;
    }

    ScopedStyleColor& Push(ImGuiCol idx, ImU32 col) noexcept {
        ImGui::PushStyleColor(idx, col); // vibo-ignore: RAII scope guard method
        ++count_;
        return *this;
    }

    ~ScopedStyleColor() noexcept {
        if (count_ > 0) {
            ImGui::PopStyleColor(count_); // vibo-ignore: RAII scope guard dtor
        }
    }

    ScopedStyleColor(const ScopedStyleColor&)            = delete;
    ScopedStyleColor& operator=(const ScopedStyleColor&) = delete;
    ScopedStyleColor(ScopedStyleColor&&)                 = delete;
    ScopedStyleColor& operator=(ScopedStyleColor&&)      = delete;

private:
    int count_ = 0;
};

class [[nodiscard]] ScopedStyleVar {
public:
    ScopedStyleVar() noexcept = default;

    ScopedStyleVar(ImGuiStyleVar idx, float val) noexcept : count_(1) {
        ImGui::PushStyleVar(idx, val); // vibo-ignore: RAII scope guard ctor
    }

    ScopedStyleVar(ImGuiStyleVar idx, const ImVec2& val) noexcept : count_(1) {
        ImGui::PushStyleVar(idx, val); // vibo-ignore: RAII scope guard ctor
    }

    ScopedStyleVar& Push(ImGuiStyleVar idx, float val) noexcept {
        ImGui::PushStyleVar(idx, val); // vibo-ignore: RAII scope guard method
        ++count_;
        return *this;
    }

    ScopedStyleVar& Push(ImGuiStyleVar idx, const ImVec2& val) noexcept {
        ImGui::PushStyleVar(idx, val); // vibo-ignore: RAII scope guard method
        ++count_;
        return *this;
    }

    ~ScopedStyleVar() noexcept {
        if (count_ > 0) {
            ImGui::PopStyleVar(count_); // vibo-ignore: RAII scope guard dtor
        }
    }

    ScopedStyleVar(const ScopedStyleVar&)            = delete;
    ScopedStyleVar& operator=(const ScopedStyleVar&) = delete;
    ScopedStyleVar(ScopedStyleVar&&)                 = delete;
    ScopedStyleVar& operator=(ScopedStyleVar&&)      = delete;

private:
    int count_ = 0;
};

class [[nodiscard]] ScopedDisabled {
public:
    explicit ScopedDisabled(bool disabled = true) noexcept : active_(disabled) {
        if (active_) {
            ImGui::BeginDisabled(true); // vibo-ignore: RAII scope guard ctor
        }
    }

    ~ScopedDisabled() noexcept {
        if (active_) {
            ImGui::EndDisabled(); // vibo-ignore: RAII scope guard dtor
        }
    }

    ScopedDisabled(const ScopedDisabled&)            = delete;
    ScopedDisabled& operator=(const ScopedDisabled&) = delete;
    ScopedDisabled(ScopedDisabled&&)                 = delete;
    ScopedDisabled& operator=(ScopedDisabled&&)      = delete;

private:
    bool active_ = false;
};

// Dear ImGui 1.92+ 签名 PushFont(font, font_size_base_unscaled)；size=0 表示保持当前基础字号。
// 严禁把 ImGui::GetFontSize()（已缩放像素值）传给 size。
class [[nodiscard]] ScopedFont {
public:
    explicit ScopedFont(ImFont* font, float sizeBaseUnscaled = 0.0f) noexcept
        : active_(font != nullptr || sizeBaseUnscaled > 0.0f) {
        if (active_) {
            ImGui::PushFont(font, sizeBaseUnscaled); // vibo-ignore: RAII scope guard ctor
        }
    }

    ~ScopedFont() noexcept {
        if (active_) {
            ImGui::PopFont(); // vibo-ignore: RAII scope guard dtor
        }
    }

    ScopedFont(const ScopedFont&)            = delete;
    ScopedFont& operator=(const ScopedFont&) = delete;
    ScopedFont(ScopedFont&&)                 = delete;
    ScopedFont& operator=(ScopedFont&&)      = delete;

private:
    bool active_ = false;
};

class [[nodiscard]] ScopedItemWidth {
public:
    explicit ScopedItemWidth(float width) noexcept {
        ImGui::PushItemWidth(width); // vibo-ignore: RAII scope guard ctor
    }

    ~ScopedItemWidth() noexcept { ImGui::PopItemWidth(); } // vibo-ignore: RAII scope guard dtor

    ScopedItemWidth(const ScopedItemWidth&)            = delete;
    ScopedItemWidth& operator=(const ScopedItemWidth&) = delete;
    ScopedItemWidth(ScopedItemWidth&&)                 = delete;
    ScopedItemWidth& operator=(ScopedItemWidth&&)      = delete;
};

class [[nodiscard]] ScopedIndent {
public:
    explicit ScopedIndent(float indentWidth = 0.0f) noexcept : width_(indentWidth) {
        ImGui::Indent(width_); // vibo-ignore: RAII scope guard ctor
    }

    ~ScopedIndent() noexcept { ImGui::Unindent(width_); } // vibo-ignore: RAII scope guard dtor

    ScopedIndent(const ScopedIndent&)            = delete;
    ScopedIndent& operator=(const ScopedIndent&) = delete;
    ScopedIndent(ScopedIndent&&)                 = delete;
    ScopedIndent& operator=(ScopedIndent&&)      = delete;

private:
    float width_ = 0.0f;
};

} // namespace imfw::ui
