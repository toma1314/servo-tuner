#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <d3d11.h>
#include <windows.h>
#include <wrl/client.h>

#include <array>
#include <chrono>
#include <mutex>
#include <string>
#include <string_view>

namespace imfw::detail {

// RAII Win32 + DirectX 11 宿主，无任何文件级全局状态。
class Win32Dx11Host {
public:
    Win32Dx11Host() = default;
    ~Win32Dx11Host() noexcept;

    Win32Dx11Host(const Win32Dx11Host&)            = delete;
    Win32Dx11Host& operator=(const Win32Dx11Host&) = delete;
    Win32Dx11Host(Win32Dx11Host&&)                 = delete;
    Win32Dx11Host& operator=(Win32Dx11Host&&)      = delete;

    bool Create(std::string_view utf8Title, int logicalWidth, int logicalHeight);
    void Destroy() noexcept;

    void ResizeIfNeeded();
    void BeginRender(const std::array<float, 4>& clearColor);
    bool Present(bool vsync); // 返回 false 表示当前窗口被遮挡（DXGI_STATUS_OCCLUDED）
    bool CaptureBackBufferPng(std::string_view utf8FilePath) const;

    void Wake() noexcept;
    void ResetCloseRequest() noexcept { closeRequested_ = false; }

    [[nodiscard]] bool ConsumeCloseRequest() noexcept {
        const bool v    = closeRequested_;
        closeRequested_ = false;
        return v;
    }

    [[nodiscard]] bool ConsumeDpiChanged(float& outScale) noexcept {
        if (!dpiChanged_) {
            return false;
        }
        dpiChanged_ = false;
        outScale    = dpiScale_;
        return true;
    }

    [[nodiscard]] bool                 IsMinimized() const noexcept { return minimized_; }
    [[nodiscard]] bool                 IsOccluded() const noexcept { return occluded_; }
    [[nodiscard]] float                DpiScale() const noexcept { return dpiScale_; }
    [[nodiscard]] HWND                 Hwnd() const noexcept { return hwnd_; }
    [[nodiscard]] ID3D11Device*        Device() const noexcept { return device_.Get(); }
    [[nodiscard]] ID3D11DeviceContext* Context() const noexcept { return context_.Get(); }

    [[nodiscard]] double SecondsSinceLastInput() const noexcept;

    static std::string ExecutableDirectoryUtf8();

private:
    bool                    CreateDeviceAndSwapChain(HWND hwnd);
    void                    CreateRenderTarget();
    void                    ReleaseRenderTarget() noexcept;
    static LRESULT CALLBACK StaticWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT                 HandleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    mutable std::mutex                             hwndMutex_;
    HWND                                           hwnd_      = nullptr;
    ATOM                                           classAtom_ = 0;
    HINSTANCE                                      hInstance_ = nullptr;
    Microsoft::WRL::ComPtr<ID3D11Device>           device_;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext>    context_;
    Microsoft::WRL::ComPtr<IDXGISwapChain>         swapChain_;
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView> rtv_;

    UINT                                  pendingWidth_   = 0;
    UINT                                  pendingHeight_  = 0;
    bool                                  minimized_      = false;
    bool                                  occluded_       = false;
    bool                                  closeRequested_ = false;
    bool                                  dpiChanged_     = false;
    float                                 dpiScale_       = 1.0f;
    std::chrono::steady_clock::time_point lastInputTime_  = std::chrono::steady_clock::now();
};

} // namespace imfw::detail
