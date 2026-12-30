#pragma once
// 单次定位的响应指标。输入必须是同一次运动的连续采样，含停止后的整定段。

#include "core/types.h"

#include <span>
#include <string>

namespace st {

struct MoveMetrics {
    bool        valid = false;
    std::string invalidReason;

    double moveTime          = kNaN; // 指令开始到指令结束 s
    bool   settled           = false;
    double settlingTime      = kNaN; // 指令结束到最后一次离开误差带 s
    double overshoot         = kNaN; // 越过目标的最大量，unit
    double peakFollowError   = kNaN; // |cmd - act| 最大值，unit
    double rmsFollowError    = kNaN; // 指令运动期间
    double steadyError       = kNaN; // 末段平均 (目标 - 实际)，unit
    double peakTorquePct     = kNaN; // 无转矩反馈时为 NaN
    int    residualCrossings = 0;    // 停止后残余振荡的过零次数
    double residualAmplitude = kNaN; // 停止后首次过零起的最大偏离，unit
    double residualFrequency = kNaN; // Hz，过零不足时为 NaN
    double tailTorqueRipple  = kNaN; // 末段转矩峰峰值的一半，%；偏大说明速度环临界失稳（啸叫）
    double maxGap            = kNaN; // 最大采样间隔 s
};

[[nodiscard]] MoveMetrics AnalyzeMove(std::span<const Sample> samples, double start, double target,
                                      double settleBand);

} // namespace st
