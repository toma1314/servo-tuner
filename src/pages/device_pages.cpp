#include "pages/page_util.h"
#include "pages/pages.h"

#include <imfw/log_panel.h>

#include <algorithm>
#include <array>

namespace st {

using imfw::ui::ButtonVariant;
using imfw::ui::Em;
using imfw::ui::ScopedDisabled;
using imfw::ui::Status;

namespace {

const char* ActivityText(const AppModel& m) {
    switch (m.snap.activity) {
    case Activity::Disconnected:
        return m.connecting ? "连接中" : "未连接";
    case Activity::Idle:
        return "空闲";
    case Activity::Moving:
        return "定位中";
    case Activity::Cycling:
        return "往复中";
    case Activity::Jogging:
        return "点动中";
    case Activity::Parameters:
        return "读参数";
    }
    return "";
}

void Lamp(const char* label, bool on, Status onStatus) {
    imfw::ui::StatusBadge(on ? onStatus : Status::Offline, label);
}

} // namespace

void DrawHeader(AppModel& m) {
    const Snapshot& s      = m.snap;
    const float     availH = ImGui::GetContentRegionAvail().y;
    const float     frameH = ImGui::GetFrameHeight();
    if (availH > frameH) {
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + std::floor((availH - frameH) * 0.5f));
    }
    if (!m.Connected()) {
        imfw::ui::StatusPill(Status::Offline, ActivityText(m));
    } else {
        imfw::ui::StatusPill(s.status.online ? Status::Ok : Status::Alarm, s.info.name.c_str());
        ImGui::SameLine();
        if (s.estopLatched) {
            imfw::ui::StatusPill(Status::Alarm, "急停锁定");
        } else if (s.status.fault) {
            imfw::ui::StatusPill(Status::Alarm, "驱动器报警");
        } else {
            imfw::ui::StatusPill(s.status.enabled ? Status::Warning : Status::Offline,
                                 s.status.enabled ? "已使能" : "未使能");
        }
        ImGui::SameLine();
        imfw::ui::StatusPill(s.activity == Activity::Idle ? Status::Info : Status::Warning, ActivityText(m));
        ImGui::SameLine(0.0f, Em(1.5f));
        ImGui::AlignTextToFramePadding();
        ImGui::Text("位置 %s   速度 %s   转矩 %s", Fmt(s.latest.actPos, 3, "mm").c_str(),
                    Fmt(s.latest.actVel, 1, "mm/s").c_str(), Fmt(s.latest.torquePct, 0, "%").c_str());
    }
    const float stopW  = Em(6.0f);
    const float estopW = Em(9.0f);
    const float right = ImGui::GetWindowContentRegionMax().x - stopW - estopW - ImGui::GetStyle().ItemSpacing.x;
    ImGui::SameLine();
    ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), right));
    if (imfw::ui::Button("停止", ButtonVariant::Warning, ImVec2(stopW, 0.0f))) {
        m.session.Stop();
    }
    Tooltip("按最大减速度受控停止，保持使能");
    ImGui::SameLine();
    // 急停永不禁用：即使界面认为未连接，也允许用户按下。
    if (imfw::ui::Button("急停 (F12)", ButtonVariant::Danger, ImVec2(estopW, 0.0f)) ||
        ImGui::IsKeyPressed(ImGuiKey_F12, false)) {
        m.session.EmergencyStop();
    }
    Tooltip("立即停止并断使能。软件急停不能代替硬件急停回路。");
}

void ConnectPage::OnGui() {
    const int cols = ImGui::GetContentRegionAvail().x < Em(60.0f) ? 1 : 2;
    if (ImGui::BeginTable("connect_grid", cols, ImGuiTableFlags_SizingStretchSame)) {
        ImGui::TableNextColumn();
        DrawDevice();
        ImGui::TableNextColumn();
        DrawLimits();
        ImGui::EndTable();
    }
}

