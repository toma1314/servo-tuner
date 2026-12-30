#include "drivers/pci400/pci400_driver.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <optional>
#include <string>
#include <thread>
#include <utility>

namespace st {
namespace {

constexpr std::uint16_t kCsp           = 8;
constexpr std::uint16_t kOp            = 8;
constexpr std::uint16_t kAxisTypeEcat  = 3;
constexpr double        kMaxPulseRate  = 9.5e6; // 硬件上限 10 MHz，留 5% 裕度
constexpr double        kMinRampSec    = 0.005;
constexpr std::int64_t  kPulseGuard    = 1024;
constexpr std::uint32_t kSaveSignature = 0x65766173; // "save"
constexpr auto          kSaveCooldown  = std::chrono::seconds(10);

constexpr std::uint16_t kErrorCode  = 0x603F;
constexpr std::uint16_t kStatusword = 0x6041;
constexpr std::uint16_t kPosition   = 0x6064;
constexpr std::uint16_t kTorque     = 0x6077;
constexpr std::uint16_t kInputs     = 0x60FD;

bool IsOperationEnabled(std::uint32_t sw) {
    return (sw & 0x006FU) == 0x0027U;
}

bool IsFault(std::uint32_t sw) {
    return (sw & 0x0008U) != 0U;
}

std::string Hex(std::uint32_t v) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "0x%04X", static_cast<unsigned>(v));
    return buf;
}

Result Check(std::uint32_t rc, const char* what) {
    return rc == 0U ? Result::Ok() : Result::Fail(std::string(what) + " 返回错误码 " + std::to_string(rc));
}

// 驱动层兜底：无论参数目录怎么写，这些对象都不允许经通用通道写入。
bool IsForbiddenWrite(std::uint16_t index) {
    return index == 0x3504 || index == 0x1010 || index == 0x1011;
}

class Pci400Driver final : public IAxisDriver, public IParameterPort {
public:
    Pci400Driver(Pci400Api api, Pci400Config config, SleepFn sleep)
        : api_(std::move(api)), cfg_(config), sleep_(std::move(sleep)) {}

    ~Pci400Driver() override { Disconnect(); }

    Result Connect() override {
        if (!std::isfinite(cfg_.countsPerUnit) || cfg_.countsPerUnit <= 0.0) {
            return Result::Fail("位置当量必须大于 0");
        }
        const int rc = api_.card_init_one(cfg_.card);
        if (rc < 0 || api_.card_ifopened(cfg_.card) == 0U) {
            return Result::Fail("未检测到 PCI400 板卡（返回 " + std::to_string(rc) + "）");
        }
        open_ = true;
        // 必须在改动任何板卡配置之前检查，避免影响正在运行的设备。
        if (AxisEnabled()) {
            return Result::Fail("轴已被其他程序使能，拒绝接管；请先在原程序中断使能");
        }
        // 清掉上次遗留的软限位：零点尚未建立，旧限位的坐标没有意义。
        if (Result r = Check(api_.config_softlimit_ex(cfg_.card, cfg_.axis, 0, 0, 0, 0, 0), "清除软限位"); !r) {
            return r;
        }
        if (Result r = ConfigurePins(); !r) {
            return r;
        }
        if (Result r = StartBus(); !r) {
            return r;
        }
        if (Result r =
                Check(api_.ect_set_axistype(cfg_.card, cfg_.port, cfg_.axis, kAxisTypeEcat), "设置轴类型");
            !r) {
            return r;
        }
        if (Result r = Check(api_.ect_set_axismap(cfg_.card, cfg_.port, cfg_.slave, cfg_.axis), "轴映射"); !r) {
            return r;
        }
        // 总线初始化可能重置本地轴 IO 设置，再下发一次。
        if (Result r = ConfigurePins(); !r) {
            return r;
        }
        std::array<std::uint32_t, 64> info{}; // 头文件未注明长度，按实机使用的 16 个留足余量
        if (api_.ect_get_slaveinfo(cfg_.card, cfg_.port, cfg_.slave, info.data()) == 0U) {
            vendorId_    = info[2];
            productCode_ = info[3];
        }
        std::uint32_t torque = 0;
        hasTorque_           = ReadPdo(kTorque, 16, torque);
        t0_                  = std::chrono::steady_clock::now();
        velocityBase_.reset();
        return Result::Ok();
    }

