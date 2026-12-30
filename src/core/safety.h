#pragma once
// 上位机侧安全规则（纯函数 + 小状态机）。它是驱动器/板卡保护之外的补充，不能替代硬件急停回路。

#include "core/types.h"

#include <optional>
#include <string>

namespace st {

struct SafetyLimits {
    double softNeg         = 0.0;
    double softPos         = 100.0;
    double maxVelocity     = 200.0;
    double maxAcceleration = 5000.0;
    double maxFollowError  = 10.0;
    double maxTorquePct    = 200.0; // 持续超过即跳闸
    double torqueTripSec   = 0.10;
};

[[nodiscard]] Result ValidateLimits(const SafetyLimits& limits);
[[nodiscard]] Result ValidateProfile(const MotionProfile& profile, const SafetyLimits& limits);
// 任何绝对定位前的统一闸门。
[[nodiscard]] Result ValidateMove(double target, const MotionProfile& profile, const SafetyLimits& limits,
                                  const AxisStatus& status);
// 点动：未回零时允许（用于找参考点），但限速到 10%；已回零时靠近软限位方向禁止。
[[nodiscard]] Result ValidateJog(double signedVelocity, double position, const MotionProfile& profile,
                                 const SafetyLimits& limits, const AxisStatus& status);

// 逐点检查运行数据；返回非空即为跳闸原因，调用方须立即停机。
class SafetyMonitor {
public:
    void                                     Reset() noexcept { overTorqueSince_.reset(); }
    [[nodiscard]] std::optional<std::string> Check(const Sample& sample, const AxisStatus& status,
                                                   const SafetyLimits& limits);

private:
    std::optional<double> overTorqueSince_;
};

} // namespace st
