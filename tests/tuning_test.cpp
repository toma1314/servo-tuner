// 指标、建议与仿真轴。仿真用手动时钟，结果确定、与机器负载无关。
#include "core/tuning_advisor.h"
#include "drivers/sim/sim_driver.h"
#include "test_util.h"

#include <cmath>
#include <numbers>

using namespace st;
using namespace st::test;

namespace {

TuningMemory memory; // SimRig 构造时重置

// 理想斜坡指令 + 可设定的停止后响应 error(t)（= target - act）。
std::vector<Sample> Synthetic(double distance, const std::function<double(double)>& tail) {
    std::vector<Sample> s;
    for (int i = 0; i <= 500; ++i) {
        Sample x;
        x.t      = i * 0.001;
        x.cmdPos = distance * std::min(1.0, x.t / 0.1);
        x.actPos = x.cmdPos - (x.t > 0.1 ? tail(x.t - 0.1) : 0.0);
        s.push_back(x);
    }
    return s;
}

struct SimRig {
    double                       now     = 0.0;
    ParamCatalog                 catalog = Panasonic();
    std::unique_ptr<IAxisDriver> driver  = MakeSimDriver(catalog, {}, [this] { return now; });
    AxisStatus                   status;

    SimRig() {
        memory = {};
        EXPECT_TRUE(driver->Connect());
        Advance(0.01);
        EXPECT_TRUE(driver->Enable());
        EXPECT_TRUE(driver->SetZeroHere(-10.0, 300.0));
    }
    std::vector<Sample> Advance(double seconds) {
        std::vector<Sample> out;
        for (const double end = now + seconds; now < end;) {
            now += 0.005;
            EXPECT_TRUE(driver->Poll(out, status));
        }
        return out;
    }
    void Set(std::string_view code, double display) {
        const ParamDef* d = catalog.Find(code);
        ASSERT_TRUE(driver->Parameters()->Write(d->address, d->ToRaw(display)));
    }
    MoveMetrics Move(double from, double to, const MotionProfile& p, double band = 0.01) {
        EXPECT_TRUE(driver->MoveAbsolute(to, p));
        std::vector<Sample> s = Advance(1.2);
        EXPECT_FALSE(status.moving);
        return AnalyzeMove(s, from, to, band);
    }
    ParamSet ReadAll() {
        ParamSet p(catalog);
        for (std::size_t i = 0; i < catalog.params.size(); ++i) {
            p.SetDevice(i, driver->Parameters()->Read(catalog.params[i].address).raw);
        }
        return p;
    }
};

const MotionProfile kProfile{200.0, 3000.0, 3000.0, 0.0};

} // namespace

TEST(Metrics, ExponentialSettling) {
    // e(t) = 1 * exp(-t/0.02)，进入 0.01 带的时刻 = 0.02 * ln(100) = 92.1 ms
    const auto m = AnalyzeMove(Synthetic(50.0, [](double t) { return std::exp(-t / 0.02); }), 0.0, 50.0, 0.01);
    ASSERT_TRUE(m.valid) << m.invalidReason;
    EXPECT_TRUE(m.settled);
    EXPECT_NEAR(m.settlingTime, 0.0921, 0.0015);
    EXPECT_NEAR(m.moveTime, 0.1, 0.0015);
    EXPECT_NEAR(m.overshoot, 0.0, 1e-9);
    EXPECT_EQ(m.residualCrossings, 0);
    EXPECT_EQ(m.residualAmplitude, 0.0); // 单调衰减不是振荡
    EXPECT_TRUE(std::isnan(m.tailTorqueRipple));
    EXPECT_TRUE(std::isnan(m.peakTorquePct)); // 没有转矩数据不得报 0
}

TEST(Metrics, OscillationFrequencyAndOvershoot) {
    const auto tail = [](double t) {
        return 0.1 * std::exp(-t / 0.2) * std::cos(2 * std::numbers::pi * 25.0 * t);
    };
    const auto m = AnalyzeMove(Synthetic(-50.0, tail), 0.0, -50.0, 0.01);
    ASSERT_TRUE(m.valid) << m.invalidReason;
    EXPECT_NEAR(m.residualFrequency, 25.0, 1.0);
    EXPECT_GT(m.residualCrossings, 5);
    // 负向运动：越过目标的方向是更负
    EXPECT_NEAR(m.overshoot, 0.1, 0.01);
}