    void Disconnect() noexcept override {
        if (!open_) {
            return;
        }
        if (ownsEnable_) {
            StopAndDisable();
        }
        // 不关闭总线：直接断帧会触发驱动器通信类报警，且可能影响同卡其他轴。
        (void)api_.card_close_one(cfg_.card);
        open_       = false;
        referenced_ = false;
    }

    [[nodiscard]] DriverInfo Info() const override {
        DriverInfo i;
        i.name     = "恒昱 PCI400";
        i.identity = "DLL " + Hex(api_.get_lib_version()) + "，从站 " + std::to_string(cfg_.slave) + "，厂商 " +
                     Hex(vendorId_) + "，产品 " + Hex(productCode_);
        i.vendorId                   = vendorId_;
        i.productCode                = productCode_;
        i.samplePeriod               = 0.001;
        i.hasTorque                  = hasTorque_;
        i.canSaveParameters          = true;
        i.parameterWriteNeedsDisable = true;
        return i;
    }

    Result Enable() override {
        if (Result r = AlignPlanner(); !r) {
            return r;
        }
        if (Result r = Check(api_.ect_set_axis_enable(cfg_.card, cfg_.axis, 1), "使能"); !r) {
            return r;
        }
        ownsEnable_ = true;
        for (int i = 0; i < 200; ++i) {
            std::uint32_t sw = 0;
            if (ReadPdo(kStatusword, 16, sw) && IsOperationEnabled(sw)) {
                std::uint16_t mode = 0;
                if (api_.ect_get_axis_opmode(cfg_.card, cfg_.port, cfg_.axis, &mode) == 0U && mode == kCsp) {
                    return Result::Ok();
                }
                StopAndDisable();
                return Result::Fail("使能后运行模式不是 CSP，已断使能");
            }
            sleep_(1);
        }
        StopAndDisable();
        return Result::Fail("200 ms 内驱动器未进入 Operation Enabled，已断使能");
    }

    Result Disable() override {
        StopAndDisable();
        return AxisEnabled() ? Result::Fail("板卡仍报告轴使能") : Result::Ok();
    }

    Result ClearFault() override {
        if (AxisEnabled()) {
            return Result::Fail("请先断使能");
        }
        return Check(api_.ect_clear_axis_errorcode(cfg_.card, cfg_.port, cfg_.axis), "清除报警");
    }

    Result SetZeroHere(double softNeg, double softPos) override {
        std::uint32_t raw = 0;
        if (!ReadPdo(kPosition, 32, raw)) {
            return Result::Fail("读取实际位置失败");
        }
        const auto offset = static_cast<std::int64_t>(static_cast<std::int32_t>(raw));
        const auto neg    = ToPulses(softNeg, offset);
        const auto pos    = ToPulses(softPos, offset);
        if (!neg || !pos) {
            return Result::Fail("软限位换算后超出板卡 32 位脉冲范围，请减小行程或调整电子齿轮比");
        }
        // 头文件未说明 source_sel / SL_action 的含义；取 0, 0 与 mechSight 实机配置一致。
        if (Result r = Check(api_.config_softlimit_ex(cfg_.card, cfg_.axis, 1, 0, 0, *neg, *pos), "设置软限位");
            !r) {
            return r;
        }
        zeroPulses_ = offset;
        softNeg_    = *neg;
        softPos_    = *pos;
        referenced_ = true;
        return Result::Ok();
    }

    Result MoveAbsolute(double target, const MotionProfile& p) override {
        if (!referenced_) {
            return Result::Fail("零点未建立");
        }
        const auto pulses = ToPulses(target, zeroPulses_);
        if (!pulses || *pulses < softNeg_ || *pulses > softPos_) {
            return Result::Fail("目标脉冲超出软限位");
        }
        if (Result r = RequireCsp(); !r) {
            return r;
        }
        if (Result r = ApplyProfile(p); !r) {
            return r;
        }
        jogTarget_.reset();
        return Check(api_.pmove(Axis(), *pulses, 1), "定位");
    }

