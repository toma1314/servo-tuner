#include "imfw/application.h"

#include "detail/settings.h"
#include "detail/shell.h"
#include "detail/task_queue.h"
#include "fonts.h"
#include "imfw/i18n.h"
#include "imfw/theme.h"
#include "imfw/ui/text.h"
#include "win32_dx11_host.h"

#include <imgui.h>
#include <imgui_impl_dx11.h>
#include <imgui_impl_win32.h>
#include <imgui_internal.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <exception>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>

namespace imfw {

struct Application::Impl final : detail::ShellDelegate {
    Impl(Application& owner, AppConfig c)
        : app(owner), config(std::move(c)), shell(config, panels, *this), currentTheme(config.theme) {}

    void                    OnMenuBar() override { app.OnMenuBar(); }
    void                    OnHeaderBar() override { app.OnHeaderBar(); }
    void                    OnStatusBar() override { app.OnStatusBar(); }
    void                    RequestClose() override { app.RequestClose(); }
    void                    SetTheme(ThemeKind kind) override { app.SetTheme(kind); }
    void                    SetLanguage(const std::string& code) override { app.SetLanguage(code); }
    [[nodiscard]] ThemeKind CurrentTheme() const noexcept override { return currentTheme; }

    Application& app;

    AppConfig             config;
    detail::Win32Dx11Host host;
    PanelManager          panels;
    detail::Shell         shell;
    detail::TaskQueue     uiQueue;
    detail::TaskQueue     anyThreadQueue;
    std::mutex            postGateMutex;
    bool                  acceptingPosts = false;

    std::atomic<bool> running{false};
    bool              quitRequested = false;
    std::thread::id   uiThreadId{};

    ThemeKind     currentTheme = ThemeKind::Dark;
    ThemePalettes palettes{};
    std::string   resolvedIniPath;
    std::string   pendingScreenshotPath;
    ImFont*       monoFont   = nullptr;
    double        deltaSec   = 1.0 / 60.0;
    std::uint64_t frameCount = 0;

    detail::SettingsTarget settingsTarget{};

