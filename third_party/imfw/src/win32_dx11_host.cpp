#include "win32_dx11_host.h"

#include <wincodec.h>

#include <imgui.h>
#include <imgui_impl_win32.h>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <vector>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace imfw::detail {

namespace {

constexpr wchar_t kWindowClassName[] = L"ImfwMainWindowClass";

std::wstring Utf8ToWide(std::string_view utf8) {
    if (utf8.empty()) {
        return {};
    }
    const int needed = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (needed <= 0) {
        return L"imfw Application";
    }
    std::wstring wide(static_cast<std::size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), wide.data(), needed);
    return wide;
}

bool IsInputMessage(UINT msg) noexcept {
    if (msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST) {
        return true;
    }
    if (msg >= WM_KEYFIRST && msg <= WM_KEYLAST) {
        return true;
    }
    return msg == WM_TOUCH || msg == WM_POINTERDOWN || msg == WM_POINTERUPDATE || msg == WM_ACTIVATE;
}

} // namespace

Win32Dx11Host::~Win32Dx11Host() noexcept {
    Destroy();
}

std::string Win32Dx11Host::ExecutableDirectoryUtf8() {
    std::array<wchar_t, MAX_PATH> buffer{};
    const DWORD len = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    if (len == 0 || len >= buffer.size()) {
        return ".";
    }
    const std::filesystem::path dir = std::filesystem::path(buffer.data()).parent_path();
    const std::u8string         u8  = dir.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

bool Win32Dx11Host::Create(std::string_view utf8Title, int logicalWidth, int logicalHeight) {
    Destroy();

    ImGui_ImplWin32_EnableDpiAwareness();

    const HMONITOR primaryMonitor = MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
    dpiScale_                     = std::max(1.0f, ImGui_ImplWin32_GetDpiScaleForMonitor(primaryMonitor));

    hInstance_ = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{};
    wc.cbSize        = sizeof(WNDCLASSEXW);
    wc.style         = CS_CLASSDC;
    wc.lpfnWndProc   = StaticWndProc;
    wc.hInstance     = hInstance_;
    wc.hCursor       = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kWindowClassName;

    classAtom_ = RegisterClassExW(&wc);
    if (classAtom_ == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return false;
    }

    const int physWidth  = static_cast<int>(static_cast<float>(std::max(320, logicalWidth)) * dpiScale_);
    const int physHeight = static_cast<int>(static_cast<float>(std::max(240, logicalHeight)) * dpiScale_);
    const std::wstring wideTitle = Utf8ToWide(utf8Title);

    HWND created = CreateWindowExW(0, kWindowClassName, wideTitle.c_str(), WS_OVERLAPPEDWINDOW, CW_USEDEFAULT,
                                   CW_USEDEFAULT, physWidth, physHeight, nullptr, nullptr, hInstance_, this);

    if (created == nullptr) {
        Destroy();
        return false;
    }

    {
        std::scoped_lock lock(hwndMutex_);
        hwnd_ = created;
    }

    if (!CreateDeviceAndSwapChain(created)) {
        Destroy();
        return false;
    }

    lastInputTime_ = std::chrono::steady_clock::now();
    ShowWindow(created, SW_SHOWDEFAULT);
    UpdateWindow(created);
    return true;
}

void Win32Dx11Host::Destroy() noexcept {
    HWND toDestroy = nullptr;
    {
        std::scoped_lock lock(hwndMutex_);
        toDestroy = hwnd_;
        hwnd_     = nullptr;
    }

    if (toDestroy != nullptr) {
        SetWindowLongPtrW(toDestroy, GWLP_USERDATA, 0);
        DestroyWindow(toDestroy);
    }

    ReleaseRenderTarget();
    swapChain_.Reset();
    context_.Reset();
    device_.Reset();

    if (classAtom_ != 0 && hInstance_ != nullptr) {
        UnregisterClassW(kWindowClassName, hInstance_);
        classAtom_ = 0;
    }
    hInstance_ = nullptr;
}

bool Win32Dx11Host::CreateDeviceAndSwapChain(HWND hwnd) {
    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount                        = 2;
    sd.BufferDesc.Format                  = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferDesc.RefreshRate.Numerator   = 60;
    sd.BufferDesc.RefreshRate.Denominator = 1;
    sd.BufferUsage                        = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow                       = hwnd;
    sd.SampleDesc.Count                   = 1;
    sd.Windowed                           = TRUE;
    sd.SwapEffect                         = DXGI_SWAP_EFFECT_FLIP_DISCARD;

    UINT createFlags = 0;
#if defined(IMFW_D3D_DEBUG)
    createFlags |= D3D11_CREATE_DEVICE_DEBUG;
#endif

    const std::array<D3D_FEATURE_LEVEL, 2> levels        = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0};
    D3D_FEATURE_LEVEL                      selectedLevel = D3D_FEATURE_LEVEL_11_0;

    HRESULT hr = D3D11CreateDeviceAndSwapChain(
        nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, createFlags, levels.data(),
        static_cast<UINT>(levels.size()), D3D11_SDK_VERSION, &sd, swapChain_.ReleaseAndGetAddressOf(),
        device_.ReleaseAndGetAddressOf(), &selectedLevel, context_.ReleaseAndGetAddressOf());

    if (FAILED(hr)) {
        hr = D3D11CreateDeviceAndSwapChain(
            nullptr, D3D_DRIVER_TYPE_WARP, nullptr, createFlags, levels.data(),
            static_cast<UINT>(levels.size()), D3D11_SDK_VERSION, &sd, swapChain_.ReleaseAndGetAddressOf(),
            device_.ReleaseAndGetAddressOf(), &selectedLevel, context_.ReleaseAndGetAddressOf());
    }

    if (FAILED(hr)) {
        return false;
    }

    CreateRenderTarget();
    return rtv_ != nullptr;
}