void ConnectPage::DrawDevice() {
    const imfw::ui::Card card("device", ImVec2(0, 0), true);
    if (!card) {
        return;
    }
    CardTitle("设备");
    ConnectForm& f      = m_.form;
    const bool   locked = m_.Connected() || m_.connecting;
    {
        const ScopedDisabled   lock(locked);
        imfw::ui::PropertyGrid grid("device_grid");
        if (grid) {
            grid.Row("驱动");
            const std::array names{"仿真轴", "恒昱 PCI400"};
            int              index = static_cast<int>(f.driver);
            if (imfw::ui::SegmentedControl("##driver", index, names)) {
                f.driver = static_cast<DriverKind>(index);
            }
            grid.Row("参数目录", "伺服厂商参数表，来自程序目录下 catalogs/*.json");
            std::vector<std::string> titles;
            for (const ParamCatalog& c : m_.catalogs) {
                titles.push_back(c.title);
            }
            int catalog = static_cast<int>(f.catalogIndex);
            if (imfw::ui::ComboBox("##catalog", catalog, titles)) {
                f.catalogIndex = static_cast<std::size_t>(catalog);
            }
            if (f.driver == DriverKind::Pci400) {
                const auto word = [&](const char* label, const char* id, std::uint16_t& v, const char* help) {
                    grid.Row(label, help);
                    int out = v;
                    if (imfw::ui::NumberField<int>(id, v, out, {0, 65535, 0, nullptr, nullptr}) ==
                        imfw::ui::EditState::Committed) {
                        v = static_cast<std::uint16_t>(out);
                    }
                };
                word("卡号", "##card", f.pci400.card, nullptr);
                word("端口号", "##port", f.pci400.port, "厂商默认 2");
                word("从站号", "##slave", f.pci400.slave, "从 1001 开始");
                word("轴号", "##axis", f.pci400.axis, nullptr);
                word("PDO 类型", "##pdo", f.pci400.pdoType, "松下 A6BE 用 4（含 0x6077 转矩）；0 = 不设置");
                grid.Row("每转指令脉冲", "已计入电子齿轮比后的上位机指令脉冲数");
                if (EditNumber("##ppr", f.countsPerRev, "p/r", 1.0, 1e9, "%.0f")) {
                    f.scaleVerified = false;
                }
                grid.Row("导程");
                if (EditNumber("##lead", f.unitsPerRev, "mm/r", 0.001, 10000.0)) {
                    f.scaleVerified = false;
                }
                grid.Row("EMG 已接线", "板卡 EMG 输入为常闭急停回路。未接线时须关闭，此时没有板卡级硬件急停。");
                imfw::ui::Toggle("##emg", f.pci400.emgWired);
                grid.Row("当量已核实",
                         "用百分表等实测过移动量与设定一致。未勾选时只能监视和读写参数，不能使能。");
                imfw::ui::CheckBox("##verified", f.scaleVerified);
            }
        }
    }
    if (f.driver == DriverKind::Pci400) {
        char buf[128];
        std::snprintf(buf, sizeof(buf), "当量 %.3f 脉冲/mm，板卡脉冲上限对应最高 %.1f mm/s", m_.CountsPerUnit(),
                      9.5e6 / m_.CountsPerUnit());
        WrappedMuted(buf);
        if (m_.limits.maxVelocity > 9.5e6 / m_.CountsPerUnit()) {
            imfw::ui::StatusBadge(Status::Warning, "最高速度超出脉冲上限，需要时请调整电子齿轮比");
        }
        if (!f.pci400.emgWired) {
            imfw::ui::StatusBadge(Status::Warning, "板卡硬件急停已旁路");
        }
    }
    ImGui::Spacing();
    if (m_.Connected()) {
        if (imfw::ui::Button("断开", ButtonVariant::Secondary, ImVec2(Em(9.0f), 0))) {
            m_.session.Disconnect();
        }
        ImGui::Spacing();
        WrappedMuted(m_.snap.info.identity.c_str());
    } else {
        const ScopedDisabled off(m_.connecting || m_.catalogs.empty());
        if (imfw::ui::Button(m_.connecting ? "连接中..." : "连接", ButtonVariant::Primary,
                             ImVec2(Em(9.0f), 0))) {
            m_.Connect();
        }
    }
}

