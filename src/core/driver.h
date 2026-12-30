#pragma once
// 驱动抽象：新增一家板卡 = 实现 IAxisDriver；能读写驱动器参数的再实现 IParameterPort。
//
// 线程约定：所有方法只由 AxisSession 的工作线程调用，实现内部不需要加锁。

#include "core/types.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace st {

struct ParamAddress {
    std::uint16_t index    = 0;
    std::uint8_t  subindex = 0;
    std::uint8_t  bits     = 16; // 8 / 16 / 32
    bool          isSigned = false;

    friend bool operator==(const ParamAddress&, const ParamAddress&) = default;
};

struct ParamReadResult {
    Result       status;
    std::int64_t raw = 0;
};

struct DriverInfo {
    std::string   name;     // "仿真轴"
    std::string   identity; // 从站/板卡身份文字
    std::uint32_t vendorId                   = 0;
    std::uint32_t productCode                = 0;
    double        samplePeriod               = 0.001; // 名义采样周期 s
    bool          simulated                  = false;
    bool          hasTorque                  = false;
    bool          canSaveParameters          = false;
    bool          parameterWriteNeedsDisable = true; // 写参数必须先断使能
};

// 驱动器参数口（EtherCAT 上即 CoE SDO）。
class IParameterPort {
public:
    virtual ~IParameterPort()                                                    = default;
    virtual ParamReadResult Read(const ParamAddress& address)                    = 0;
    virtual Result          Write(const ParamAddress& address, std::int64_t raw) = 0;
    virtual Result          SaveToNonVolatile()                                  = 0;
};

class IAxisDriver {
public:
    virtual ~IAxisDriver() = default;

    virtual Result                   Connect()             = 0;
    virtual void                     Disconnect() noexcept = 0;
    [[nodiscard]] virtual DriverInfo Info() const          = 0;

    virtual Result Enable()     = 0;
    virtual Result Disable()    = 0; // 运动中必须先受控减速
    virtual Result ClearFault() = 0;

    // 把当前位置设为坐标零点，并下发软限位（unit）。
    virtual Result SetZeroHere(double softNeg, double softPos) = 0;

    virtual Result MoveAbsolute(double target, const MotionProfile& profile) = 0;
    // 有界点动：只授权前方 horizonSec 的短行程，必须周期性续期；
    // 上位机卡死时板卡走完余量自行停止。禁止用无界连续运动实现。
    virtual Result JogLease(double signedVelocity, double horizonSec, const MotionProfile& profile) = 0;
    virtual Result Stop(double deceleration)                                                        = 0;
    virtual void   EmergencyStop() noexcept                                                         = 0;

    // 追加自上次调用以来的新采样点，并更新状态。
    virtual Result Poll(std::vector<Sample>& out, AxisStatus& status) = 0;

    // 不支持参数读写的驱动返回 nullptr。
    [[nodiscard]] virtual IParameterPort* Parameters() noexcept { return nullptr; }
};

} // namespace st
