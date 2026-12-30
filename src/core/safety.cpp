#include "core/safety.h"

#include <cmath>
#include <cstdio>

namespace st {
namespace {

constexpr double kUnreferencedJogRatio = 0.10;

std::string Num(double v) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.3f", v);
    return buf;
}

bool Positive(double v) {
    return std::isfinite(v) && v > 0.0;
}

Result ValidateReady(const AxisStatus& status) {
    if (!status.online) {
        return Result::Fail("总线不在线");
    }
    if (status.estop) {
        return Result::Fail("急停有效");
    }
    if (status.fault) {
        return Result::Fail("驱动器处于报警状态，请先清除报警");
    }
    if (!status.enabled) {
        return Result::Fail("轴未使能");
    }
    return Result::Ok();
}

} // namespace

Result ValidateLimits(const SafetyLimits& limits) {
    if (!std::isfinite(limits.softNeg) || !std::isfinite(limits.softPos) || limits.softNeg >= limits.softPos) {
        return Result::Fail("负软限位必须小于正软限位");
    }
    if (!Positive(limits.maxVelocity) || !Positive(limits.maxAcceleration) ||
        !Positive(limits.maxFollowError) || !Positive(limits.maxTorquePct) || !Positive(limits.torqueTripSec)) {
        return Result::Fail("速度、加速度、跟随误差和转矩上限必须大于 0");
    }
    return Result::Ok();
}

Result ValidateProfile(const MotionProfile& profile, const SafetyLimits& limits) {
    if (!Positive(profile.velocity) || !Positive(profile.acceleration) || !Positive(profile.deceleration) ||
        !std::isfinite(profile.sCurveSec) || profile.sCurveSec < 0.0 || profile.sCurveSec > 1.0) {
        return Result::Fail("运动参数无效");
    }
    if (profile.velocity > limits.maxVelocity) {
        return Result::Fail("速度 " + Num(profile.velocity) + " 超过上限 " + Num(limits.maxVelocity));
    }
    if (profile.acceleration > limits.maxAcceleration || profile.deceleration > limits.maxAcceleration) {
        return Result::Fail("加/减速度超过上限 " + Num(limits.maxAcceleration));
    }
    return Result::Ok();
}

Result ValidateMove(double target, const MotionProfile& profile, const SafetyLimits& limits,
                    const AxisStatus& status) {
    if (Result r = ValidateReady(status); !r) {
        return r;
    }
    if (!status.referenced) {
        return Result::Fail("坐标零点未建立，禁止绝对定位");
    }
    if (status.moving) {
        return Result::Fail("轴正在运动");
    }
    if (!std::isfinite(target) || target < limits.softNeg || target > limits.softPos) {
        return Result::Fail("目标 " + Num(target) + " 超出软限位 [" + Num(limits.softNeg) + ", " +
                            Num(limits.softPos) + "]");
    }
    return ValidateProfile(profile, limits);
}

Result ValidateJog(double signedVelocity, double position, const MotionProfile& profile,
                   const SafetyLimits& limits, const AxisStatus& status) {
    if (Result r = ValidateReady(status); !r) {
        return r;
    }
    if (!std::isfinite(signedVelocity) || signedVelocity == 0.0) {
        return Result::Fail("点动速度无效");
    }
    MotionProfile effective = profile;
    effective.velocity      = std::abs(signedVelocity);
    if (Result r = ValidateProfile(effective, limits); !r) {
        return r;
    }
    if (!status.referenced) {
        const double cap = limits.maxVelocity * kUnreferencedJogRatio;
        if (std::abs(signedVelocity) > cap) {
            return Result::Fail("未建立零点时点动速度不得超过 " + Num(cap));
        }
        return Result::Ok();
    }
    if (!std::isfinite(position)) {
        return Result::Fail("实际位置无效");
    }
    if ((signedVelocity > 0.0 && position >= limits.softPos) ||
        (signedVelocity < 0.0 && position <= limits.softNeg)) {
        return Result::Fail("已到软限位");
    }
    return Result::Ok();
}

std::optional<std::string> SafetyMonitor::Check(const Sample& s, const AxisStatus& status,
                                                const SafetyLimits& limits) {
    if (!status.enabled) {
        overTorqueSince_.reset();
        return std::nullopt;
    }
    // 使能状态下失去位置反馈等于失控，不能当作“没有异常”。
    if (!std::isfinite(s.actPos)) {
        return "使能状态下位置反馈丢失";
    }
    if (std::isfinite(s.followErr) && std::abs(s.followErr) > limits.maxFollowError) {
        return "跟随误差 " + Num(s.followErr) + " 超过上限 " + Num(limits.maxFollowError);
    }
    if (std::isfinite(s.actVel) && std::abs(s.actVel) > limits.maxVelocity * 1.2) {
        return "实际速度 " + Num(s.actVel) + " 超过上限的 120%";
    }
    if (status.referenced) {
        const double margin = limits.maxFollowError;
        if (s.actPos < limits.softNeg - margin || s.actPos > limits.softPos + margin) {
            return "实际位置 " + Num(s.actPos) + " 越过软限位";
        }
    }
    if (std::isfinite(s.torquePct) && std::abs(s.torquePct) > limits.maxTorquePct) {
        if (!overTorqueSince_) {
            overTorqueSince_ = s.t;
        } else if (s.t - *overTorqueSince_ >= limits.torqueTripSec) {
            return "转矩持续超过 " + Num(limits.maxTorquePct) + "%";
        }
    } else {
        overTorqueSince_.reset();
    }
    return std::nullopt;
}

} // namespace st