TEST(Metrics, RejectsUnusableData) {
    auto good = Synthetic(50.0, [](double) { return 0.0; });
    EXPECT_TRUE(AnalyzeMove(good, 0.0, 50.0, 0.01).valid);
    EXPECT_FALSE(AnalyzeMove(good, 0.0, 60.0, 0.01).valid);  // 指令没到目标
    EXPECT_FALSE(AnalyzeMove(good, 50.0, 50.0, 0.01).valid); // 无行程
    EXPECT_FALSE(AnalyzeMove(std::span(good).first(5), 0.0, 50.0, 0.01).valid);
    EXPECT_FALSE(AnalyzeMove(std::span(good).first(110), 0.0, 50.0, 0.01).valid); // 尾段太短
    auto gap = good;
    gap.erase(gap.begin() + 150, gap.begin() + 180);
    EXPECT_FALSE(AnalyzeMove(gap, 0.0, 50.0, 0.01).valid);
    auto nan        = good;
    nan[200].actPos = kNaN;
    EXPECT_FALSE(AnalyzeMove(nan, 0.0, 50.0, 0.01).valid);
}

TEST(Metrics, NotSettled) {
    const auto m = AnalyzeMove(Synthetic(50.0, [](double) { return 0.05; }), 0.0, 50.0, 0.01);
    ASSERT_TRUE(m.valid);
    EXPECT_FALSE(m.settled);
    EXPECT_TRUE(std::isnan(m.settlingTime));
    EXPECT_NEAR(m.steadyError, 0.05, 1e-9);
}

TEST(Sim, ReachesTargetAndRespectsProfile) {
    SimRig rig;
    ASSERT_TRUE(rig.driver->MoveAbsolute(100.0, kProfile));
    const auto s    = rig.Advance(1.2);
    double     vMax = 0.0;
    double     aMax = 0.0;
    for (std::size_t i = 1; i < s.size(); ++i) {
        vMax = std::max(vMax, std::abs(s[i].cmdVel));
        aMax = std::max(aMax, std::abs(s[i].cmdVel - s[i - 1].cmdVel) / (s[i].t - s[i - 1].t));
        ASSERT_LE(s[i].cmdPos, 100.0 + 1e-6);
    }
    EXPECT_NEAR(vMax, 200.0, 0.5);
    EXPECT_LT(aMax, 3000.0 * 1.15);
    EXPECT_FALSE(rig.status.moving);
    EXPECT_NEAR(s.back().actPos, 100.0, 0.05);
    EXPECT_DOUBLE_EQ(s.back().cmdPos, 100.0);
}

TEST(Sim, FollowErrorMatchesPositionLoopTheory) {
    // 无前馈的 P 位置环：匀速段跟随误差 = v / Kp
    SimRig rig;
    rig.Set("Pr1.00", 50.0);
    rig.Set("Pr1.01", 60.0);
    const auto m = rig.Move(0.0, 100.0, kProfile);
    ASSERT_TRUE(m.valid) << m.invalidReason;
    EXPECT_NEAR(m.peakFollowError, 200.0 / 50.0, 0.25);
}

TEST(Sim, VelocityFeedForwardCutsFollowError) {
    SimRig     rig;
    const auto before = rig.Move(0.0, 100.0, kProfile);
    rig.Set("Pr1.10", 100.0);
    const auto after = rig.Move(100.0, 0.0, kProfile);
    ASSERT_TRUE(before.valid && after.valid);
    EXPECT_LT(after.peakFollowError, before.peakFollowError * 0.4);
}

TEST(Sim, ExcessiveVelocityGainShowsAsTorqueRipple) {
    SimRig rig;
    rig.Set("Pr1.01", 1500.0);
    rig.Set("Pr1.04", 0.2);
    const auto m = rig.Move(0.0, 50.0, kProfile);
    ASSERT_TRUE(m.valid) << m.invalidReason;
    // 位置几乎看不出问题，必须靠转矩纹波发现。
    EXPECT_LT(m.overshoot, 0.1);
    EXPECT_GT(m.tailTorqueRipple, 30.0);
    const TuningAdvice a = Advise(m, {}, rig.ReadAll(), memory);
    ASSERT_EQ(a.suggestions.size(), 1U);
    EXPECT_EQ(rig.catalog.params[a.suggestions[0].paramIndex].code, "Pr1.01");
    EXPECT_LT(a.suggestions[0].to, a.suggestions[0].from);
    EXPECT_EQ(memory.unstableVelocityGain, 15000);
}

TEST(Advisor, DoesNotRetryKnownUnstableGain) {
    SimRig rig;
    rig.Set("Pr1.00", 200.0); // 位置环拥挤，策略会想提高速度环
    rig.Set("Pr1.01", 70.0);
    rig.Set("Pr1.04", 0.2);
    memory.unstableVelocityGain = 1000;
    memory.torqueFilterThen     = 20;
    MoveMetrics m;
    m.valid              = true;
    const TuningAdvice a = Advise(m, {}, rig.ReadAll(), memory);
    EXPECT_TRUE(a.suggestions.empty()); // 滤波也到底了：说明极限，而不是继续加
    EXPECT_NE(a.summary.find("极限"), std::string::npos);
    memory.torqueFilterThen = 50; // 条件变了，旧上限不再适用
    EXPECT_EQ(Advise(m, {}, rig.ReadAll(), memory).suggestions.size(), 1U);
}

