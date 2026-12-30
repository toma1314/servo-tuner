#pragma once

#include "imfw/app_config.h"
#include "imfw/panel_manager.h"
#include "imfw/theme.h"

#include <imgui.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace imfw {

// 继承式应用宿主基类：class MyApp : public imfw::Application { ... };
// 构造函数内禁止调用虚函数；所有生命周期钩子均在 Run() 内按严格顺序触发。
class Application {
public:
    explicit Application(AppConfig cfg = {});
    virtual ~Application();

    Application(const Application&)            = delete;
    Application& operator=(const Application&) = delete;
    Application(Application&&)                 = delete;
    Application& operator=(Application&&)      = delete;

    // 返回值：0 正常退出；1 宿主/设备初始化失败；2 重入。
    // 任一回调抛出异常时，Run 仍会调用 OnShutdown 并释放全部资源，然后原样抛出；
    // 因此 OnShutdown 必须能处理 OnStartup 只完成一部分的情况。
    int  Run();
    void RequestClose();
    void Quit() noexcept;

    // UI 线程专用延迟执行队列（当前帧结束后统一执行）。
    void Post(std::function<void()> fn);
    // 任意线程安全投递，自动唤醒消息循环；关闭阶段返回 false 并丢弃。
    bool PostFromAnyThread(std::function<void()> fn);

    [[nodiscard]] PanelManager& Panels() noexcept;
    // 替换深/浅两套配色与度量；Run() 前或 UI 线程调用，切主题与 DPI 变化后依然生效。
    void                    SetPalettes(const ThemePalettes& palettes);
    void                    SetTheme(ThemeKind kind);
    [[nodiscard]] ThemeKind CurrentTheme() const noexcept;
    // 切换界面语言（见 imfw/i18n.h）；自定义语言请先注册到 ActiveLocalization()。
    void                           SetLanguage(std::string code);
    [[nodiscard]] float            DpiScale() const noexcept;
    [[nodiscard]] ImFont*          MonoFont() const noexcept;
    [[nodiscard]] double           DeltaSeconds() const noexcept;
    [[nodiscard]] std::uint64_t    FrameCount() const noexcept;
    [[nodiscard]] const AppConfig& Config() const noexcept;

    // 在下一帧 RenderDrawData 完成后、Present 之前无损抓取后备缓冲并保存为 PNG（UI 线程）。
    void RequestScreenshot(std::string utf8PngPath);

    // 高级逃生口：仅用于集成 DX11 互操作或原生对话框，勿跨线程或越界持有。
    [[nodiscard]] void* NativeWindowHandle() const noexcept;
    [[nodiscard]] void* NativeDevice() const noexcept;
    [[nodiscard]] void* NativeDeviceContext() const noexcept;

protected:
    virtual void OnStartup() {}
    virtual void OnUpdate([[maybe_unused]] double dt) {}
    virtual void OnMenuBar() {}
    virtual void OnHeaderBar() {}
    virtual void OnStatusBar() {}
    virtual void OnGui() {}
    virtual bool OnCloseRequested() { return true; }
    virtual void OnShutdown() {}

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace imfw
