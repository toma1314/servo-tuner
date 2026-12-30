#pragma once
// 基础类型。位置/速度一律用工程单位（mm、mm/s 或 deg、deg/s），脉冲换算只发生在驱动内部。

#include <cstdint>
#include <limits>
#include <string>
#include <utility>

namespace st {

inline constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

// 相当于 C# 里返回 (bool ok, string message)；硬件失败是常态，不用异常表达。
struct [[nodiscard]] Result {
    bool        ok = true;
    std::string message;

    static Result Ok(std::string msg = {}) { return {true, std::move(msg)}; }
    static Result Fail(std::string msg) { return {false, std::move(msg)}; }
    explicit      operator bool() const noexcept { return ok; }
};

struct AxisScale {
    double      countsPerUnit = 1.0; // 每 1 个工程单位对应的指令脉冲数
    std::string unit          = "mm";
};

struct MotionProfile {
    double velocity     = 50.0;  // unit/s
    double acceleration = 500.0; // unit/s^2
    double deceleration = 500.0; // unit/s^2
    double sCurveSec    = 0.0;   // S 曲线平滑时间，0 = 梯形
};

// 一个采样点。驱动拿不到的量必须填 NaN，禁止用 0 冒充。
struct Sample {
    double t         = 0.0; // s，单调递增
    double cmdPos    = kNaN;
    double actPos    = kNaN;
    double cmdVel    = kNaN;
    double actVel    = kNaN;
    double followErr = kNaN;
    double torquePct = kNaN; // 额定转矩百分比
};

struct AxisStatus {
    bool          online     = false; // 总线处于可运行状态
    bool          enabled    = false;
    bool          moving     = false; // 指令规划仍在进行
    bool          fault      = false;
    bool          estop      = false;
    bool          posLimit   = false;
    bool          negLimit   = false;
    bool          homeSensor = false;
    bool          referenced = false; // 坐标零点已建立，软限位才有意义
    std::uint16_t statusword = 0;     // 0x6041
    std::uint16_t errorCode  = 0;     // 0x603F
};

} // namespace st