    Result JogLease(double v, double horizonSec, const MotionProfile& p) override {
        if (Result r = RequireCsp(); !r) {
            return r;
        }
        const bool idle = api_.check_done(Axis()) != 0;
        if (jogTarget_ && (v * jogVelocity_ < 0.0 || std::abs(v - jogVelocity_) > 1e-6)) {
            jogTarget_.reset();
            return Stop(p.deceleration); // 换向或变速：先停，停稳后由下一次续期重新启动
        }
        if (!jogTarget_ && !idle) {
            return Result::Ok(); // 等待上一段减速结束
        }
        const double cmd    = PlannerPosition();
        const double travel = v * horizonSec + std::copysign(v * v / (2.0 * p.deceleration), v);
        auto         target = ToPulses(cmd + travel, zeroPulses_);
        if (!target) {
            return Result::Fail("点动目标超出板卡脉冲范围");
        }
        if (referenced_) {
            target = std::clamp(*target, softNeg_, softPos_);
        }
        if (!jogTarget_ || idle) {
            MotionProfile q = p;
            q.velocity      = std::abs(v);
            if (Result r = ApplyProfile(q); !r) {
                return r;
            }
            if (Result r = Check(api_.pmove(Axis(), *target, 1), "点动"); !r) {
                return r;
            }
        } else if (v > 0.0 ? *target > *jogTarget_ : *target < *jogTarget_) {
            if (Result r = Check(api_.reset_target_position(Axis(), *target), "点动续期"); !r) {
                return r;
            }
        }
        jogTarget_   = *target;
        jogVelocity_ = v;
        return Result::Ok();
    }

    Result Stop(double deceleration) override {
        jogTarget_.reset();
        if (api_.check_done(Axis()) != 0) {
            return Result::Ok();
        }
        const double speed = std::abs(api_.read_current_speed(Axis())) / cfg_.countsPerUnit;
        const double tdec  = std::clamp(deceleration > 0.0 ? speed / deceleration : 0.05, kMinRampSec, 1.0);
        return Check(api_.decel_stop(Axis(), tdec), "减速停止");
    }

    void EmergencyStop() noexcept override {
        jogTarget_.reset();
        // 无论前一步是否成功都继续往下执行，最终必须关使能。
        (void)api_.emg_stop(cfg_.card);
        (void)api_.imd_stop(Axis());
        (void)api_.ect_set_axis_enable(cfg_.card, cfg_.axis, 0);
        ownsEnable_ = false;
    }

