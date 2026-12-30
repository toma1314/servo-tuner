#pragma once
// 界面侧状态，仅限 UI 线程。会话层事件在 Update() 中合并进来，页面只读它并投递命令。

#include "core/param_set.h"
#include "core/session.h"
#include "core/tuning_advisor.h"
#include "drivers/pci400/pci400_driver.h"

#include <imfw/log_buffer.h>

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace st {

enum class DriverKind : std::uint8_t { Simulated, Pci400 };

struct ConnectForm {
    DriverKind   driver       = DriverKind::Simulated;
    std::size_t  catalogIndex = 0;
    Pci400Config pci400;
    // 当量 = 每转指令脉冲 / 导程。每转指令脉冲已包含电子齿轮比。
    double countsPerRev  = 8388608.0;
    double unitsPerRev   = 10.0;
    bool   scaleVerified = false; // 用户已实测核对当量；未勾选时实卡禁止使能
};

class AppModel {
public:
    AppModel(std::vector<ParamCatalog> catalogs, std::filesystem::path backupDir,
             std::shared_ptr<imfw::LogBuffer> log);

    // 每帧调用一次。
    void Update();

    void Connect();
    void ReadParameters();
    void WriteStaged();
    void SaveEeprom();
    void Backup();
    void Import(const std::filesystem::path& file);
    void StageSuggestions();
    void UseLatestAsBaseline();

    [[nodiscard]] bool Connected() const noexcept { return snap.activity != Activity::Disconnected; }
    [[nodiscard]] bool Busy() const noexcept {
        return connecting || writing || snap.activity != Activity::Idle;
    }
    // 设零后旧采样作废，新坐标系的首个采样到来前位置为 NaN，此时会话层会拒绝运动。
    [[nodiscard]] bool MotionReady() const noexcept {
        return snap.activity == Activity::Idle && snap.status.enabled && snap.status.referenced &&
               !snap.estopLatched && !writing && std::isfinite(snap.latest.actPos) &&
               std::isfinite(snap.latest.cmdPos);
    }
    // 参数写入的前置条件；不满足时返回原因，供界面显示。
    [[nodiscard]] std::optional<std::string> WriteBlocker() const;
    [[nodiscard]] double                     CountsPerUnit() const;
    void Log(imfw::LogLevel level, std::string text) { log->Append(level, std::move(text)); }

    std::vector<ParamCatalog>        catalogs;
    std::shared_ptr<imfw::LogBuffer> log;
    ConnectForm                      form;
    SafetyLimits                     limits; // 编辑中的值；生效值在 snap.limits
    MotionProfile                    profile{100.0, 2000.0, 2000.0, 0.0};
    double                           jogVelocity = 10.0;
    CycleSpec                        cycle;
    TuningGoal                       goal;

    Snapshot                       snap;
    ParamSet                       params;
    bool                           connecting      = false;
    bool                           writing         = false;
    bool                           catalogMismatch = false; // 驱动器厂商与目录不符：禁用全部参数操作
    std::shared_ptr<const Capture> latest;
    std::shared_ptr<const Capture> baseline;
    std::optional<TuningAdvice>    advice;  // 仅当 latest 是用当前设备参数测得时存在
    std::vector<std::string>       backups; // 备份文件名，新的在前

    AxisSession session; // 最后声明：析构时最先停止工作线程

private:
    void               Handle(const Event& event);
    void               RefreshAdvice();
    void               RefreshBackups();
    [[nodiscard]] bool SaveBackup(const std::string& prefix);

    std::filesystem::path backupDir_;
    std::vector<Event>    events_;
    TuningMemory          memory_;
    bool                  paramsComplete_ = false;
    bool                  captureStale_   = false; // latest 之后写过参数
};

} // namespace st