void ConnectPage::DrawLimits() {
    const imfw::ui::Card card("limits", ImVec2(0, 0), true);
    if (!card) {
        return;
    }
    CardTitle("上位机安全限制");
    SafetyLimits& l = m_.limits;
    {
        imfw::ui::PropertyGrid grid("limit_grid", 11.0f);
        if (grid) {
            grid.Row("负软限位", "以零点为基准；同时下发到板卡");
            EditNumber("##neg", l.softNeg, "mm", -1e6, 1e6);
            grid.Row("正软限位");
            EditNumber("##pos", l.softPos, "mm", -1e6, 1e6);
            grid.Row("最高速度", "实际速度超过 120% 时急停");
            EditNumber("##v", l.maxVelocity, "mm/s", 0.001, 1e5, "%.1f");
            grid.Row("最大加/减速度", "也用作“停止”按钮的减速度");
            EditNumber("##a", l.maxAcceleration, "mm/s²", 0.001, 1e7, "%.0f");
            grid.Row("跟随误差上限", "超过立即急停。无前馈时匀速误差约等于 速度 / 位置环增益。");
            EditNumber("##fe", l.maxFollowError, "mm", 0.0001, 1e4);
            grid.Row("转矩上限", "持续超过设定时间才急停");
            EditNumber("##tq", l.maxTorquePct, "%", 1.0, 500.0, "%.0f");
            grid.Row("转矩超限时间");
            EditNumber("##tt", l.torqueTripSec, "s", 0.001, 10.0);
        }
    }
    const Result valid = ValidateLimits(l);
    if (!valid) {
        imfw::ui::FieldMessage({imfw::ui::Validation::Level::Error, valid.message});
    }
    ImGui::Spacing();
    if (m_.Connected()) {
        const ScopedDisabled off(!valid || m_.Busy());
        if (imfw::ui::Button("应用", ButtonVariant::Primary)) {
            m_.session.SetLimits(l);
        }
    } else {
        WrappedMuted("连接时生效。");
    }
}

void MotionPage::OnGui() {
    const int cols = ImGui::GetContentRegionAvail().x < Em(60.0f) ? 1 : 2;
    if (ImGui::BeginTable("motion_grid", cols, ImGuiTableFlags_SizingStretchSame)) {
        ImGui::TableNextColumn();
        DrawAxis();
        ImGui::Spacing();
        DrawStatus();
        ImGui::TableNextColumn();
        DrawMove();
        ImGui::EndTable();
    }
}

