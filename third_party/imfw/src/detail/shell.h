#pragma once

#include "imfw/app_config.h"

#include <imgui.h>

#include <string>

namespace imfw {
class PanelManager;
}

namespace imfw::detail {

// 壳层对宿主的唯一依赖（类似 C# 中的 IShellHost），使布局逻辑可脱离 Win32/DX11 无头测试。
class ShellDelegate {
public:
    virtual void                    OnMenuBar()                          = 0;
    virtual void                    OnHeaderBar()                        = 0;
    virtual void                    OnStatusBar()                        = 0;
    virtual void                    RequestClose()                       = 0;
    virtual void                    SetTheme(ThemeKind kind)             = 0;
    virtual void                    SetLanguage(const std::string& code) = 0;
    [[nodiscard]] virtual ThemeKind CurrentTheme() const noexcept        = 0;

protected:
    ~ShellDelegate() = default;
};

// 应用外壳布局：主菜单栏 + 顶栏 / DockSpace / 底状态栏。须在 NewFrame() 与 Render() 之间调用。
class Shell {
public:
    // config / panels / delegate 的生命周期必须覆盖 Shell。
    Shell(const AppConfig& config, PanelManager& panels, ShellDelegate& delegate) noexcept
        : config_(config), panels_(panels), delegate_(delegate) {}

    void Draw();

private:
    void DrawMainMenuBar();
    void DrawWorkspace();
    void BuildDockSpaceInRegion(ImVec2 dockSize);

    const AppConfig& config_;
    PanelManager&    panels_;
    ShellDelegate&   delegate_;
    bool             resetLayoutPending_ = false;
};

} // namespace imfw::detail
