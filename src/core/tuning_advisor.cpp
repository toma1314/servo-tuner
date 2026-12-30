#include "core/tuning_advisor.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>

namespace st {
namespace {

// 位置环带宽应明显低于速度环，常用经验为 1/4 左右。
constexpr double kLoopSeparation = 4.0;
// 静止时转矩仍有这么大的抖动，说明速度环接近失稳。
constexpr double kRippleLimitPct = 10.0;
// 与已知失稳增益至少保持这个比例，约合 3 dB 以上的增益裕量。
constexpr double kStableRatio = 0.70;
constexpr double kMinFilterMs = 0.20; // 转矩滤波低于此值容易放大量化噪声，不再自动减小

class Builder {
public:
    Builder(const ParamSet& params, TuningAdvice& advice) : params_(params), advice_(advice) {}

    // 按比例调整；到达范围边界或特殊值时返回 false。
    bool Scale(std::string_view role, double factor, std::string reason) {
        const auto raw = params_.DeviceValue(role);
        if (!raw) {
            return false;
        }
        auto next = static_cast<std::int64_t>(std::llround(static_cast<double>(*raw) * factor));
        if (next == *raw) {
            next += factor > 1.0 ? 1 : -1;
        }
        return Set(role, next, std::move(reason));
    }

    bool Set(std::string_view role, std::int64_t next, std::string reason) {
        const auto index = params_.Catalog().IndexOfRole(role);
        const auto raw   = params_.DeviceValue(role);
        if (!index || !raw) {
            return false;
        }
        const ParamDef& def  = params_.Catalog().params[*index];
        next                 = std::clamp(next, def.min, def.max);
        const auto isSpecial = [&](std::int64_t v) {
            return std::ranges::find(def.special, v) != def.special.end();
        };
        if (next == *raw || def.access != ParamAccess::ReadWrite || isSpecial(next) || isSpecial(*raw)) {
            return false;
        }
        advice_.suggestions.push_back({*index, *raw, next, std::move(reason)});
        return true;
    }

