#pragma once
// 单轴会话：独占驱动的工作线程。界面线程只投递命令、读快照、取事件，从不直接碰硬件。
// 相当于 C# 中一个 BackgroundService + Channel<Command> + 不可变快照。

#include "core/driver.h"
#include "core/param_set.h"
#include "core/safety.h"
#include "core/step_metrics.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <variant>
#include <vector>

namespace st {

enum class Activity : std::uint8_t {
    Disconnected,
    Idle,
    Moving,
    Cycling,
    Jogging,
    Parameters,
};

struct CycleSpec {
    double        a        = 0.0;
    double        b        = 50.0;
    double        dwellSec = 0.3;
    int           count    = 10; // 往返次数
    MotionProfile profile;
};

struct Capture {
    std::vector<Sample> samples; // t 以指令下发时刻为 0
    double              start      = 0.0;
    double              target     = 0.0;
    double              settleBand = 0.0;
    std::string         unit;
    MoveMetrics         metrics;
    std::uint64_t       sequence = 0;
};

struct Snapshot {
    Activity     activity = Activity::Disconnected;
    DriverInfo   info;
    AxisStatus   status;
    Sample       latest;
    SafetyLimits limits;
    bool         motionAllowed = false;
    bool         estopLatched  = false;
    int          cyclesDone    = 0;
    int          cyclesTotal   = 0;
    int          paramsDone    = 0;
    int          paramsTotal   = 0;
};

struct LogEvent {
    enum class Level : std::uint8_t { Info, Warning, Error };
    Level       level = Level::Info;
    std::string text;
};
struct ConnectedEvent {
    DriverInfo info;
};
struct DisconnectedEvent {};
struct ParamReadEvent {
    std::size_t  index = 0;
    Result       status;
    std::int64_t raw = 0;
};
struct ParamWriteEvent {
    WriteReport report;
};
struct CaptureEvent {
    std::shared_ptr<const Capture> capture;
};
using Event =
    std::variant<LogEvent, ConnectedEvent, DisconnectedEvent, ParamReadEvent, ParamWriteEvent, CaptureEvent>;

class AxisSession {
public:
    // afterDequeue：仅供测试。工作线程取出命令后、执行前调用，用于确定性地复现时序问题。
    explicit AxisSession(std::function<void()> afterDequeue = {});
    ~AxisSession(); // 受控停止并断使能后才返回

    AxisSession(const AxisSession&)            = delete;
    AxisSession& operator=(const AxisSession&) = delete;

    // motionAllowed=false：只读监视与参数操作，拒绝使能（当量未核实时使用）。
    void Connect(std::unique_ptr<IAxisDriver> driver, SafetyLimits limits, bool motionAllowed,
                 std::string unit);
    void Disconnect();

    void Enable();
    void Disable();
    void ClearFault(); // 同时解除上位机急停锁定
    void SetZeroHere();
    void SetLimits(SafetyLimits limits);
    void MoveTo(double target, MotionProfile profile, double settleBand);
    void StartCycle(CycleSpec spec, double settleBand);
    void Stop();
    // 按住点动时每帧调用；超过 kJogTimeout 未续期自动停止。
    void JogHold(double signedVelocity, MotionProfile profile);
    void JogRelease();
    // 任意线程可调用：清空未执行的命令，由工作线程在下一拍优先执行。
    void EmergencyStop();

    void ReadParameters(ParamCatalog catalog);
    void WriteParameters(ParamCatalog catalog, std::vector<WriteItem> plan);
    void SaveParameters();

    [[nodiscard]] Snapshot GetSnapshot() const;
    void                   DrainEvents(std::vector<Event>& out);
    // 最近 seconds 秒的采样，供实时示波器。
    void CopyRecent(double seconds, std::vector<Sample>& out) const;

    static constexpr std::chrono::milliseconds kJogTimeout{150};

private:
    using Clock   = std::chrono::steady_clock;
    using Command = std::function<void()>;

    struct ActiveMove {
        double              start  = 0.0;
        double              target = 0.0;
        double              band   = 0.0;
        double              t0     = 0.0;
        double              doneAt = kNaN; // 指令结束时刻
        std::vector<Sample> samples;
    };
    struct ActiveCycle {
        CycleSpec spec;
        double    band     = 0.0;
        int       done     = 0; // 已完成的单程数
        double    resumeAt = kNaN;
    };
    struct ReadJob {
        ParamCatalog catalog;
        std::size_t  next = 0;
    };

    void Post(Command command);
    void Emit(Event event);
    void Log(LogEvent::Level level, std::string text);
    void Reject(const char* action, const Result& result);

    void                 Run();
    void                 Tick();
    void                 PollDriver();
    void                 AdvanceMove();
    void                 AdvanceCycle();
    void                 AdvanceJog();
    void                 AdvanceReadJob();
    void                 Trip(const std::string& reason);
    void                 CancelMotion();
    void                 DoDisconnect();
    void                 DoEmergencyStop(const std::string& reason);
    bool                 BeginMove(double target, const MotionProfile& profile, double band);
    [[nodiscard]] Result RequireIdle() const;
    // 下发使能/运动前的最后一道检查：已锁定，或已请求但工作线程尚未处理。
    [[nodiscard]] Result RequireNoEstop() const;
    void                 Publish();

    // 以下仅工作线程访问
    std::unique_ptr<IAxisDriver> driver_;
    DriverInfo                   info_;
    std::string                  unit_;
    SafetyLimits                 limits_;
    SafetyMonitor                monitor_;
    AxisStatus                   status_;
    Sample                       latest_;
    bool                         motionAllowed_ = false;
    bool                         estopLatched_  = false;
    int                          pollFailures_  = 0;
    std::optional<ActiveMove>    move_;
    std::optional<ActiveCycle>   cycle_;
    std::optional<ReadJob>       read_;
    bool                         jogging_     = false;
    double                       jogVelocity_ = 0.0;
    Clock::time_point            jogRenewedAt_;
    std::uint64_t                captureSequence_ = 0;
    std::vector<Sample>          scratch_;
    const std::function<void()>  afterDequeue_; // 构造后只读

    mutable std::mutex      mutex_; // 保护以下成员
    std::condition_variable wake_;
    std::deque<Command>     commands_;
    std::vector<Event>      events_;
    std::deque<Sample>      recent_;
    Snapshot                snapshot_;
    struct JogRequest {
        double            velocity = 0.0;
        MotionProfile     profile;
        Clock::time_point at;
    };
    std::optional<JogRequest> jog_;

    std::atomic<bool> estopRequested_{false};
    std::atomic<bool> quit_{false};
    std::thread       worker_; // 最后构造、最先停止
};

} // namespace st
