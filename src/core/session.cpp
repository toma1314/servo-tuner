#include "core/session.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

namespace st {
namespace {

constexpr auto        kTick            = std::chrono::milliseconds(1);
constexpr double      kSettleRecordSec = 0.30; // 指令结束后继续记录的时长
constexpr double      kJogHorizonSec   = 0.15;
constexpr auto        kJogRenewEvery   = std::chrono::milliseconds(20);
constexpr double      kRecentSec       = 10.0;
constexpr int         kMaxPollFailures = 5;
constexpr std::size_t kMaxEvents       = 20000;

} // namespace

AxisSession::AxisSession(std::function<void()> afterDequeue)
    : afterDequeue_(std::move(afterDequeue)), worker_([this] { Run(); }) {
}

AxisSession::~AxisSession() {
    quit_ = true;
    wake_.notify_all();
    worker_.join();
}

void AxisSession::Post(Command command) {
    {
        const std::lock_guard lock(mutex_);
        commands_.push_back(std::move(command));
    }
    wake_.notify_one();
}

void AxisSession::Emit(Event event) {
    const std::lock_guard lock(mutex_);
    if (events_.size() < kMaxEvents) {
        events_.push_back(std::move(event));
    }
}

void AxisSession::Log(LogEvent::Level level, std::string text) {
    Emit(LogEvent{level, std::move(text)});
}

void AxisSession::Reject(const char* action, const Result& result) {
    Log(LogEvent::Level::Warning, std::string(action) + "被拒绝：" + result.message);
}

// ---------------------------------------------------------------- 界面线程接口

void AxisSession::Connect(std::unique_ptr<IAxisDriver> driver, SafetyLimits limits, bool motionAllowed,
                          std::string unit) {
    // std::function 要求可拷贝，因此用 shared_ptr 转手一次所有权。
    auto holder = std::make_shared<std::unique_ptr<IAxisDriver>>(std::move(driver));
    Post([this, holder, limits, motionAllowed, unit = std::move(unit)] {
        if (driver_) {
            Reject("连接", Result::Fail("请先断开当前连接"));
            return;
        }
        if (const Result r = ValidateLimits(limits); !r) {
            Reject("连接", r);
            return;
        }
        driver_ = std::move(*holder);
        if (!driver_) {
            return;
        }
        if (const Result r = driver_->Connect(); !r) {
            Log(LogEvent::Level::Error, "连接失败：" + r.message);
            driver_->Disconnect();
            driver_.reset();
            return;
        }
        info_          = driver_->Info();
        limits_        = limits;
        motionAllowed_ = motionAllowed;
        unit_          = unit;
        estopLatched_  = false;
        pollFailures_  = 0;
        status_        = {};
        latest_        = {};
        monitor_.Reset();
        {
            const std::lock_guard lock(mutex_);
            recent_.clear();
        }
        Log(LogEvent::Level::Info, "已连接：" + info_.name + "  " + info_.identity);
        if (!motionAllowed_) {
            Log(LogEvent::Level::Warning, "位置当量未核实：仅允许监视和参数操作，禁止使能");
        }
        Emit(ConnectedEvent{info_});
    });
}

void AxisSession::Disconnect() {
    Post([this] { DoDisconnect(); });
}

void AxisSession::Enable() {
    Post([this] {
        Result r = RequireIdle();
        if (r && !motionAllowed_) {
            r = Result::Fail("位置当量未核实");
        }
        if (r && status_.estop) {
            r = Result::Fail("硬件急停有效");
        }
        if (r && status_.fault) {
            r = Result::Fail("驱动器处于报警状态");
        }
        if (r) {
            r = RequireNoEstop();
        }
        if (r) {
            r = driver_->Enable();
        }
        if (r) {
            monitor_.Reset();
            Log(LogEvent::Level::Info, "已使能");
        } else {
            Reject("使能", r);
        }
    });
}

void AxisSession::Disable() {
    Post([this] {
        if (!driver_) {
            return;
        }
        CancelMotion();
        const Result r = driver_->Disable();
        if (r) {
            Log(LogEvent::Level::Info, "已断使能");
        } else {
            Log(LogEvent::Level::Error, "断使能失败：" + r.message);
        }
    });
}

void AxisSession::ClearFault() {
    Post([this] {
        if (!driver_) {
            return;
        }
        if (status_.enabled) {
            Reject("复位", Result::Fail("请先断使能"));
            return;
        }
        if (const Result r = driver_->ClearFault(); !r) {
            Reject("复位", r);
            return;
        }
        estopLatched_ = false;
        Log(LogEvent::Level::Info, "已复位报警与急停锁定");
    });
}

void AxisSession::SetZeroHere() {
    Post([this] {
        Result r = RequireIdle();
        if (r && status_.moving) {
            r = Result::Fail("轴正在运动");
        }
        if (r && (limits_.softNeg > 0.0 || limits_.softPos < 0.0)) {
            r = Result::Fail("软限位范围必须包含 0");
        }
        if (r) {
            r = driver_->SetZeroHere(limits_.softNeg, limits_.softPos);
        }
        if (r) {
            latest_ = {}; // 旧采样属于旧坐标系，收到新采样前不允许运动
            Log(LogEvent::Level::Info, "已把当前位置设为零点，软限位生效");
        } else {
            Reject("设零", r);
        }
    });
}

void AxisSession::SetLimits(SafetyLimits limits) {
    Post([this, limits] {
        Result r = ValidateLimits(limits);
        if (r && driver_) {
            r = RequireIdle();
        }
        // 板卡软限位在设零时下发，零点建立后改范围需要重新设零才能保持两侧一致。
        if (r && status_.referenced &&
            (limits.softNeg != limits_.softNeg || limits.softPos != limits_.softPos)) {
            r = Result::Fail("零点已建立，修改软限位请断开重连后重新设零");
        }
        if (!r) {
            Reject("修改限制", r);
            return;
        }
        limits_ = limits;
        Log(LogEvent::Level::Info, "安全限制已更新");
    });
}

void AxisSession::MoveTo(double target, MotionProfile profile, double settleBand) {
    Post([this, target, profile, settleBand] {
        if (const Result r = RequireIdle(); !r) {
            Reject("定位", r);
            return;
        }
        BeginMove(target, profile, settleBand);
    });
}

void AxisSession::StartCycle(CycleSpec spec, double settleBand) {
    Post([this, spec, settleBand] {
        Result r = RequireIdle();
        if (r && (spec.count < 1 || !std::isfinite(spec.dwellSec) || spec.dwellSec < 0.0 || spec.a == spec.b)) {
            r = Result::Fail("往复参数无效");
        }
        // 两端都先检查，避免走完第一程才发现另一端越界。
        if (r) {
            r = ValidateMove(spec.a, spec.profile, limits_, status_);
        }
        if (r) {
            r = ValidateMove(spec.b, spec.profile, limits_, status_);
        }
        if (r && !std::isfinite(latest_.actPos)) {
            r = Result::Fail("尚未收到位置反馈");
        }
        if (!r) {
            Reject("往复", r);
            return;
        }
        cycle_ = ActiveCycle{spec, settleBand, 0, kNaN};
        Log(LogEvent::Level::Info, "开始往复，共 " + std::to_string(spec.count) + " 次");
        // 已在 A 点附近时直接从 A->B 开始。
        const bool atA = std::abs(latest_.actPos - spec.a) <= settleBand * 2.0;
        cycle_->done   = atA ? 0 : -1;
        if (!BeginMove(atA ? spec.b : spec.a, spec.profile, settleBand)) {
            cycle_.reset();
        }
    });
}

void AxisSession::Stop() {
    {
        const std::lock_guard lock(mutex_);
        jog_.reset();
    }
    Post([this] {
        if (!driver_) {
            return;
        }
        const bool active = move_ || cycle_ || jogging_ || status_.moving;
        CancelMotion();
        if (const Result r = driver_->Stop(limits_.maxAcceleration); !r) {
            DoEmergencyStop("减速停止失败：" + r.message);
        } else if (active) {
            Log(LogEvent::Level::Info, "已停止");
        }
    });
}

void AxisSession::JogHold(double signedVelocity, MotionProfile profile) {
    {
        const std::lock_guard lock(mutex_);
        jog_ = JogRequest{signedVelocity, profile, Clock::now()};
    }
}

void AxisSession::JogRelease() {
    const std::lock_guard lock(mutex_);
    jog_.reset();
}

void AxisSession::EmergencyStop() {
    {
        const std::lock_guard lock(mutex_);
        commands_.clear(); // 排在前面的使能/运动命令不得在急停后执行
        jog_.reset();
        estopRequested_ = true;
    }
    wake_.notify_one();
}

void AxisSession::ReadParameters(ParamCatalog catalog) {
    Post([this, catalog = std::move(catalog)] {
        Result r = RequireIdle();
        if (r && driver_->Parameters() == nullptr) {
            r = Result::Fail("该驱动不支持参数读写");
        }
        if (r && status_.moving) {
            r = Result::Fail("轴正在运动");
        }
        if (!r) {
            Reject("读取参数", r);
            return;
        }
        read_ = ReadJob{catalog, 0};
    });
}

void AxisSession::WriteParameters(ParamCatalog catalog, std::vector<WriteItem> plan) {
    Post([this, catalog = std::move(catalog), plan = std::move(plan)] {
        Result r = RequireIdle();
        if (r && driver_->Parameters() == nullptr) {
            r = Result::Fail("该驱动不支持参数读写");
        }
        if (r && status_.moving) {
            r = Result::Fail("轴正在运动");
        }
        if (r && info_.parameterWriteNeedsDisable && status_.enabled) {
            r = Result::Fail("该驱动要求断使能后写参数");
        }
        if (!r) {
            Reject("写入参数", r);
            Emit(ParamWriteEvent{{r, {}, false, {}}});
            return;
        }
        WriteReport report = ExecuteWritePlan(*driver_->Parameters(), catalog, plan,
                                              [this] { return estopRequested_ || quit_; });
        if (report.status) {
            for (const WriteItem& w : report.written) {
                const ParamDef& d = catalog.params[w.index];
                Log(LogEvent::Level::Info,
                    d.code + " " + d.name + "：" + std::to_string(w.from) + " → " + std::to_string(w.to));
            }
        } else {
            Log(LogEvent::Level::Error,
                "参数写入失败：" + report.status.message + (report.rolledBack ? "；已回滚先前写入的项" : ""));
            for (const std::string& f : report.rollbackFailures) {
                Log(LogEvent::Level::Error, "回滚失败，设备处于新旧混合状态：" + f);
            }
        }
        Emit(ParamWriteEvent{std::move(report)});
    });
}

void AxisSession::SaveParameters() {
    Post([this] {
        Result r = RequireIdle();
        if (r && (driver_->Parameters() == nullptr || !info_.canSaveParameters)) {
            r = Result::Fail("该驱动不支持固化");
        }
        if (r && status_.enabled) {
            r = Result::Fail("请先断使能");
        }
        if (r) {
            r = driver_->Parameters()->SaveToNonVolatile();
        }
        if (r) {
            Log(LogEvent::Level::Info, "参数已固化到驱动器 EEPROM");
        } else {
            Reject("固化", r);
        }
    });
}

Snapshot AxisSession::GetSnapshot() const {
    const std::lock_guard lock(mutex_);
    return snapshot_;
}

void AxisSession::DrainEvents(std::vector<Event>& out) {
    out.clear();
    const std::lock_guard lock(mutex_);
    out.swap(events_);
}

void AxisSession::CopyRecent(double seconds, std::vector<Sample>& out) const {
    out.clear();
    const std::lock_guard lock(mutex_);
    if (recent_.empty()) {
        return;
    }
    const double from = recent_.back().t - seconds;
    const auto   it   = std::ranges::lower_bound(recent_, from, {}, &Sample::t);
    out.assign(it, recent_.end());
}

// ---------------------------------------------------------------- 工作线程

void AxisSession::Run() {
    auto next = Clock::now();
    while (!quit_) {
        Tick();
        next += kTick;
        const auto now = Clock::now();
        if (next < now) {
            next = now; // 落后时不追赶，避免突发轮询
        }
        std::unique_lock lock(mutex_);
        // 有命令时提前醒来；未连接时没有命令就低频空转。
        const auto until = driver_ ? next : now + std::chrono::milliseconds(50);
        wake_.wait_until(lock, until, [this] { return quit_ || estopRequested_ || !commands_.empty(); });
    }
    DoDisconnect();
    Publish();
}

void AxisSession::Tick() {
    if (estopRequested_.exchange(false)) {
        DoEmergencyStop("用户触发急停");
    }
    Command command;
    {
        const std::lock_guard lock(mutex_);
        if (!commands_.empty()) {
            command = std::move(commands_.front());
            commands_.pop_front();
        }
    }
    if (command) {
        if (afterDequeue_) {
            afterDequeue_();
        }
        command();
    }
    if (driver_) {
        PollDriver();
    }
    if (driver_) {
        AdvanceMove();
        AdvanceCycle();
        AdvanceJog();
        AdvanceReadJob();
    }
    Publish();
}

void AxisSession::PollDriver() {
    scratch_.clear();
    const bool wasEnabled = status_.enabled;
    if (const Result r = driver_->Poll(scratch_, status_); !r) {
        if (++pollFailures_ == kMaxPollFailures) {
            status_.online = false;
            Trip("连续读取状态失败：" + r.message);
        }
        return;
    }
    pollFailures_ = 0;
    std::optional<std::string> reason;
    for (const Sample& s : scratch_) {
        if (!reason) {
            reason = monitor_.Check(s, status_, limits_);
        }
        if (move_) {
            move_->samples.push_back(s);
        }
    }
    if (!scratch_.empty()) {
        latest_ = scratch_.back();
        const std::lock_guard lock(mutex_);
        recent_.insert(recent_.end(), scratch_.begin(), scratch_.end());
        while (!recent_.empty() && recent_.back().t - recent_.front().t > kRecentSec) {
            recent_.pop_front();
        }
    }
    if (reason) {
        Trip(*reason);
    } else if (wasEnabled && status_.fault) {
        char code[16];
        std::snprintf(code, sizeof(code), "0x%04X", static_cast<unsigned>(status_.errorCode));
        Trip(std::string("驱动器报警，错误码 ") + code);
    } else if (wasEnabled && status_.estop) {
        Trip("硬件急停触发");
    } else if (wasEnabled && !status_.online) {
        Trip("从站离线");
    }
}

void AxisSession::Trip(const std::string& reason) {
    DoEmergencyStop(reason);
}

void AxisSession::DoEmergencyStop(const std::string& reason) {
    CancelMotion();
    read_.reset();
    if (driver_) {
        driver_->EmergencyStop();
        estopLatched_ = true;
        // 立即更新本地状态，否则下一拍仍按“使能中”判断而重复跳闸。
        status_.enabled = false;
        status_.moving  = false;
        Log(LogEvent::Level::Error, "急停：" + reason);
    }
}

void AxisSession::CancelMotion() {
    move_.reset();
    cycle_.reset();
    jogging_ = false;
    const std::lock_guard lock(mutex_);
    jog_.reset();
}

void AxisSession::DoDisconnect() {
    if (!driver_) {
        return;
    }
    CancelMotion();
    read_.reset();
    if (status_.enabled) {
        if (const Result r = driver_->Disable(); !r) {
            driver_->EmergencyStop();
        }
    }
    driver_->Disconnect();
    driver_.reset();
    status_        = {};
    latest_        = {};
    motionAllowed_ = false;
    estopLatched_  = false;
    Log(LogEvent::Level::Info, "已断开");
    Emit(DisconnectedEvent{});
}

Result AxisSession::RequireIdle() const {
    if (!driver_) {
        return Result::Fail("未连接");
    }
    if (move_ || cycle_ || jogging_) {
        return Result::Fail("运动进行中");
    }
    if (read_) {
        return Result::Fail("参数读取进行中");
    }
    return Result::Ok();
}

Result AxisSession::RequireNoEstop() const {
    if (estopLatched_ || estopRequested_) {
        return Result::Fail("急停未复位");
    }
    return Result::Ok();
}

bool AxisSession::BeginMove(double target, const MotionProfile& profile, double band) {
    Result r = ValidateMove(target, profile, limits_, status_);
    if (r && !std::isfinite(latest_.actPos)) {
        r = Result::Fail("尚未收到位置反馈");
    }
    if (r) {
        r = RequireNoEstop();
    }
    if (r) {
        r = driver_->MoveAbsolute(target, profile);
    }
    if (!r) {
        Reject("定位", r);
        return false;
    }
    ActiveMove m;
    m.start  = std::isfinite(latest_.cmdPos) ? latest_.cmdPos : latest_.actPos;
    m.target = target;
    m.band   = band;
    m.t0     = latest_.t;
    m.samples.push_back(latest_); // 运动前的一点作为基线
    move_          = std::move(m);
    status_.moving = true; // 下一拍轮询前不得误判为已完成
    return true;
}

void AxisSession::AdvanceMove() {
    if (!move_ || scratch_.empty()) {
        return;
    }
    if (status_.moving) {
        move_->doneAt = kNaN;
        return;
    }
    if (!std::isfinite(move_->doneAt)) {
        move_->doneAt = latest_.t;
    }
    if (latest_.t - move_->doneAt < kSettleRecordSec) {
        return;
    }
    auto capture        = std::make_shared<Capture>();
    capture->samples    = std::move(move_->samples);
    capture->start      = move_->start;
    capture->target     = move_->target;
    capture->settleBand = move_->band;
    capture->unit       = unit_;
    capture->sequence   = ++captureSequence_;
    for (Sample& s : capture->samples) {
        s.t -= move_->t0;
    }
    capture->metrics = AnalyzeMove(capture->samples, capture->start, capture->target, capture->settleBand);
    move_.reset();
    if (cycle_) {
        ++cycle_->done;
        cycle_->resumeAt = latest_.t + std::max(0.0, cycle_->spec.dwellSec - kSettleRecordSec);
    }
    Emit(CaptureEvent{std::move(capture)});
}

void AxisSession::AdvanceCycle() {
    if (!cycle_ || move_) {
        return;
    }
    if (cycle_->done >= cycle_->spec.count * 2) {
        Log(LogEvent::Level::Info, "往复完成");
        cycle_.reset();
        return;
    }
    if (latest_.t < cycle_->resumeAt) {
        return;
    }
    const double target = cycle_->done % 2 == 0 ? cycle_->spec.b : cycle_->spec.a;
    if (!BeginMove(target, cycle_->spec.profile, cycle_->band)) {
        cycle_.reset();
    }
}

void AxisSession::AdvanceJog() {
    std::optional<JogRequest> request;
    {
        const std::lock_guard lock(mutex_);
        if (jog_ && Clock::now() - jog_->at > kJogTimeout) {
            jog_.reset(); // 界面卡死或失焦：视为松手
        }
        request = jog_;
    }
    if (!request) {
        if (jogging_) {
            jogging_ = false;
            if (const Result r = driver_->Stop(limits_.maxAcceleration); !r) {
                DoEmergencyStop("点动停止失败：" + r.message);
            }
        }
        return;
    }
    Result r = jogging_ ? Result::Ok() : RequireIdle();
    if (r) {
        r = ValidateJog(request->velocity, latest_.actPos, request->profile, limits_, status_);
    }
    // 每拍都校验，但续期只需远快于授权时长，避免高频占用板卡。
    const auto now = Clock::now();
    if (r && jogging_ && request->velocity == jogVelocity_ && now - jogRenewedAt_ < kJogRenewEvery) {
        return;
    }
    if (r) {
        r = RequireNoEstop();
    }
    if (r) {
        r = driver_->JogLease(request->velocity, kJogHorizonSec, request->profile);
    }
    if (r) {
        jogging_      = true;
        jogVelocity_  = request->velocity;
        jogRenewedAt_ = now;
        return;
    }
    Reject("点动", r);
    {
        const std::lock_guard lock(mutex_);
        jog_.reset();
    }
    if (jogging_) {
        jogging_ = false;
        if (const Result stop = driver_->Stop(limits_.maxAcceleration); !stop) {
            DoEmergencyStop("点动停止失败：" + stop.message);
        }
    }
}

void AxisSession::AdvanceReadJob() {
    if (!read_) {
        return;
    }
    // 每拍只读一项：实卡单次 SDO 约数毫秒，这样急停仍能及时插入。
    const std::size_t     i = read_->next++;
    const ParamDef&       d = read_->catalog.params[i];
    const ParamReadResult r = driver_->Parameters()->Read(d.address);
    Emit(ParamReadEvent{i, r.status, r.raw});
    if (read_->next >= read_->catalog.params.size()) {
        Log(LogEvent::Level::Info, "参数读取完成，共 " + std::to_string(read_->next) + " 项");
        read_.reset();
    }
}

void AxisSession::Publish() {
    Snapshot s;
    if (driver_) {
        s.activity = cycle_     ? Activity::Cycling
                     : move_    ? Activity::Moving
                     : jogging_ ? Activity::Jogging
                     : read_    ? Activity::Parameters
                                : Activity::Idle;
    }
    s.info          = info_;
    s.status        = status_;
    s.latest        = latest_;
    s.limits        = limits_;
    s.motionAllowed = motionAllowed_;
    s.estopLatched  = estopLatched_;
    if (cycle_) {
        s.cyclesDone  = std::max(0, cycle_->done) / 2;
        s.cyclesTotal = cycle_->spec.count;
    }
    if (read_) {
        s.paramsDone  = static_cast<int>(read_->next);
        s.paramsTotal = static_cast<int>(read_->catalog.params.size());
    }
    const std::lock_guard lock(mutex_);
    snapshot_ = std::move(s);
}

} // namespace st
