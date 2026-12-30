#pragma once
#include "pages/app_model.h"

#include <imfw/page.h>
#include <imfw/panel_manager.h>

#include <string>
#include <vector>

namespace st {

// 顶栏：连接/使能状态、位置、停止与急停。急停在任何页面都可见。
void DrawHeader(AppModel& model);

// 写入确认弹窗：列出全部暂存项。用 ImGui::OpenPopup(kWriteConfirmId) 打开，须在同一 ID 作用域内调用。
inline constexpr const char* kWriteConfirmId = "确认写入参数###confirm_write";
void                         DrawWriteConfirm(AppModel& model);

class ConnectPage final : public imfw::Page {
public:
    explicit ConnectPage(AppModel& m) : Page("st.connect", "连接与安全", "设备"), m_(m) {}
    void OnGui() override;

private:
    void      DrawDevice();
    void      DrawLimits();
    AppModel& m_;
};

class MotionPage final : public imfw::Page {
public:
    explicit MotionPage(AppModel& m) : Page("st.motion", "运动调试", "设备"), m_(m) {}
    void OnGui() override;
    void OnLeave() override { m_.session.JogRelease(); }

private:
    void      DrawAxis();
    void      DrawMove();
    void      DrawStatus();
    AppModel& m_;
    double    target_ = 0.0;
};

class ParamPage final : public imfw::Page {
public:
    explicit ParamPage(AppModel& m) : Page("st.params", "伺服参数", "整定"), m_(m) {}
    void                          OnGui() override;
    [[nodiscard]] imfw::PageBadge Badge() const override;

private:
    void                     DrawToolbar();
    void                     DrawTable();
    AppModel&                m_;
    std::string              filter_;
    bool                     onlyStaged_  = false;
    int                      backupIndex_ = -1;
    std::vector<std::string> shownBackups_;
};

class ScopePage final : public imfw::Page {
public:
    explicit ScopePage(AppModel& m) : Page("st.scope", "示波与整定", "整定"), m_(m) {}
    void OnGui() override;

private:
    void DrawTestBar();
    void DrawCapture(float height);
    void DrawLive(float height);
    void DrawMetrics();
    void DrawGains();
    void DrawAdvice();

    AppModel&           m_;
    int                 mode_   = 0; // 0 捕获，1 实时
    std::uint64_t       fitted_ = 0;
    std::vector<Sample> baseline_; // 与本次同方向的基准曲线
    std::uint64_t       baselineKey_ = 0;
    bool                mirrored_    = false;
    std::vector<Sample> live_;
};

imfw::PageRouter& BuildWorkspace(imfw::PanelManager& panels, AppModel& model);

} // namespace st