void Win32Dx11Host::CreateRenderTarget() {
    Microsoft::WRL::ComPtr<ID3D11Texture2D> backBuffer;
    if (SUCCEEDED(swapChain_->GetBuffer(0, IID_PPV_ARGS(backBuffer.GetAddressOf()))) && backBuffer != nullptr) {
        device_->CreateRenderTargetView(backBuffer.Get(), nullptr, rtv_.ReleaseAndGetAddressOf());
    }
}

void Win32Dx11Host::ReleaseRenderTarget() noexcept {
    rtv_.Reset();
}

void Win32Dx11Host::ResizeIfNeeded() {
    if (pendingWidth_ == 0 || pendingHeight_ == 0 || swapChain_ == nullptr) {
        return;
    }
    ReleaseRenderTarget();
    swapChain_->ResizeBuffers(0, pendingWidth_, pendingHeight_, DXGI_FORMAT_UNKNOWN, 0);
    pendingWidth_  = 0;
    pendingHeight_ = 0;
    CreateRenderTarget();
}

void Win32Dx11Host::BeginRender(const std::array<float, 4>& clearColor) {
    ID3D11RenderTargetView* target = rtv_.Get();
    context_->OMSetRenderTargets(1, &target, nullptr);
    context_->ClearRenderTargetView(target, clearColor.data());
}

bool Win32Dx11Host::Present(bool vsync) {
    const UINT    flags = occluded_ ? DXGI_PRESENT_TEST : 0U;
    const HRESULT hr    = swapChain_->Present(vsync ? 1U : 0U, flags);
    occluded_           = (hr == DXGI_STATUS_OCCLUDED);
    return !occluded_;
}

