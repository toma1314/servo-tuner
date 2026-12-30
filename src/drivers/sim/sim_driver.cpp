#include "drivers/sim/sim_driver.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <map>
#include <numbers>
#include <string>

namespace st {
namespace {

constexpr double kStep         = 1.0 / 16000.0; // 物理积分步长
constexpr int    kControlEvery = 2;             // 控制环 8 kHz
constexpr int    kSampleEvery  = 16;            // 采样 1 kHz
constexpr double kMaxCatchUp   = 0.05;          // 主机卡顿时仿真变慢，而不是一次补算过多
constexpr double kCurrentLag   = 1.2e-4;        // 电流环等效时间常数 s
constexpr double kTwoPi        = 2.0 * std::numbers::pi;

class SimDriver final : public IAxisDriver, public IParameterPort {
public:
    SimDriver(ParamCatalog catalog, SimConfig config, std::function<double()> now)
        : catalog_(std::move(catalog)), cfg_(config), now_(std::move(now)) {
        const double jm = cfg_.rotorInertia;
        const double jl = cfg_.loadInertia;
        const double wr = kTwoPi * cfg_.resonanceHz;
        stiffness_      = wr * wr * jm * jl / (jm + jl);
        shaftDamping_   = 0.04 * 2.0 * std::sqrt(stiffness_ * jm * jl / (jm + jl));
        for (const ParamDef& d : catalog_.params) {
            values_[Key(d.address)] = d.min > 0 ? d.min : 0;
        }
        SetRole("inertia_ratio", 100.0 * jl / jm);
        SetRole("torque_limit", 300.0);
        SetRole("position_gain", 40.0);
        SetRole("velocity_gain", 18.0);
        SetRole("velocity_integral", 31.0);
        SetRole("torque_filter", 1.0);
        SetRole("notch_frequency", 5000.0);
        LoadGains();
    }

    Result Connect() override {
        connected_ = true;
        lastNow_   = now_();
        return Result::Ok();
    }

    void Disconnect() noexcept override {
        connected_ = false;
        enabled_   = false;
    }

    [[nodiscard]] DriverInfo Info() const override {
        DriverInfo i;
        i.name                       = "仿真轴";
        i.identity                   = "双惯量丝杠模组，参数表：" + catalog_.title;
        i.vendorId                   = catalog_.vendorId;
        i.samplePeriod               = kStep * kSampleEvery;
        i.simulated                  = true;
        i.hasTorque                  = true;
        i.canSaveParameters          = true;
        i.parameterWriteNeedsDisable = false;
        return i;
    }

    Result Enable() override {
        if (fault_) {
            return Result::Fail("仿真驱动器处于报警状态");
        }
        // 先让规划器对齐实际位置再上使能，避免跳动；与实卡流程一致。
        ResetPlanner(ActualMm());
        integral_  = 0.0;
        torqueCmd_ = 0.0;
        enabled_   = true;
        return Result::Ok();
    }

    Result Disable() override {
        enabled_ = false;
        ResetPlanner(ActualMm());
        return Result::Ok();
    }

    Result ClearFault() override {
        fault_     = false;
        errorCode_ = 0;
        return Result::Ok();
    }

    Result SetZeroHere(double softNeg, double softPos) override {
        const double offset = ActualMm();
        const double plan   = planPos_ - offset;
        zeroMm_ += offset;
        ResetPlanner(enabled_ ? plan : 0.0);
        softNeg_    = softNeg;
        softPos_    = softPos;
        referenced_ = true;
        return Result::Ok();
    }

    Result MoveAbsolute(double target, const MotionProfile& p) override {
        if (!enabled_) {
            return Result::Fail("未使能");
        }
        SetProfile(p);
        target_ = target;
        return Result::Ok();
    }

    Result JogLease(double v, double horizonSec, const MotionProfile& p) override {
        if (!enabled_) {
            return Result::Fail("未使能");
        }
        MotionProfile q = p;
        q.velocity      = std::abs(v);
        SetProfile(q);
        target_ = planPos_ + v * horizonSec + std::copysign(v * v / (2.0 * p.deceleration), v);
        if (referenced_) {
            target_ = std::clamp(target_, softNeg_, softPos_);
        }
        return Result::Ok();
    }