void MotionPage::DrawAxis() {
    const imfw::ui::Card card("axis", ImVec2(0, 0), true);
    if (!card) {
        return;
    }
    CardTitle("使能与点动");
    const Snapshot& s = m_.snap;
    if (m_.Connected() && !s.motionAllowed) {
        imfw::ui::StatusBadge(Status::Warning, "位置当量未核实，禁止使能");
    }
    const bool idle = s.activity == Activity::Idle && !m_.writing;
    if (s.status.enabled) {
        if (imfw::ui::Button("断使能", ButtonVariant::Secondary)) {
            m_.session.Disable();
        }
    } else {
        const ScopedDisabled off(!idle || !s.motionAllowed || s.estopLatched || s.status.fault ||
                                 !s.status.online);
        if (imfw::ui::Button("使能", ButtonVariant::Success)) {
            m_.session.Enable();
        }
    }
    ImGui::SameLine();
    {
        const ScopedDisabled off(!m_.Connected() || s.status.enabled || !(s.estopLatched || s.status.fault));
        if (imfw::ui::Button("复位报警/急停")) {
            m_.session.ClearFault();
        }
    }
    ImGui::SameLine();
    {
        const ScopedDisabled off(!idle || !s.status.online);
        if (imfw::ui::DangerButton(
                "设当前为零点", "把当前位置设为坐标零点，并据此下发软限位。\n请确认两侧行程内没有障碍物。")) {
            m_.session.SetZeroHere();
        }
    }
    if (m_.Connected() && !s.status.referenced) {
        WrappedMuted("零点未建立：只能低速点动（不超过最高速度的 10%），不能定位。");
    }
    ImGui::Spacing();
    {
        imfw::ui::PropertyGrid grid("jog_grid");
        if (grid) {
            grid.Row("点动速度");
            EditNumber("##jogv", m_.jogVelocity, "mm/s", 0.001, 1e5, "%.2f");
        }
    }
    ImGui::Spacing();
    const ScopedDisabled off(!s.status.enabled || s.estopLatched ||
                             !(s.activity == Activity::Idle || s.activity == Activity::Jogging));
    const float          w   = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
    double               dir = 0.0;
    (void)imfw::ui::Button("− 按住点动", ButtonVariant::Secondary, ImVec2(w, Em(3.0f)));
    if (ImGui::IsItemActive()) {
        dir = -1.0;
    }
    ImGui::SameLine();
    (void)imfw::ui::Button("按住点动 +", ButtonVariant::Secondary, ImVec2(w, Em(3.0f)));
    if (ImGui::IsItemActive()) {
        dir = 1.0;
    }
    if (dir != 0.0) {
        m_.session.JogHold(dir * m_.jogVelocity, m_.profile);
    } else if (s.activity == Activity::Jogging) {
        m_.session.JogRelease();
    }
}

void MotionPage::DrawMove() {
    {
        const imfw::ui::Card card("profile", ImVec2(0, 0), true);
        if (card) {
            CardTitle("运动曲线");
            imfw::ui::PropertyGrid grid("profile_grid");
            if (grid) {
                grid.Row("速度");
                EditNumber("##v", m_.profile.velocity, "mm/s", 0.001, 1e5, "%.2f");
                grid.Row("加速度");
                EditNumber("##acc", m_.profile.acceleration, "mm/s²", 0.001, 1e7, "%.0f");
                grid.Row("减速度");
                EditNumber("##dec", m_.profile.deceleration, "mm/s²", 0.001, 1e7, "%.0f");
                grid.Row("S 曲线时间", "0 = 梯形。用于减小冲击和激振。");
                EditNumber("##s", m_.profile.sCurveSec, "s", 0.0, 1.0);
            }
        }
    }
    ImGui::Spacing();
    {
        const imfw::ui::Card card("move", ImVec2(0, 0), true);
        if (card) {
            CardTitle("定位");
            {
                imfw::ui::PropertyGrid grid("move_grid");
                if (grid) {
                    grid.Row("目标位置");
                    EditNumber("##target", target_, "mm", -1e6, 1e6);
                }
            }
            const ScopedDisabled off(!m_.MotionReady());
            if (imfw::ui::Button("绝对定位", ButtonVariant::Primary)) {
                m_.session.MoveTo(target_, m_.profile, m_.goal.settleBand);
            }
            for (const double step : {-10.0, -1.0, 1.0, 10.0}) {
                ImGui::SameLine();
                char label[32];
                std::snprintf(label, sizeof(label), "%+.0f mm", step);
                if (imfw::ui::Button(label)) {
                    m_.session.MoveTo(m_.snap.latest.cmdPos + step, m_.profile, m_.goal.settleBand);
                }
            }
        }
    }
    ImGui::Spacing();
    const imfw::ui::Card card("cycle", ImVec2(0, 0), true);
    if (!card) {
        return;
    }
    CardTitle("往复跑合");
    CycleSpec& c = m_.cycle;
    {
        imfw::ui::PropertyGrid grid("cycle_grid");
        if (grid) {
            grid.Row("A 点");
            EditNumber("##a", c.a, "mm", -1e6, 1e6);
            grid.Row("B 点");
            EditNumber("##b", c.b, "mm", -1e6, 1e6);
            grid.Row("停留时间", "每程结束后固定记录 0.3 s 整定数据，因此不会短于 0.3 s");
            EditNumber("##dwell", c.dwellSec, "s", 0.3, 3600.0, "%.2f");
            grid.Row("往返次数");
            int out = c.count;
            if (imfw::ui::NumberField<int>("##count", c.count, out, {1, 1000000, 0, nullptr, nullptr}) ==
                imfw::ui::EditState::Committed) {
                c.count = out;
            }
        }
    }
    if (m_.snap.activity == Activity::Cycling) {
        char buf[48];
        std::snprintf(buf, sizeof(buf), "%d / %d", m_.snap.cyclesDone, m_.snap.cyclesTotal);
        ImGui::ProgressBar(static_cast<float>(m_.snap.cyclesDone) /
                               static_cast<float>(std::max(1, m_.snap.cyclesTotal)),
                           ImVec2(-1.0f, 0.0f), buf);
        if (imfw::ui::Button("停止往复", ButtonVariant::Warning)) {
            m_.session.Stop();
        }
    } else {
        const ScopedDisabled off(!m_.MotionReady());
        if (imfw::ui::Button("开始往复", ButtonVariant::Primary)) {
            c.profile = m_.profile;
            m_.session.StartCycle(c, m_.goal.settleBand);
        }
    }
}

