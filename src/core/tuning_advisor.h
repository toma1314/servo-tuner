#pragma once
// 规则化整定建议。只给出建议值，由用户决定是否暂存和写入；单步幅度受限。

#include "core/param_set.h"
#include "core/step_metrics.h"

#include <optional>
#include <string>
#include <vector>

namespace st {

struct TuningGoal {
    double settleBand   = 0.01; // unit
    double settlingTime = 0.02; // s
    double followError  = 0.10; // unit，运动中允许的峰值
};

// 跨轮次记忆：在某一转矩滤波条件下已证实会失稳的速度环增益，避免反复试探同一个上限。
// 更换机械、负载或重新连接后应重置。
struct TuningMemory {
    std::optional<std::int64_t> unstableVelocityGain;
    std::int64_t                torqueFilterThen = 0;
};

struct TuningSuggestion {
    std::size_t  paramIndex = 0;
    std::int64_t from       = 0;
    std::int64_t to         = 0;
    std::string  reason;
};

struct TuningAdvice {
    std::string                   summary;
    bool                          goalMet = false;
    std::vector<TuningSuggestion> suggestions; // 每轮至多一项，便于判断因果
};

// params 须为已读取的设备值；存在暂存修改时调用方应先写入再测。
[[nodiscard]] TuningAdvice Advise(const MoveMetrics& metrics, const TuningGoal& goal, const ParamSet& params,
                                  TuningMemory& memory);

} // namespace st