    Result Poll(std::vector<Sample>& out, AxisStatus& s) override {
        std::uint32_t sw = 0, pos = 0, err = 0, torque = 0, di = 0;
        if (!ReadPdo(kStatusword, 16, sw) || !ReadPdo(kPosition, 32, pos)) {
            return Result::Fail("读取 PDO 失败");
        }
        const bool    hasErr   = ReadPdo(kErrorCode, 16, err);
        const bool    hasDi    = ReadPdo(kInputs, 32, di);
        const bool    hasTrq   = hasTorque_ && ReadPdo(kTorque, 16, torque);
        std::uint16_t state    = 0;
        const bool    hasState = api_.ect_get_slave_state(cfg_.card, cfg_.port, cfg_.slave, &state, 5) == 0U;
        stateFailures_         = hasState ? 0 : stateFailures_ + 1;
        const std::uint32_t io = api_.axis_io_status(Axis());

        s            = {};
        s.online     = hasState ? state == kOp : stateFailures_ < 3;
        s.enabled    = IsOperationEnabled(sw);
        s.moving     = api_.check_done(Axis()) == 0;
        s.fault      = IsFault(sw);
        s.statusword = static_cast<std::uint16_t>(sw);
        s.errorCode  = hasErr ? static_cast<std::uint16_t>(err) : 0;
        s.referenced = referenced_;
        s.negLimit   = hasDi && (di & 0x1U) != 0U;
        s.posLimit   = hasDi && (di & 0x2U) != 0U;
        s.homeSensor = hasDi && (di & 0x4U) != 0U;
        s.estop      = cfg_.emgWired && (io & 0x8U) == 0U; // 常闭回路：低电平 = 触发

        Sample x;
        x.t                = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0_).count();
        const auto actual  = static_cast<std::int64_t>(static_cast<std::int32_t>(pos));
        x.actPos           = static_cast<double>(actual - zeroPulses_) / cfg_.countsPerUnit;
        x.cmdPos           = PlannerPosition();
        const double speed = api_.read_current_speed(Axis());
        if (!s.moving) {
            x.cmdVel = 0.0;
        } else if (std::isfinite(speed) && std::abs(speed) <= kMaxPulseRate * 1.5) {
            x.cmdVel = speed / cfg_.countsPerUnit;
        }
        // 用规划位置减实际位置，而不是 0x60F4：部分 PDO 映射把它截断为 16 位，大误差时会回绕。
        x.followErr = s.enabled ? x.cmdPos - x.actPos : kNaN;
        x.actVel    = EstimateVelocity(x.t, x.actPos);
        if (hasTrq) {
            x.torquePct = static_cast<std::int16_t>(torque & 0xFFFFU) * 0.1; // 0x6077 单位 0.1%
        }
        out.push_back(x);
        return Result::Ok();
    }

    [[nodiscard]] IParameterPort* Parameters() noexcept override { return this; }

    ParamReadResult Read(const ParamAddress& a) override {
        if (api_.check_done(Axis()) == 0) {
            return {Result::Fail("运动中禁止读取 SDO"), 0};
        }
        std::uint32_t raw = 0;
        if (Result r =
                Check(api_.ect_read_sdo(cfg_.card, cfg_.port, cfg_.slave, a.index, a.subindex, a.bits, &raw),
                      "读 SDO");
            !r) {
            return {Result::Fail(Hex(a.index) + " " + r.message), 0};
        }
        return {Result::Ok(), Decode(raw, a)};
    }

    Result Write(const ParamAddress& a, std::int64_t value) override {
        if (IsForbiddenWrite(a.index)) {
            return Result::Fail(Hex(a.index) + " 永久禁止写入");
        }
        if (AxisEnabled() || api_.check_done(Axis()) == 0) {
            return Result::Fail("写 SDO 要求轴静止且断使能");
        }
        const std::uint32_t mask = a.bits >= 32 ? 0xFFFFFFFFU : (1U << a.bits) - 1U;
        const auto          raw  = static_cast<std::uint32_t>(static_cast<std::uint64_t>(value)) & mask;
        return Check(api_.ect_write_sdo(cfg_.card, cfg_.port, cfg_.slave, a.index, a.subindex, a.bits, raw),
                     "写 SDO");
    }

    Result SaveToNonVolatile() override {
        if (AxisEnabled() || api_.check_done(Axis()) == 0) {
            return Result::Fail("固化要求轴静止且断使能");
        }
        const auto now = std::chrono::steady_clock::now();
        if (lastSave_ && now - *lastSave_ < kSaveCooldown) {
            return Result::Fail("距上次固化不足 10 秒，为避免 EEPROM 磨损请稍候");
        }
        if (Result r =
                Check(api_.ect_write_sdo(cfg_.card, cfg_.port, cfg_.slave, 0x1010, 1, 32, kSaveSignature),
                      "写 0x1010:01");
            !r) {
            return r;
        }
        lastSave_ = now;
        return Result::Ok();
    }