void MotionPage::DrawStatus() {
    const imfw::ui::Card card("status", ImVec2(0, 0), true);
    if (!card) {
        return;
    }
    CardTitle("轴状态");
    const AxisStatus& s = m_.snap.status;
    if (ImGui::BeginTable("lamps", 4, ImGuiTableFlags_SizingStretchSame)) {
        const auto lamp = [](const char* t, bool on, Status st) {
            ImGui::TableNextColumn();
            Lamp(t, on, st);
        };
        lamp("总线在线", s.online, Status::Ok);
        lamp("已使能", s.enabled, Status::Ok);
        lamp("零点", s.referenced, Status::Ok);
        lamp("运动中", s.moving, Status::Info);
        lamp("报警", s.fault, Status::Alarm);
        lamp("硬件急停", s.estop, Status::Alarm);
        lamp("负限位", s.negLimit, Status::Warning);
        lamp("正限位", s.posLimit, Status::Warning);
        ImGui::EndTable();
    }
    ImGui::Spacing();
    imfw::ui::PropertyGrid grid("status_grid");
    if (grid) {
        char       buf[32];
        const auto row = [&](const char* label, const std::string& v) {
            grid.Row(label);
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(v.c_str());
        };
        row("指令位置", Fmt(m_.snap.latest.cmdPos, 4, "mm"));
        row("实际位置", Fmt(m_.snap.latest.actPos, 4, "mm"));
        row("跟随误差", Fmt(m_.snap.latest.followErr, 4, "mm"));
        std::snprintf(buf, sizeof(buf), "0x%04X", static_cast<unsigned>(s.statusword));
        row("状态字 6041h", buf);
        std::snprintf(buf, sizeof(buf), "0x%04X", static_cast<unsigned>(s.errorCode));
        row("错误码 603Fh", buf);
    }
}

imfw::PageRouter& BuildWorkspace(imfw::PanelManager& panels, AppModel& model) {
    auto&             host   = panels.Add<imfw::PageHostPanel>("st.workspace", "工作区");
    imfw::PageRouter& router = host.Router();
    router.Add<ConnectPage>(model);
    router.Add<MotionPage>(model);
    router.Add<ParamPage>(model);
    router.Add<ScopePage>(model);
    router.Add<imfw::LogPage>(model.log, "st.log", "日志", "系统");
    return router;
}

} // namespace st