bool Win32Dx11Host::CaptureBackBufferPng(std::string_view utf8FilePath) const {
    if (swapChain_ == nullptr || device_ == nullptr || context_ == nullptr || utf8FilePath.empty()) {
        return false;
    }

    Microsoft::WRL::ComPtr<ID3D11Texture2D> backBuffer;
    if (FAILED(swapChain_->GetBuffer(0, IID_PPV_ARGS(backBuffer.GetAddressOf()))) || backBuffer == nullptr) {
        return false;
    }

    D3D11_TEXTURE2D_DESC desc{};
    backBuffer->GetDesc(&desc);
    if (desc.Width == 0 || desc.Height == 0) {
        return false;
    }

    D3D11_TEXTURE2D_DESC stagingDesc{};
    stagingDesc.Width            = desc.Width;
    stagingDesc.Height           = desc.Height;
    stagingDesc.MipLevels        = 1;
    stagingDesc.ArraySize        = 1;
    stagingDesc.Format           = desc.Format;
    stagingDesc.SampleDesc.Count = 1;
    stagingDesc.Usage            = D3D11_USAGE_STAGING;
    stagingDesc.BindFlags        = 0;
    stagingDesc.CPUAccessFlags   = D3D11_CPU_ACCESS_READ;

    Microsoft::WRL::ComPtr<ID3D11Texture2D> staging;
    if (FAILED(device_->CreateTexture2D(&stagingDesc, nullptr, staging.GetAddressOf())) || staging == nullptr) {
        return false;
    }

    context_->CopyResource(staging.Get(), backBuffer.Get());

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(context_->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)) || mapped.pData == nullptr) {
        return false;
    }

    const UINT                w        = desc.Width;
    const UINT                h        = desc.Height;
    const std::size_t         dstPitch = static_cast<std::size_t>(w) * 4u;
    std::vector<std::uint8_t> bgra(dstPitch * static_cast<std::size_t>(h));

    const bool isBgra =
        (desc.Format == DXGI_FORMAT_B8G8R8A8_UNORM || desc.Format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB);
    const auto* srcBase = static_cast<const std::uint8_t*>(mapped.pData);
    for (UINT y = 0; y < h; ++y) {
        const std::uint8_t* srcRow =
            srcBase + static_cast<std::size_t>(y) * static_cast<std::size_t>(mapped.RowPitch);
        std::uint8_t* dstRow = bgra.data() + static_cast<std::size_t>(y) * dstPitch;
        for (UINT x = 0; x < w; ++x) {
            const std::size_t off = static_cast<std::size_t>(x) * 4u;
            if (isBgra) {
                dstRow[off + 0] = srcRow[off + 0];
                dstRow[off + 1] = srcRow[off + 1];
                dstRow[off + 2] = srcRow[off + 2];
                dstRow[off + 3] = 255u;
            } else {
                dstRow[off + 0] = srcRow[off + 2];
                dstRow[off + 1] = srcRow[off + 1];
                dstRow[off + 2] = srcRow[off + 0];
                dstRow[off + 3] = 255u;
            }
        }
    }

    context_->Unmap(staging.Get(), 0);

    const std::wstring          widePath = Utf8ToWide(utf8FilePath);
    const std::filesystem::path fsPath(widePath);
    if (fsPath.has_parent_path()) {
        std::error_code ec;
        std::filesystem::create_directories(fsPath.parent_path(), ec);
    }

    const HRESULT hrCo       = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool    needUninit = (hrCo == S_OK || hrCo == S_FALSE);
    bool          ok         = false;

    {
        Microsoft::WRL::ComPtr<IWICImagingFactory>    factory;
        Microsoft::WRL::ComPtr<IWICStream>            stream;
        Microsoft::WRL::ComPtr<IWICBitmapEncoder>     encoder;
        Microsoft::WRL::ComPtr<IWICBitmapFrameEncode> frame;

        if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                       IID_PPV_ARGS(factory.GetAddressOf()))) &&
            SUCCEEDED(factory->CreateStream(stream.GetAddressOf())) &&
            SUCCEEDED(stream->InitializeFromFilename(widePath.c_str(), GENERIC_WRITE)) &&
            SUCCEEDED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, encoder.GetAddressOf())) &&
            SUCCEEDED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) &&
            SUCCEEDED(encoder->CreateNewFrame(frame.GetAddressOf(), nullptr)) &&
            SUCCEEDED(frame->Initialize(nullptr)) && SUCCEEDED(frame->SetSize(w, h))) {
            WICPixelFormatGUID pf = GUID_WICPixelFormat32bppBGRA;
            if (SUCCEEDED(frame->SetPixelFormat(&pf)) &&
                SUCCEEDED(frame->WritePixels(h, static_cast<UINT>(dstPitch), static_cast<UINT>(bgra.size()),
                                             bgra.data())) &&
                SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit())) {
                ok = true;
            }
        }
    }

    if (needUninit) {
        CoUninitialize();
    }
    return ok;
}

void Win32Dx11Host::Wake() noexcept {
    std::scoped_lock lock(hwndMutex_);
    if (hwnd_ != nullptr) {
        PostMessageW(hwnd_, WM_NULL, 0, 0);
    }
}

double Win32Dx11Host::SecondsSinceLastInput() const noexcept {
    const auto now = std::chrono::steady_clock::now();
    return std::chrono::duration<double>(now - lastInputTime_).count();
}

LRESULT CALLBACK Win32Dx11Host::StaticWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_NCCREATE) {
        const auto* cs   = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        auto*       host = static_cast<Win32Dx11Host*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(host));
    }
    auto* host = reinterpret_cast<Win32Dx11Host*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (host != nullptr) {
        return host->HandleMessage(hwnd, msg, wParam, lParam);
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT Win32Dx11Host::HandleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (IsInputMessage(msg)) {
        lastInputTime_ = std::chrono::steady_clock::now();
    }

    if (ImGui_ImplWin32_WndProcHandler(hwnd, msg, wParam, lParam)) {
        return TRUE;
    }

    switch (msg) {
    case WM_SIZE:
        if (wParam == SIZE_MINIMIZED) {
            minimized_ = true;
        } else {
            minimized_     = false;
            pendingWidth_  = LOWORD(lParam);
            pendingHeight_ = HIWORD(lParam);
        }
        return 0;
    case WM_DPICHANGED: {
        const UINT newDpi = HIWORD(wParam);
        dpiScale_         = static_cast<float>(newDpi) / 96.0f;
        dpiChanged_       = true;
        if (const auto* suggested = reinterpret_cast<const RECT*>(lParam); suggested != nullptr) {
            SetWindowPos(hwnd, nullptr, suggested->left, suggested->top, suggested->right - suggested->left,
                         suggested->bottom - suggested->top, SWP_NOZORDER | SWP_NOACTIVATE);
        }
        return 0;
    }
    case WM_SYSCOMMAND:
        if ((wParam & 0xFFF0) == SC_KEYMENU) {
            return 0;
        }
        break;
    case WM_CLOSE:
        closeRequested_ = true;
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace imfw::detail