    Result Stop(double deceleration) override {
        dec_    = deceleration;
        target_ = planPos_ + std::copysign(planVel_ * planVel_ / (2.0 * dec_), planVel_);
        return Result::Ok();
    }

    void EmergencyStop() noexcept override {
        enabled_ = false; // 物理模型中断使能即动态制动
        ResetPlanner(ActualMm());
    }

    Result Poll(std::vector<Sample>& out, AxisStatus& s) override {
        const double now = now_();
        pending_ += std::clamp(now - lastNow_, 0.0, kMaxCatchUp);
        lastNow_ = now;
        while (pending_ >= kStep) {
            pending_ -= kStep;
            StepOnce(out);
        }
        s            = {};
        s.online     = connected_;
        s.enabled    = enabled_;
        s.moving     = enabled_ && (planVel_ != 0.0 || planPos_ != target_ || !SmoothingFlushed());
        s.fault      = fault_;
        s.referenced = referenced_;
        s.errorCode  = errorCode_;
        s.statusword = fault_ ? 0x0008 : (enabled_ ? 0x0237 : 0x0250);
        return Result::Ok();
    }

    [[nodiscard]] IParameterPort* Parameters() noexcept override { return this; }

    ParamReadResult Read(const ParamAddress& a) override {
        const auto it = values_.find(Key(a));
        if (it == values_.end()) {
            return {Result::Fail("对象不存在"), 0};
        }
        return {Result::Ok(), it->second};
    }

    Result Write(const ParamAddress& a, std::int64_t raw) override {
        for (const ParamDef& d : catalog_.params) {
            if (d.address == a) {
                if (d.access != ParamAccess::ReadWrite) {
                    return Result::Fail("对象禁止写入");
                }
                if (raw < d.min || raw > d.max) {
                    return Result::Fail("数值超出对象范围");
                }
                values_[Key(a)] = raw;
                LoadGains();
                return Result::Ok();
            }
        }
        return Result::Fail("对象不存在");
    }

    Result SaveToNonVolatile() override { return Result::Ok("仿真：无实际固化"); }

private:
    static std::uint32_t Key(const ParamAddress& a) {
        return (static_cast<std::uint32_t>(a.index) << 8U) | a.subindex;
    }

    void SetRole(std::string_view role, double display) {
        if (const auto i = catalog_.IndexOfRole(role)) {
            const ParamDef& d       = catalog_.params[*i];
            values_[Key(d.address)] = d.ToRaw(display);
        }
    }

    [[nodiscard]] double Role(std::string_view role, double fallback) const {
        const auto i = catalog_.IndexOfRole(role);
        if (!i) {
            return fallback;
        }
        const ParamDef& d = catalog_.params[*i];
        return d.ToDisplay(values_.at(Key(d.address)));
    }

    void LoadGains() {
        kp_                 = Role("position_gain", 25.0);
        const double jTotal = cfg_.rotorInertia * (1.0 + Role("inertia_ratio", 500.0) / 100.0);
        kv_                 = kTwoPi * Role("velocity_gain", 18.0) * jTotal;
        const double tiMs   = Role("velocity_integral", 31.0);
        ti_                 = tiMs >= 999.9 ? 0.0 : tiMs * 1e-3; // 9999/10000：不再累积
        tf_                 = Role("torque_filter", 1.0) * 1e-3;
        velFf_              = Role("velocity_ff", 0.0) / 100.0;
        torqueFf_           = Role("torque_ff", 0.0) / 100.0 * jTotal;
        const double limit  = Role("torque_limit", 300.0);
        torqueLimit_        = std::min(limit, 300.0) / 100.0 * cfg_.ratedTorqueNm;
        const double notch  = Role("notch_frequency", 5000.0);
        notchOn_            = notch < 3000.0;
        if (notchOn_) { // RBJ 陷波双二阶，Q = 1
            const double w     = kTwoPi * notch * kStep * kControlEvery;
            const double alpha = std::sin(w) / 2.0;
            const double a0    = 1.0 + alpha;
            nb0_               = 1.0 / a0;
            nb1_               = -2.0 * std::cos(w) / a0;
            na2_               = (1.0 - alpha) / a0;
        }
    }

