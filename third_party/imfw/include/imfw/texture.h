#pragma once

#include <imgui.h>

#include <cstdint>
#include <memory>

namespace imfw {

class Application;

enum class PixelFormat : std::uint8_t {
    Rgba8,
    Bgra8,
    Gray8,
};

struct ImageView {
    const void* data           = nullptr;
    int         width          = 0;
    int         height         = 0;
    int         rowStrideBytes = 0;
    PixelFormat format         = PixelFormat::Rgba8;
};

// Move-only DX11 动态纹理 RAII 封装；必须在 UI 线程且在 Application::Run() 期间使用。
// 公共头不暴露任何 Direct3D 类型。
class Texture {
public:
    Texture() = default;
    explicit Texture(Application& app);
    ~Texture() noexcept;

    Texture(Texture&& other) noexcept;
    Texture& operator=(Texture&& other) noexcept;

    Texture(const Texture&)            = delete;
    Texture& operator=(const Texture&) = delete;

    // 尺寸或格式变化时自动重建 GPU 纹理；内部按 Map RowPitch 逐行拷贝。
    bool Update(const ImageView& view);

    [[nodiscard]] bool         Valid() const noexcept;
    [[nodiscard]] int          Width() const noexcept;
    [[nodiscard]] int          Height() const noexcept;
    [[nodiscard]] ImTextureRef Ref() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace imfw