    // 释放一次 Run 期间创建的全部资源；初始化只完成一部分时同样可用。
    void ReleaseSession() noexcept {
        panels.Clear();
        uiQueue.Clear();
        anyThreadQueue.Clear();
        pendingScreenshotPath.clear();
        monoFont = nullptr;
        ui::SetHeadingFont(nullptr);

        if (ImGui::GetCurrentContext() != nullptr) {
            ImGuiIO& io    = ImGui::GetIO();
            io.IniFilename = nullptr; // 避免 DestroyContext 再次自动落盘
            if (io.BackendRendererUserData != nullptr) {
                ImGui_ImplDX11_Shutdown();
            }
            if (io.BackendPlatformUserData != nullptr) {
                ImGui_ImplWin32_Shutdown();
            }
            ImGui::DestroyContext();
        }
        host.Destroy();
    }
};

Application::Application(AppConfig cfg) : impl_(std::make_unique<Impl>(*this, std::move(cfg))) {
}

Application::~Application() = default;

int Application::Run() {
    if (impl_->running.exchange(true)) {
        return 2;
    }

    impl_->uiThreadId    = std::this_thread::get_id();
    impl_->quitRequested = false;
    impl_->frameCount    = 0;

    if (!impl_->host.Create(impl_->config.title, impl_->config.width, impl_->config.height)) {
        impl_->running.store(false);
        return 1;
    }

    // 语义等同 C# 的 try/finally：任何阶段抛出异常，都先执行 OnShutdown 并释放全部资源，再向外抛出。
    std::exception_ptr error;
    bool               startupEntered = false;
    try {
        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ImGuiIO& io            = ImGui::GetIO();
        io.ConfigDpiScaleFonts = false;
        if (impl_->config.enableKeyboardNav) {
            io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
        }
#if defined(IMGUI_HAS_DOCK)
        if (impl_->config.enableDocking) {
            io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
        }
#endif

        // ImGui 不拷贝 io.IniFilename，必须由 Impl::resolvedIniPath 持有整个上下文生命周期。
        if (!impl_->config.iniPath.has_value()) {
            const std::string           dirUtf8 = detail::Win32Dx11Host::ExecutableDirectoryUtf8();
            const std::filesystem::path dir(
                std::u8string_view(reinterpret_cast<const char8_t*>(dirUtf8.data()), dirUtf8.size()));
            const std::u8string u8 = (dir / "imgui.ini").u8string();
            impl_->resolvedIniPath.assign(reinterpret_cast<const char*>(u8.data()), u8.size());
            io.IniFilename = impl_->resolvedIniPath.c_str();
        } else if (impl_->config.iniPath->empty()) {
            impl_->resolvedIniPath.clear();
            io.IniFilename = nullptr;
        } else {
            impl_->resolvedIniPath = *impl_->config.iniPath;
            io.IniFilename         = impl_->resolvedIniPath.c_str();
        }

        impl_->settingsTarget.panels      = &impl_->panels;
        impl_->settingsTarget.getTheme    = [this] { return impl_->currentTheme; };
        impl_->settingsTarget.setTheme    = [this](ThemeKind k) { SetTheme(k); };
        impl_->settingsTarget.getLanguage = [] { return ActiveLocalization().Language(); };
        impl_->settingsTarget.setLanguage = [this](const std::string& code) { SetLanguage(code); };
        detail::InstallSettingsHandler(&impl_->settingsTarget);
        ActiveLocalization().SetLanguage(impl_->config.language);

        ImGui_ImplWin32_Init(impl_->host.Hwnd());
        ImGui_ImplDX11_Init(impl_->host.Device(), impl_->host.Context());

        const detail::LoadedFonts fonts = detail::LoadWindowsFonts(
            io, impl_->config.baseFontSizePx, impl_->config.cjkFontPath, impl_->config.monoFontPath);
        impl_->monoFont = fonts.mono;
        ui::SetHeadingFont(fonts.heading);

        ApplyTheme(impl_->palettes.Of(impl_->currentTheme), impl_->host.DpiScale(),
                   impl_->config.baseFontSizePx);

        {
            std::scoped_lock lock(impl_->postGateMutex);
            impl_->acceptingPosts = true;
        }

        startupEntered = true;
        OnStartup();

        auto lastTime = std::chrono::steady_clock::now();

        while (!impl_->quitRequested) {
            if (impl_->config.idlePowerSave &&
                impl_->host.SecondsSinceLastInput() >= impl_->config.idleTimeoutSeconds) {
                const double hz     = std::max(1.0, impl_->config.idleFrameRateHz);
                const DWORD  waitMs = static_cast<DWORD>(1000.0 / hz);
                MsgWaitForMultipleObjects(0, nullptr, FALSE, waitMs, QS_ALLINPUT);
            }

            MSG msg{};
            while (PeekMessageW(&msg, nullptr, 0U, 0U, PM_REMOVE)) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
                if (msg.message == WM_QUIT) {
                    impl_->quitRequested = true;
                }
            }
            if (impl_->quitRequested) {
                break;
            }

            if (impl_->host.ConsumeCloseRequest()) {
                RequestClose();
                if (impl_->quitRequested) {
                    break;
                }
            }

            float newDpi = 1.0f;
            if (impl_->host.ConsumeDpiChanged(newDpi)) {
                Post([this, newDpi] {
                    ApplyTheme(impl_->palettes.Of(impl_->currentTheme), newDpi, impl_->config.baseFontSizePx);
                });
            }

            const auto now  = std::chrono::steady_clock::now();
            impl_->deltaSec = std::clamp(std::chrono::duration<double>(now - lastTime).count(), 0.0, 0.25);
            lastTime        = now;

            impl_->anyThreadQueue.Drain();
            OnUpdate(impl_->deltaSec);

            if (impl_->host.IsMinimized()) {
                std::this_thread::sleep_for(std::chrono::milliseconds(16));
                impl_->uiQueue.Drain();
                continue;
            }

            if (impl_->host.IsOccluded() && impl_->pendingScreenshotPath.empty()) {
                if (impl_->config.smokeFrames > 0) {
                    ++impl_->frameCount;
                    if (impl_->frameCount >= static_cast<std::uint64_t>(impl_->config.smokeFrames)) {
                        Quit();
                        break;
                    }
                }
                impl_->host.Present(impl_->config.vsync);
                if (impl_->host.IsOccluded()) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(16));
                    impl_->uiQueue.Drain();
                    continue;
                }
            }

            impl_->host.ResizeIfNeeded();

            ImGui_ImplDX11_NewFrame();
            ImGui_ImplWin32_NewFrame();
            ImGui::NewFrame();

            impl_->shell.Draw();
            impl_->panels.RenderAll();
            OnGui();