    [[nodiscard]] double Display(std::string_view role) const {
        const auto index = params_.Catalog().IndexOfRole(role);
        const auto raw   = params_.DeviceValue(role);
        return index && raw ? params_.Catalog().params[*index].ToDisplay(*raw) : kNaN;
    }

private:
    const ParamSet& params_;
    TuningAdvice&   advice_;
};

// 提高速度环增益，但不越过已知失稳点；没有余地时改为减小转矩滤波以换取相位裕量。
void RaiseVelocityGain(Builder& b, const ParamSet& params, const TuningMemory& memory, TuningAdvice& a,
                       std::string reason) {
    const std::int64_t gain   = params.DeviceValue("velocity_gain").value_or(0);
    const std::int64_t filter = params.DeviceValue("torque_filter").value_or(0);
    if (memory.unstableVelocityGain && memory.torqueFilterThen == filter) {
        const auto ceiling =
            static_cast<std::int64_t>(static_cast<double>(*memory.unstableVelocityGain) * kStableRatio);
        const auto next = std::min(ceiling, static_cast<std::int64_t>(static_cast<double>(gain) * 1.20));
        if (static_cast<double>(next) < static_cast<double>(gain) * 1.02) {
            if (b.Display("torque_filter") * 0.70 >= kMinFilterMs) {
                b.Scale("torque_filter", 0.70, "速度环增益已接近失稳点；减小转矩滤波可换取相位裕量");
            } else {
                a.summary += "速度环增益与转矩滤波都已接近极限，请放宽目标、加 S 曲线或改善机械刚性。";
            }
            return;
        }
        b.Set("velocity_gain", next, std::move(reason) + "（已避开已知失稳点）");
        return;
    }
    b.Scale("velocity_gain", 1.20, std::move(reason));
}

} // namespace

TuningAdvice Advise(const MoveMetrics& m, const TuningGoal& goal, const ParamSet& params,
                    TuningMemory& memory) {
    TuningAdvice a;
    Builder      b(params, a);
    if (!m.valid) {
        a.summary = "本次数据不能用于整定：" + m.invalidReason;
        return a;
    }
    if (!params.DeviceValue("position_gain") || !params.DeviceValue("velocity_gain")) {
        a.summary = "尚未读取增益参数，请先在“参数”页读取。";
        return a;
    }
    if (params.DeviceValue("auto_tuning").value_or(0) != 0) {
        a.summary = "驱动器的实时自动调整有效，会覆盖手动增益。";
        b.Set("auto_tuning", 0, "关闭后手动增益才会保持");
        return a;
    }
    const double torqueLimit = b.Display("torque_limit");
    if (std::isfinite(torqueLimit) && torqueLimit > 0.0 && m.peakTorquePct >= torqueLimit * 0.95) {
        a.summary = "转矩已接近限幅，此时调增益没有意义。若电机有啸叫，先手动降低速度环增益；否则降低加减速度或"
                    "检查负载。";
        return a;
    }

    const double kp        = b.Display("position_gain");                          // 1/s
    const double kv        = b.Display("velocity_gain") * 2.0 * std::numbers::pi; // rad/s
    const bool   crowded   = kp > kv / kLoopSeparation;
    const bool   ringing   = m.residualCrossings >= 4 && m.residualAmplitude > goal.settleBand * 0.5;
    const bool   overshoot = m.overshoot > goal.settleBand;

    const auto rememberUnstable = [&] {
        memory.unstableVelocityGain = params.DeviceValue("velocity_gain");
        memory.torqueFilterThen     = params.DeviceValue("torque_filter").value_or(0);
    };
    // 转矩抖动优先处理：此时位置可能看起来很稳，但继续加增益会啸叫甚至失控。
    if (m.tailTorqueRipple > kRippleLimitPct) {
        a.summary = "停止后转矩仍在抖动，速度环接近失稳。";
        if (std::isfinite(m.residualFrequency)) {
            char buf[128];
            std::snprintf(buf, sizeof(buf),
                          "测得振荡约 %.0f Hz（采样混叠时可能不是真实频率，设陷波前请用驱动器软件核实）。",
                          m.residualFrequency);
            a.summary += buf;
        }
        rememberUnstable();
        b.Scale("velocity_gain", kStableRatio, "降低速度环增益；若抖动频率固定，可改用陷波抑制机械共振");
        return a;
    }
    if (ringing) {
        a.summary = "停止后存在持续振荡。";
        if (crowded) {
            b.Scale("position_gain", 0.80, "位置环带宽过于接近速度环，先降低位置环增益");
        } else {
            rememberUnstable();
            b.Scale("velocity_gain", kStableRatio,
                    "降低速度环增益以恢复稳定裕量；若仍在固定频率振荡，考虑设置陷波");
        }
        return a;
    }
    if (overshoot) {
        a.summary                 = "定位有超调。";
        const double ti           = b.Display("velocity_integral") * 1e-3;
        const bool   fastIntegral = ti < kLoopSeparation / kv;
        if (b.Display("velocity_ff") > 100.0) {
            b.Scale("velocity_ff", 0.90, "速度前馈超过 100%，属于过补偿");
        } else if (!crowded && fastIntegral) {
            b.Scale("velocity_integral", 1.25, "积分相对速度环带宽过快，加大积分时间");
        } else {
            RaiseVelocityGain(b, params, memory, a, "速度环带宽不足，跟不上位置环和积分；先提高内环");
        }
        return a;
    }
    const bool slow = !m.settled || m.settlingTime > goal.settlingTime;
    if (slow) {
        a.summary =
            m.settled ? "整定时间超过目标，且没有振荡，可以提高刚性。" : "记录结束时仍未进入到位误差带。";
        if (crowded) {
            RaiseVelocityGain(b, params, memory, a, "先提高内环（速度环）带宽，为位置环留出空间");
        } else {
            b.Scale("position_gain", 1.20, "速度环带宽充足，提高位置环增益可缩短整定时间");
        }
        return a;
    }
    if (m.peakFollowError > goal.followError) {
        a.summary       = "整定已达标，但运动中的跟随误差偏大。";
        const double ff = b.Display("velocity_ff");
        const auto   i  = params.Catalog().IndexOfRole("velocity_ff");
        if (i && ff < 100.0) {
            const ParamDef& def = params.Catalog().params[*i];
            b.Set("velocity_ff", def.ToRaw(std::min(100.0, ff + 20.0)), "速度前馈直接抵消与速度成正比的滞后");
        } else {
            b.Scale("position_gain", 1.10, "前馈已足够，小幅提高位置环增益");
        }
        return a;
    }
    a.goalMet = true;
    a.summary = "已达到整定目标，建议备份参数并在满负载、全行程下复测。";
    return a;
}

} // namespace st
