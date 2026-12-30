#include "imfw/texture.h"

#include "detail/pixel_copy.h"
#include "imfw/application.h"

#include <d3d11.h>
#include <wrl/client.h>

#include <cstdint>

namespace imfw {

namespace {

DXGI_FORMAT ToDxgiFormat(PixelFormat fmt) noexcept {
    switch (fmt) {
    case PixelFormat::Bgra8:
        return DXGI_FORMAT_B8G8R8A8_UNORM;
    case PixelFormat::Rgba8:
    case PixelFormat::Gray8:
    default:
        return DXGI_FORMAT_R8G8B8A8_UNORM;
    }
}

std::size_t BytesPerPixel(PixelFormat fmt) noexcept {
    return fmt == PixelFormat::Gray8 ? 1u : 4u;
}

} // namespace

struct Texture::Impl {
    Microsoft::WRL::ComPtr<ID3D11Device>             device;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext>      context;
    Microsoft::WRL::ComPtr<ID3D11Texture2D>          texture;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv;
    int                                              width  = 0;
    int                                              height = 0;
    PixelFormat                                      format = PixelFormat::Rgba8;

    bool Recreate(int w, int h, PixelFormat fmt) {
        srv.Reset();
        texture.Reset();
        if (device == nullptr || w <= 0 || h <= 0) {
            return false;
        }

        const DXGI_FORMAT dxgiFmt = ToDxgiFormat(fmt);

        D3D11_TEXTURE2D_DESC desc{};
        desc.Width            = static_cast<UINT>(w);
        desc.Height           = static_cast<UINT>(h);
        desc.MipLevels        = 1;
        desc.ArraySize        = 1;
        desc.Format           = dxgiFmt;
        desc.SampleDesc.Count = 1;
        desc.Usage            = D3D11_USAGE_DYNAMIC;
        desc.BindFlags        = D3D11_BIND_SHADER_RESOURCE;
        desc.CPUAccessFlags   = D3D11_CPU_ACCESS_WRITE;

        if (FAILED(device->CreateTexture2D(&desc, nullptr, texture.ReleaseAndGetAddressOf()))) {
            return false;
        }

        D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc{};
        srvDesc.Format              = dxgiFmt;
        srvDesc.ViewDimension       = D3D11_SRV_DIMENSION_TEXTURE2D;
        srvDesc.Texture2D.MipLevels = 1;

        if (FAILED(device->CreateShaderResourceView(texture.Get(), &srvDesc, srv.ReleaseAndGetAddressOf()))) {
            texture.Reset();
            return false;
        }

        width  = w;
        height = h;
        format = fmt;
        return true;
    }
};

Texture::Texture(Application& app) : impl_(std::make_unique<Impl>()) {
    impl_->device  = static_cast<ID3D11Device*>(app.NativeDevice());
    impl_->context = static_cast<ID3D11DeviceContext*>(app.NativeDeviceContext());
}

Texture::~Texture() noexcept                          = default;
Texture::Texture(Texture&& other) noexcept            = default;
Texture& Texture::operator=(Texture&& other) noexcept = default;

bool Texture::Update(const ImageView& view) {
    if (!impl_ || impl_->device == nullptr || impl_->context == nullptr) {
        return false;
    }
    if (view.data == nullptr || view.width <= 0 || view.height <= 0 || view.rowStrideBytes <= 0) {
        return false;
    }

    if (impl_->srv == nullptr || impl_->width != view.width || impl_->height != view.height ||
        impl_->format != view.format) {
        if (!impl_->Recreate(view.width, view.height, view.format)) {
            return false;
        }
    }

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(impl_->context->Map(impl_->texture.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        return false;
    }

    const auto* srcBytes = static_cast<const std::uint8_t*>(view.data);
    auto*       dstBytes = static_cast<std::uint8_t*>(mapped.pData);

    if (view.format == PixelFormat::Gray8) {
        detail::ExpandGray8ToRgba8(srcBytes, static_cast<std::size_t>(view.rowStrideBytes), dstBytes,
                                   static_cast<std::size_t>(mapped.RowPitch), view.width, view.height);
    } else {
        const std::size_t rowBytes = static_cast<std::size_t>(view.width) * BytesPerPixel(view.format);
        detail::CopyRows(srcBytes, static_cast<std::size_t>(view.rowStrideBytes), dstBytes,
                         static_cast<std::size_t>(mapped.RowPitch), rowBytes, view.height);
    }

    impl_->context->Unmap(impl_->texture.Get(), 0);
    return true;
}

bool Texture::Valid() const noexcept {
    return impl_ && impl_->srv != nullptr;
}

int Texture::Width() const noexcept {
    return impl_ ? impl_->width : 0;
}

int Texture::Height() const noexcept {
    return impl_ ? impl_->height : 0;
}

ImTextureRef Texture::Ref() const noexcept {
    if (!impl_ || impl_->srv == nullptr) {
        return ImTextureRef(ImTextureID_Invalid);
    }
    const auto id = static_cast<ImTextureID>(reinterpret_cast<std::uintptr_t>(impl_->srv.Get()));
    return ImTextureRef(id);
}

} // namespace imfw
