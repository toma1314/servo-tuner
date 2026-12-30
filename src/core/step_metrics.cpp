#include "core/step_metrics.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace st {
namespace {

constexpr double kMinTailSec    = 0.05;  // 指令结束后至少要有这么长的数据才能谈整定
constexpr double kMaxGapSec     = 0.010; // 间隔更大时整定时间和振荡频率不可信
constexpr double kSteadyTailSec = 0.03;
constexpr double kRippleTailSec = 0.10;

MoveMetrics Invalid(std::string reason) {
    MoveMetrics m;
    m.invalidReason = std::move(reason);
    return m;
}

} // namespace

MoveMetrics AnalyzeMove(std::span<const Sample> s, double start, double target, double settleBand) {
    if (s.size() < 10) {
        return Invalid("采样点不足");
    }
    if (!(settleBand > 0.0)) {
        return Invalid("到位误差带必须大于 0");
    }
    const double distance = target - start;
    if (!std::isfinite(distance) || std::abs(distance) <= settleBand) {
        return Invalid("行程小于到位误差带");
    }
    MoveMetrics m;
    m.maxGap = 0.0;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (!std::isfinite(s[i].cmdPos) || !std::isfinite(s[i].actPos)) {
            return Invalid("位置数据缺失");
        }
        if (i > 0) {
            const double dt = s[i].t - s[i - 1].t;
            if (!(dt > 0.0)) {
                return Invalid("时间戳不单调");
            }
            m.maxGap = std::max(m.maxGap, dt);
        }
    }

    // 指令段：从指令首次离开起点，到指令最后一次变化。
    const double eps   = std::abs(distance) * 1e-6;
    std::size_t  first = s.size();
    std::size_t  last  = 0;
    for (std::size_t i = 1; i < s.size(); ++i) {
        if (std::abs(s[i].cmdPos - s[i - 1].cmdPos) > eps) {
            first = std::min(first, i - 1);
            last  = i;
        }
    }
    if (first >= last) {
        return Invalid("没有检测到指令运动");
    }
    if (std::abs(s[last].cmdPos - target) > settleBand) {
        return Invalid("指令没有到达目标");
    }
    const double tEnd = s[last].t;
    if (s.back().t - tEnd < kMinTailSec) {
        return Invalid("停止后的数据太短");
    }
    if (m.maxGap > kMaxGapSec) {
        return Invalid("采样中断超过 10 ms");
    }

    const double dir   = distance > 0.0 ? 1.0 : -1.0;
    double       over  = 0.0;
    double       peak  = 0.0;
    double       sumSq = 0.0;
    double       tq    = kNaN;
    for (std::size_t i = first; i < s.size(); ++i) {
        const double err = s[i].cmdPos - s[i].actPos;
        over             = std::max(over, (s[i].actPos - target) * dir);
        peak             = std::max(peak, std::abs(err));
        if (i <= last) {
            sumSq += err * err;
        }
        if (std::isfinite(s[i].torquePct)) {
            tq = std::isfinite(tq) ? std::max(tq, std::abs(s[i].torquePct)) : std::abs(s[i].torquePct);
        }
    }
    m.moveTime        = tEnd - s[first].t;
    m.overshoot       = over;
    m.peakFollowError = peak;
    m.rmsFollowError  = std::sqrt(sumSq / static_cast<double>(last - first + 1));
    m.peakTorquePct   = tq;

    m.settled      = std::abs(s.back().actPos - target) <= settleBand;
    m.settlingTime = m.settled ? 0.0 : kNaN;
    if (m.settled) {
        for (std::size_t i = s.size(); i-- > last;) {
            if (std::abs(s[i].actPos - target) > settleBand) {
                m.settlingTime = s[i + 1].t - tEnd; // settled 保证 i + 1 有效
                break;
            }
        }
    }

    double      steady = 0.0;
    std::size_t count  = 0;
    for (std::size_t i = s.size(); i-- > last && s.back().t - s[i].t <= kSteadyTailSec;) {
        steady += target - s[i].actPos;
        ++count;
    }
    m.steadyError = steady / static_cast<double>(count);

    double tqMin = 1e300;
    double tqMax = -1e300;
    for (std::size_t i = s.size(); i-- > last && s.back().t - s[i].t <= kRippleTailSec;) {
        if (std::isfinite(s[i].torquePct)) {
            tqMin = std::min(tqMin, s[i].torquePct);
            tqMax = std::max(tqMax, s[i].torquePct);
        }
    }
    if (tqMax >= tqMin) {
        m.tailTorqueRipple = (tqMax - tqMin) * 0.5;
    }

    // 残余振荡：以稳态值为中心找过零；带迟滞，避免把噪声算成过零。
    // 首次过零之前是跟随滞后的单调衰减，不属于振荡，不计入幅值。
    const double hysteresis = settleBand * 0.2;
    int          side       = 0;
    double       tFirst     = 0.0;
    double       tLast      = 0.0;
    double       amplitude  = 0.0;
    for (std::size_t i = last; i < s.size(); ++i) {
        const double y       = target - s[i].actPos - m.steadyError;
        const int    newSide = y > hysteresis ? 1 : (y < -hysteresis ? -1 : 0);
        if (newSide != 0 && side != 0 && newSide != side) {
            ++m.residualCrossings;
            if (m.residualCrossings == 1) {
                tFirst = s[i].t;
            }
            tLast = s[i].t;
        }
        if (newSide != 0) {
            side = newSide;
        }
        if (m.residualCrossings > 0) {
            amplitude = std::max(amplitude, std::abs(y));
        }
    }
    m.residualAmplitude = amplitude;
    if (m.residualCrossings >= 3) {
        m.residualFrequency = (m.residualCrossings - 1) / (2.0 * (tLast - tFirst));
    }
    m.valid = true;
    return m;
}

} // namespace st