            ImGui::Render();
            const ImVec4               bg         = ActiveTokens().bgBase;
            const std::array<float, 4> clearColor = {bg.x, bg.y, bg.z, bg.w};
            impl_->host.BeginRender(clearColor);
            ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
            if (!impl_->pendingScreenshotPath.empty()) {
                const std::string shotPath = std::move(impl_->pendingScreenshotPath);
                impl_->pendingScreenshotPath.clear();
                impl_->host.CaptureBackBufferPng(shotPath);
            }
            impl_->host.Present(impl_->config.vsync);

            impl_->uiQueue.Drain();
            ++impl_->frameCount;

            if (impl_->config.smokeFrames > 0 &&
                impl_->frameCount >= static_cast<std::uint64_t>(impl_->config.smokeFrames)) {
                Quit();
            }
        }

        // 仅正常退出时落盘（WriteAll 依赖 Panel 存活）；异常现场的状态不写入配置。
        ImGuiIO& finalIo = ImGui::GetIO();
        if (finalIo.IniFilename != nullptr) {
            ImGui::SaveIniSettingsToDisk(finalIo.IniFilename);
        }
    } catch (...) {
        error = std::current_exception();
    }

    // 严格关闭顺序：停止接收跨线程投递 → OnShutdown → 释放 Panel/Texture → 销毁上下文与宿主。
    {
        std::scoped_lock lock(impl_->postGateMutex);
        impl_->acceptingPosts = false;
    }

    if (startupEntered) {
        try {
            OnShutdown();
        } catch (...) {
            if (!error) {
                error = std::current_exception();
            }
        }
    }
    impl_->ReleaseSession();
    impl_->running.store(false);

    if (error) {
        std::rethrow_exception(error);
    }
    return 0;
}

void Application::RequestClose() {
    if (OnCloseRequested()) {
        Quit();
    }
}

void Application::Quit() noexcept {
    impl_->quitRequested = true;
}

void Application::Post(std::function<void()> fn) {
    IM_ASSERT(!impl_->running.load() || std::this_thread::get_id() == impl_->uiThreadId);
    impl_->uiQueue.Push(std::move(fn));
}

bool Application::PostFromAnyThread(std::function<void()> fn) {
    if (!fn) {
        return false;
    }
    std::scoped_lock lock(impl_->postGateMutex);
    if (!impl_->acceptingPosts) {
        return false;
    }
    impl_->anyThreadQueue.Push(std::move(fn));
    impl_->host.Wake();
    return true;
}

PanelManager& Application::Panels() noexcept {
    return impl_->panels;
}

void Application::SetPalettes(const ThemePalettes& palettes) {
    impl_->palettes = palettes;
    if (impl_->running.load()) {
        Post([this] {
            ApplyTheme(impl_->palettes.Of(impl_->currentTheme), impl_->host.DpiScale(),
                       impl_->config.baseFontSizePx);
        });
    }
}

void Application::SetTheme(ThemeKind kind) {
    Post([this, kind] {
        impl_->currentTheme = kind;
        ApplyTheme(impl_->palettes.Of(kind), impl_->host.DpiScale(), impl_->config.baseFontSizePx);
        if (ImGui::GetCurrentContext() != nullptr) {
            ImGui::MarkIniSettingsDirty();
        }
    });
}

void Application::SetLanguage(std::string code) {
    if (!impl_->running.load()) {
        impl_->config.language = std::move(code);
        return;
    }
    Post([code = std::move(code)] {
        if (ActiveLocalization().SetLanguage(code) && ImGui::GetCurrentContext() != nullptr) {
            ImGui::MarkIniSettingsDirty();
        }
    });
}

ThemeKind Application::CurrentTheme() const noexcept {
    return impl_->currentTheme;
}

float Application::DpiScale() const noexcept {
    return impl_->host.DpiScale();
}

ImFont* Application::MonoFont() const noexcept {
    return impl_->monoFont;
}

double Application::DeltaSeconds() const noexcept {
    return impl_->deltaSec;
}

std::uint64_t Application::FrameCount() const noexcept {
    return impl_->frameCount;
}

const AppConfig& Application::Config() const noexcept {
    return impl_->config;
}

void Application::RequestScreenshot(std::string utf8PngPath) {
    impl_->pendingScreenshotPath = std::move(utf8PngPath);
}

void* Application::NativeWindowHandle() const noexcept {
    return impl_->host.Hwnd();
}

void* Application::NativeDevice() const noexcept {
    return impl_->host.Device();
}

void* Application::NativeDeviceContext() const noexcept {
    return impl_->host.Context();
}

} // namespace imfw