private:
    // 单轴函数使用全局轴号：卡号 * 64 + 轴号。
    [[nodiscard]] std::uint16_t Axis() const noexcept {
        return static_cast<std::uint16_t>(cfg_.card * 64U + cfg_.axis);
    }

    [[nodiscard]] bool AxisEnabled() const { return api_.ect_get_axisenable(cfg_.card, cfg_.axis) != 0U; }

    bool ReadPdo(std::uint16_t index, std::uint16_t bits, std::uint32_t& out) const {
        return api_.ect_read_txpdo(cfg_.card, cfg_.port, cfg_.slave, index, 0, bits, &out) == 0U;
    }

    static std::int64_t Decode(std::uint32_t raw, const ParamAddress& a) {
        if (a.bits == 8) {
            raw &= 0xFFU;
            return a.isSigned ? static_cast<std::int8_t>(raw) : static_cast<std::int64_t>(raw);
        }
        if (a.bits == 16) {
            raw &= 0xFFFFU;
            return a.isSigned ? static_cast<std::int16_t>(raw) : static_cast<std::int64_t>(raw);
        }
        return a.isSigned ? static_cast<std::int32_t>(raw) : static_cast<std::int64_t>(raw);
    }

    [[nodiscard]] std::optional<std::int32_t> ToPulses(double units, std::int64_t offset) const {
        const double     pulses = units * cfg_.countsPerUnit + static_cast<double>(offset);
        constexpr double kLimit = 2147483647.0 - static_cast<double>(kPulseGuard);
        if (!std::isfinite(pulses) || std::abs(pulses) > kLimit) {
            return std::nullopt;
        }
        return static_cast<std::int32_t>(std::llround(pulses));
    }

    [[nodiscard]] double PlannerPosition() const {
        return static_cast<double>(static_cast<std::int64_t>(api_.get_position(Axis())) - zeroPulses_) /
               cfg_.countsPerUnit;
    }

    Result ConfigurePins() {
        // 总线伺服的报警与限位走 PDO；未接线的板卡本地脉冲轴输入若保持启用，会锁死规划器。
        const std::uint16_t emg = cfg_.emgWired ? 1 : 0;
        for (const Result& r : {Check(api_.config_EMG_PIN(cfg_.card, emg, 0), "配置 EMG"),
                                Check(api_.config_ALM_PIN(Axis(), 0, 0, 0), "配置 ALM"),
                                Check(api_.config_EL_PIN(Axis(), 0, 0, 0), "配置 EL"),
                                Check(api_.config_INP_PIN(Axis(), 0, 0), "配置 INP")}) {
            if (!r) {
                return r;
            }
        }
        return Result::Ok();
    }

    Result StartBus() {
        std::uint16_t master = 0;
        std::uint16_t slave  = 0;
        const bool inOp = api_.ect_get_master_state(cfg_.card, cfg_.port, &master, 10) == 0U && master == kOp &&
                          api_.ect_get_slave_state(cfg_.card, cfg_.port, cfg_.slave, &slave, 10) == 0U &&
                          slave == kOp;
        // 总线已在运行就直接复用，绝不擅自关闭：同一总线上可能有其他轴正在工作。
        if (inOp) {
            return Result::Ok();
        }
        if (cfg_.pdoType != 0) {
            if (Result r = Check(api_.ect_set_slave_pdotype(cfg_.card, cfg_.port, cfg_.slave, cfg_.pdoType),
                                 "设置 PDO 类型");
                !r) {
                return r;
            }
        }
        std::uint16_t                  axes = 0;
        std::array<std::uint16_t, 128> slaves{};
        std::array<std::uint16_t, 128> modules{};
        return Check(api_.ect_bus_init(cfg_.card, cfg_.port, &axes, slaves.data(), modules.data()),
                     "总线初始化");
    }

    Result RequireCsp() {
        std::uint16_t mode = 0;
        if (Result r = Check(api_.ect_get_axis_opmode(cfg_.card, cfg_.port, cfg_.axis, &mode), "读取运行模式");
            !r) {
            return r;
        }
        return mode == kCsp ? Result::Ok() : Result::Fail("当前不是 CSP 模式");
    }

    Result AlignPlanner() {
        std::uint16_t mode = 0;
        if (api_.ect_get_axis_opmode(cfg_.card, cfg_.port, cfg_.axis, &mode) != 0U || mode != kCsp) {
            if (Result r = Check(api_.ect_set_axis_opmode(cfg_.card, cfg_.port, cfg_.axis, kCsp), "切换 CSP");
                !r) {
                return r;
            }
        }
        std::uint32_t raw = 0;
        if (!ReadPdo(kPosition, 32, raw)) {
            return Result::Fail("使能前读取 0x6064 失败");
        }
        const auto actual = static_cast<std::int32_t>(raw);
        if (Result r = Check(api_.set_position(Axis(), actual), "对齐规划位置"); !r) {
            return r;
        }
        const std::int32_t readback = api_.get_position(Axis());
        if (readback != actual) {
            return Result::Fail("规划位置对齐后读回不一致，拒绝使能");
        }
        return Result::Ok();
    }

    Result ApplyProfile(const MotionProfile& p) {
        const double pps = p.velocity * cfg_.countsPerUnit;
        if (pps > kMaxPulseRate) {
            char buf[96];
            std::snprintf(buf, sizeof(buf), "速度超过板卡脉冲上限，当前当量下最大 %.2f",
                          kMaxPulseRate / cfg_.countsPerUnit);
            return Result::Fail(buf); // 不静默降速：否则整定数据与用户设定不符
        }
        const double tacc = std::max(kMinRampSec, p.velocity / p.acceleration);
        const double tdec = std::max(kMinRampSec, p.velocity / p.deceleration);
        if (Result r =
                Check(api_.set_profile_ex(Axis(), 0.0, std::max(1.0, pps), 0.0, tacc, tdec), "设置速度曲线");
            !r) {
            return r;
        }
        return Check(api_.set_s_profile(Axis(), p.sCurveSec), "设置 S 曲线");
    }

    void StopAndDisable() noexcept {
        jogTarget_.reset();
        std::uint32_t sw      = 0;
        const bool    healthy = ReadPdo(kStatusword, 16, sw) && !IsFault(sw);
        if (healthy && api_.check_done(Axis()) == 0) {
            (void)api_.decel_stop(Axis(), 0.03);
            for (int i = 0; i < 150 && api_.check_done(Axis()) == 0; ++i) {
                if (ReadPdo(kStatusword, 16, sw) && IsFault(sw)) {
                    break;
                }
                sleep_(2);
            }
        }
        (void)api_.imd_stop(Axis());
        (void)api_.ect_set_axis_enable(cfg_.card, cfg_.axis, 0);
        ownsEnable_ = false;
    }

    // PDO 映射不含 0x606C，用约 4 ms 窗口的位置差分估计速度。
    double EstimateVelocity(double t, double pos) {
        if (!velocityBase_) {
            velocityBase_.emplace();
            velocityBase_->fill({t, pos});
            return kNaN;
        }
        auto&      ring     = *velocityBase_;
        const auto oldest   = ring[velocityHead_];
        ring[velocityHead_] = {t, pos};
        velocityHead_       = (velocityHead_ + 1) % ring.size();
        const double dt     = t - oldest.first;
        return dt > 1e-4 ? (pos - oldest.second) / dt : kNaN;
    }

    Pci400Api    api_;
    Pci400Config cfg_;
    SleepFn      sleep_;

    bool          open_       = false;
    bool          ownsEnable_ = false; // 本程序发起的使能，退出时必须收回
    bool          referenced_ = false;
    bool          hasTorque_  = false;
    std::uint32_t vendorId_ = 0, productCode_ = 0;
    std::int64_t  zeroPulses_ = 0;
    std::int32_t  softNeg_ = 0, softPos_ = 0;
    int           stateFailures_ = 0;

    std::optional<std::int32_t> jogTarget_;
    double                      jogVelocity_ = 0.0;

    std::chrono::steady_clock::time_point                   t0_;
    std::optional<std::chrono::steady_clock::time_point>    lastSave_;
    std::optional<std::array<std::pair<double, double>, 4>> velocityBase_;
    std::size_t                                             velocityHead_ = 0;
};

} // namespace

std::unique_ptr<IAxisDriver> MakePci400Driver(Pci400Api api, Pci400Config config, SleepFn sleep) {
    if (!sleep) {
        sleep = [](int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); };
    }
    return std::make_unique<Pci400Driver>(std::move(api), config, std::move(sleep));
}

} // namespace st
