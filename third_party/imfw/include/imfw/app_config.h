#pragma once

#include <cstdint>
#include <optional>
#include <string>

namespace imfw {

enum class ThemeKind : std::uint8_t {
    Dark,
    Light,
};

struct AppConfig {
    std::string                title              = "imfw Application"; // UTF-8，内部转宽字符
    int                        width              = 1280;               // 逻辑宽度，创建时乘主屏 DPI
    int                        height             = 800;                // 逻辑高度，创建时乘主屏 DPI
    bool                       vsync              = true;
    bool                       idlePowerSave      = false;
    double                     idleTimeoutSeconds = 2.0;
    double                     idleFrameRateHz    = 10.0;
    bool                       enableDocking      = true;
    bool                       enableKeyboardNav  = true;
    bool                       showMainMenuBar    = true;
    float                      headerBarHeightEm  = 0.0f; // >0 时启用顶部固定总控栏（方案 A 推荐 3.5f）
    float                      statusBarHeightEm  = 0.0f; // >0 时启用底部单行状态栏（方案 A 推荐 1.75f）
    std::optional<std::string> iniPath            = std::nullopt; // nullopt=<exe目录>/imgui.ini；""=不保存
    ThemeKind                  theme              = ThemeKind::Dark;
    std::string                language           = "zh-CN"; // 启动语言；imgui.ini 中保存的选择优先
    float                      baseFontSizePx     = 16.0f;
    std::string                cjkFontPath;     // 空=C:\Windows\Fonts\msyh.ttc
    std::string                monoFontPath;    // 空=C:\Windows\Fonts\consola.ttf
    int                        smokeFrames = 0; // >0：跑满 N 帧后 Quit()
};

} // namespace imfw