TEST(Sim, SCurveAndStop) {
    SimRig        rig;
    MotionProfile p = kProfile;
    p.sCurveSec     = 0.03;
    ASSERT_TRUE(rig.driver->MoveAbsolute(200.0, p));
    rig.Advance(0.3);
    ASSERT_TRUE(rig.driver->Stop(3000.0));
    const auto s = rig.Advance(0.5);
    EXPECT_FALSE(rig.status.moving);
    EXPECT_LT(s.back().cmdPos, 100.0);
    rig.driver->EmergencyStop();
    rig.Advance(0.05);
    EXPECT_FALSE(rig.status.enabled);
}

TEST(Advisor, NeedsParametersAndDisablesAutoTuning) {
    MoveMetrics m;
    m.valid = true;
    EXPECT_TRUE(Advise(m, {}, ParamSet(Panasonic()), memory).suggestions.empty());

    SimRig rig;
    rig.Set("Pr0.02", 1);
    const TuningAdvice a = Advise(m, {}, rig.ReadAll(), memory);
    ASSERT_EQ(a.suggestions.size(), 1U);
    EXPECT_EQ(rig.catalog.params[a.suggestions[0].paramIndex].code, "Pr0.02");
    EXPECT_EQ(a.suggestions[0].to, 0);
}

TEST(Advisor, NoGainIncreaseWhenSaturatedOrInvalid) {
    SimRig      rig;
    MoveMetrics m;
    EXPECT_TRUE(Advise(m, {}, rig.ReadAll(), memory).suggestions.empty());
    m.valid         = true;
    m.peakTorquePct = 299.0;
    EXPECT_TRUE(Advise(m, {}, rig.ReadAll(), memory).suggestions.empty());
}

TEST(Advisor, SkipsSpecialValues) {
    SimRig   rig;
    ParamSet params = rig.ReadAll();
    params.SetDevice(Index(rig.catalog, "Pr1.00"), 100);
    params.SetDevice(Index(rig.catalog, "Pr1.01"), 1);
    params.SetDevice(Index(rig.catalog, "Pr1.02"), 9998); // 上一档就是 9999 = 保持积分
    params.SetDevice(Index(rig.catalog, "Pr1.00"), 0);    // 不拥挤，走积分分支
    MoveMetrics m;
    m.valid        = true;
    m.settled      = true;
    m.overshoot    = 1.0;
    m.settlingTime = 0.0;
    for (const TuningSuggestion& x : Advise(m, {}, params, memory).suggestions) {
        EXPECT_NE(x.to, 9999);
        EXPECT_NE(x.to, 10000);
    }
}

namespace {

struct LoopResult {
    bool        met    = false;
    bool        gaveUp = false;
    MoveMetrics first, last;
    int         rounds = 0;
};

LoopResult RunLoop(SimRig& rig, const TuningGoal& goal) {
    LoopResult r;
    double     at = 0.0;
    for (; r.rounds < 80 && !r.met && !r.gaveUp; ++r.rounds) {
        const double to = at == 0.0 ? 50.0 : 0.0;
        r.last          = rig.Move(at, to, kProfile, goal.settleBand);
        at              = to;
        EXPECT_TRUE(r.last.valid) << "round " << r.rounds << ": " << r.last.invalidReason;
        EXPECT_FALSE(rig.status.fault);
        if (r.rounds == 0) {
            r.first = r.last;
        }
        const TuningAdvice a = Advise(r.last, goal, rig.ReadAll(), memory);
        r.met                = a.goalMet;
        r.gaveUp             = !a.goalMet && a.suggestions.empty();
        for (const TuningSuggestion& s : a.suggestions) {
            EXPECT_TRUE(rig.driver->Parameters()->Write(rig.catalog.params[s.paramIndex].address, s.to));
        }
    }
    return r;
}

} // namespace

// 端到端：从偏软的初始增益出发，反复“测量 -> 采纳建议”。
TEST(Advisor, ConvergesToReachableGoal) {
    SimRig           rig;
    const LoopResult r = RunLoop(rig, {0.01, 0.05, 0.6});
    EXPECT_TRUE(r.met) << r.rounds;
    EXPECT_GT(r.first.settlingTime, 0.2);
    EXPECT_LE(r.last.settlingTime, 0.05);
    EXPECT_LE(r.last.peakFollowError, 0.6);
}

TEST(Advisor, StopsAtLimitForUnreachableGoal) {
    SimRig           rig;
    const LoopResult r = RunLoop(rig, {0.01, 0.005, 0.6});
    EXPECT_TRUE(r.gaveUp) << r.rounds;
    EXPECT_LT(r.last.tailTorqueRipple, 10.0); // 必须停在稳定状态，而不是失稳点上
    EXPECT_LT(r.last.settlingTime, r.first.settlingTime * 0.3);
}