    [[nodiscard]] double MmPerRad() const { return cfg_.leadMmPerRev / kTwoPi; }
    [[nodiscard]] double ActualMm() const { return motorPos_ * MmPerRad() - zeroMm_; }

    void SetProfile(const MotionProfile& p) {
        vMax_ = p.velocity;
        acc_  = p.acceleration;
        dec_  = p.deceleration;
        // 只在静止时改变平滑长度，运动中改变会造成指令跳变。
        if (planVel_ == 0.0 && SmoothingFlushed()) {
            smooth_ = std::max(1, static_cast<int>(std::lround(p.sCurveSec / (kStep * kControlEvery))));
            window_.assign(static_cast<std::size_t>(smooth_), planPos_);
            windowSum_ = planPos_ * smooth_;
            windowPos_ = 0;
        }
    }

    [[nodiscard]] bool SmoothingFlushed() const { return cmdPos_ == planPos_; }

    void ResetPlanner(double pos) noexcept {
        planPos_ = target_ = cmdPos_ = pos;
        planVel_ = cmdVel_ = cmdAcc_ = 0.0;
        std::ranges::fill(window_, pos);
        windowSum_    = pos * static_cast<double>(window_.size());
        settledSteps_ = 0;
    }

    void Plan(double dt) {
        const double dist = target_ - planPos_;
        // 离散化后的最大可减速速度，留一步余量避免越过目标。
        const double vStop = std::sqrt(2.0 * dec_ * std::abs(dist));
        const double want  = std::copysign(std::min(vMax_, vStop), dist);
        const double rate  = (std::abs(want) < std::abs(planVel_) || want * planVel_ < 0.0) ? dec_ : acc_;
        const double next  = planVel_ + std::clamp(want - planVel_, -rate * dt * 1.05, rate * dt * 1.05);
        if (std::abs(dist) <= std::abs(next) * dt + 1e-9 && std::abs(next) <= dec_ * dt * 4.0) {
            planPos_ = target_;
            planVel_ = 0.0;
        } else {
            planVel_ = next;
            planPos_ += next * dt;
        }
        double smoothed = planPos_;
        if (window_.size() > 1) {
            windowSum_ += planPos_ - window_[windowPos_];
            window_[windowPos_] = planPos_;
            windowPos_          = (windowPos_ + 1) % window_.size();
            smoothed            = windowSum_ / static_cast<double>(window_.size());
        }
        // 平滑窗排空后消除累积舍入误差，让“到位”可以精确判断。
        settledSteps_ = planVel_ == 0.0 && planPos_ == target_ ? settledSteps_ + 1 : 0;
        if (settledSteps_ > window_.size()) {
            smoothed   = planPos_;
            windowSum_ = planPos_ * static_cast<double>(window_.size());
        }
        const double v = (smoothed - cmdPos_) / dt;
        cmdAcc_        = (v - cmdVel_) / dt;
        cmdVel_        = v;
        cmdPos_        = smoothed;
    }

    void Control(double dt) {
        const double toRad  = 1.0 / MmPerRad();
        const double err    = cmdPos_ - ActualMm();
        const double velRef = (kp_ * err + velFf_ * cmdVel_) * toRad;
        const double velErr = velRef - motorVel_;
        const double p      = kv_ * velErr;
        const double ff     = torqueFf_ * cmdAcc_ * toRad;
        const double raw    = p + integral_ + ff;
        const double sat    = std::clamp(raw, -torqueLimit_, torqueLimit_);
        if (ti_ > 0.0 && (raw == sat || velErr * raw < 0.0)) { // 抗积分饱和
            integral_ += p * dt / ti_;
        }
        double out = sat;
        if (notchOn_) {
            const double y = nb0_ * sat + nb1_ * nx1_ + nb0_ * nx2_ - nb1_ * ny1_ - na2_ * ny2_;
            nx2_           = nx1_;
            nx1_           = sat;
            ny2_           = ny1_;
            ny1_           = y;
            out            = y;
        }
        torqueCmd_ += (out - torqueCmd_) * (1.0 - std::exp(-dt / std::max(tf_, 1e-5)));
        if (std::abs(err) > cfg_.followErrorTrip) {
            fault_     = true;
            errorCode_ = 0x8611; // CiA 402：跟随误差过大
            enabled_   = false;
        }
    }

    void StepOnce(std::vector<Sample>& out) {
        ++tick_;
        time_ += kStep;
        if (tick_ % kControlEvery == 0) {
            const double dt = kStep * kControlEvery;
            torqueRef_      = torqueCmd_; // 上一拍算出的转矩这一拍才输出：一拍计算延时
            if (enabled_) {
                Plan(dt);
                Control(dt);
            }
            if (!enabled_) {
                ResetPlanner(ActualMm());
                integral_  = 0.0;
                torqueCmd_ = -std::clamp(motorVel_ * 0.01, -torqueLimit_, torqueLimit_); // 动态制动
            }
        }
        torqueOut_ += (torqueRef_ - torqueOut_) * (kStep / kCurrentLag);
        // 半隐式欧拉。静摩擦：速度足够小且合力不足以克服时保持静止。
        const double shaft    = stiffness_ * (motorPos_ - loadPos_) + shaftDamping_ * (motorVel_ - loadVel_);
        const double friction = cfg_.viscousNmSec * loadVel_ + cfg_.coulombNm * std::tanh(loadVel_ / 0.5);
        motorVel_ += (torqueOut_ - shaft) / cfg_.rotorInertia * kStep;
        loadVel_ += (shaft - friction) / cfg_.loadInertia * kStep;
        motorPos_ += motorVel_ * kStep;
        loadPos_ += loadVel_ * kStep;
        if (tick_ % kSampleEvery == 0) {
            Sample s;
            s.t         = time_;
            s.cmdPos    = cmdPos_;
            s.actPos    = ActualMm();
            s.cmdVel    = cmdVel_;
            s.actVel    = motorVel_ * MmPerRad();
            s.followErr = s.cmdPos - s.actPos;
            s.torquePct = torqueOut_ / cfg_.ratedTorqueNm * 100.0;
            out.push_back(s);
        }
    }

    ParamCatalog                          catalog_;
    SimConfig                             cfg_;
    std::function<double()>               now_;
    std::map<std::uint32_t, std::int64_t> values_;

    double stiffness_ = 0.0, shaftDamping_ = 0.0;
    double kp_ = 0.0, kv_ = 0.0, ti_ = 0.0, tf_ = 0.0, velFf_ = 0.0, torqueFf_ = 0.0, torqueLimit_ = 0.0;
    bool   notchOn_ = false;
    double nb0_ = 1.0, nb1_ = 0.0, na2_ = 0.0, nx1_ = 0.0, nx2_ = 0.0, ny1_ = 0.0, ny2_ = 0.0;

    double motorPos_ = 0.0, motorVel_ = 0.0, loadPos_ = 0.0, loadVel_ = 0.0;      // rad
    double integral_ = 0.0, torqueCmd_ = 0.0, torqueRef_ = 0.0, torqueOut_ = 0.0; // Nm

    double              target_ = 0.0, planPos_ = 0.0, planVel_ = 0.0; // mm，零点坐标系
    double              cmdPos_ = 0.0, cmdVel_ = 0.0, cmdAcc_ = 0.0;
    double              vMax_ = 1.0, acc_ = 100.0, dec_ = 100.0;
    int                 smooth_ = 1;
    std::vector<double> window_{0.0};
    double              windowSum_    = 0.0;
    std::size_t         windowPos_    = 0;
    std::size_t         settledSteps_ = 0;
    double              zeroMm_ = 0.0, softNeg_ = 0.0, softPos_ = 0.0;

    bool          connected_ = false, enabled_ = false, fault_ = false, referenced_ = false;
    std::uint16_t errorCode_ = 0;
    std::uint64_t tick_      = 0;
    double        time_ = 0.0, lastNow_ = 0.0, pending_ = 0.0;
};

} // namespace

std::unique_ptr<IAxisDriver> MakeSimDriver(ParamCatalog catalog, SimConfig config,
                                           std::function<double()> now) {
    if (!now) {
        now = [] {
            return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
        };
    }
    return std::make_unique<SimDriver>(std::move(catalog), config, std::move(now));
}

} // namespace st
