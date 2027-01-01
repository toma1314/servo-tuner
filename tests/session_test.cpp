// 会话线程的行为测试：真实线程 + 可编程假驱动 / 仿真轴。
#include "core/session.h"
#include "drivers/sim/sim_driver.h"
#include "test_util.h"

#include <atomic>
#include <cmath>

using namespace st;
using namespace st::test;

namespace {

struct Probe {
    std::atomic<int>    enables{0}, disables{0}, estops{0}, stops{0}, leases{0}, moves{0}, disconnects{0};
    std::atomic<bool>   failPoll{false}, fault{false}, loseFeedback{false}, connectFails{false};
    std::atomic<double> followErr{0.0};
    // 急停时序注入
    std::atomic<bool>     estopOnDequeue{false}, holdOnDequeue{false}, held{false}, release{false};
    std::atomic<bool>     finishMoves{false}, estopBeforeNextLeg{false}, estopThenJog{false};
    std::function<void()> pressEstop, holdJog; // 连接前设置，之后只读
};

// 立即响应的假驱动，用来精确验证会话层的安全分支。
class FakeDriver final : public IAxisDriver {
public:
    explicit FakeDriver(std::shared_ptr<Probe> p) : p_(std::move(p)) {}
    Result     Connect() override { return p_->connectFails ? Result::Fail("no card") : Result::Ok(); }
    void       Disconnect() noexcept override { ++p_->disconnects; }
    DriverInfo Info() const override { return {}; }
    Result     Enable() override {
        ++p_->enables;
        enabled_ = true;
        return Result::Ok();
    }
    Result Disable() override {
        ++p_->disables;
        enabled_ = false;
        return Result::Ok();
    }
    Result ClearFault() override {
        p_->fault = false;
        return Result::Ok();
    }
    Result SetZeroHere(double, double) override {
        referenced_ = true;
        return Result::Ok();
    }
    Result MoveAbsolute(double t, const MotionProfile&) override {
        ++p_->moves;
        target_ = t;
        moving_ = true;
        return Result::Ok();
    }
    Result JogLease(double, double, const MotionProfile&) override {
        ++p_->leases;
        return Result::Ok();
    }
    Result Stop(double) override {
        ++p_->stops;
        moving_ = false;
        return Result::Ok();
    }
    void EmergencyStop() noexcept override {
        ++p_->estops;
        enabled_ = moving_ = false;
    }
    Result Poll(std::vector<Sample>& out, AxisStatus& s) override {
        if (p_->failPoll) {
            return Result::Fail("bus");
        }
        if (p_->finishMoves) {
            moving_ = false;
        }
        s            = {};
        s.online     = true;
        s.enabled    = enabled_;
        s.moving     = moving_;
        s.referenced = referenced_;
        s.fault      = p_->fault;
        Sample x;
        x.t         = (t_ += 0.001);
        x.cmdPos    = 0.0;
        x.actPos    = p_->loseFeedback ? kNaN : 0.0;
        x.followErr = p_->followErr;
        out.push_back(x);
        // Poll 在本拍的往复/点动推进之前执行，在这里按急停即落在缺口内。
        if (p_->estopBeforeNextLeg && !moving_) {
            if (doneAt_ < 0.0) {
                doneAt_ = x.t;
            }
            if (x.t - doneAt_ >= 0.30) { // 与会话的到位记录时长一致：本拍会下发下一程
                p_->estopBeforeNextLeg = false;
                p_->pressEstop();
            }
        }
        if (p_->estopThenJog.exchange(false)) {
            p_->pressEstop();
            p_->holdJog(); // 操作者还按着点动键
        }
        return Result::Ok();
    }

private:
    std::shared_ptr<Probe> p_;
    bool                   enabled_ = false, moving_ = false, referenced_ = false;
    double                 target_ = 0.0, t_ = 0.0, doneAt_ = -1.0;
};

const SafetyLimits kLimits{-10.0, 300.0, 300.0, 10000.0, 20.0, 300.0, 0.5};

class SessionTest : public ::testing::Test {
protected:
    void ConnectFake(bool motionAllowed = true) {
        session.Connect(std::make_unique<FakeDriver>(probe), kLimits, motionAllowed, "mm");
        ASSERT_TRUE(WaitFor([&] { return session.GetSnapshot().activity == Activity::Idle; }));
    }
    void ConnectSim() {
        session.Connect(MakeSimDriver(Panasonic()), kLimits, true, "mm");
        ASSERT_TRUE(WaitFor([&] { return session.GetSnapshot().activity == Activity::Idle; }));
    }
    void EnableAndZero() {
        session.Enable();
        session.SetZeroHere();
        ASSERT_TRUE(WaitFor([&] {
            const auto s = session.GetSnapshot();
            return s.status.enabled && s.status.referenced && std::isfinite(s.latest.actPos);
        }));
    }
    void Settle() { // 等命令队列处理完
        std::this_thread::sleep_for(std::chrono::milliseconds(40));
    }
    template <class T> std::vector<T> Take() {
        std::vector<Event> batch;
        session.DrainEvents(batch);
        for (Event& e : batch) {
            all.push_back(std::move(e));
        }
        std::vector<T> out;
        for (const Event& e : all) {
            if (const T* v = std::get_if<T>(&e)) {
                out.push_back(*v);
            }
        }
        return out;
    }
    std::shared_ptr<Probe> probe = std::make_shared<Probe>();
    std::vector<Event>     all;
    AxisSession            session{[this] {
        if (probe->estopOnDequeue.exchange(false)) {
            session.EmergencyStop();
        }
        if (probe->holdOnDequeue.exchange(false)) {
            probe->held = true;
            WaitFor([this] { return probe->release.load(); });
        }
    }};
    bool Latched() {
        return WaitFor([&] { return session.GetSnapshot().estopLatched; });
    }
};

const MotionProfile kProfile{200.0, 3000.0, 3000.0, 0.0};

} // namespace

TEST_F(SessionTest, ConnectFailureLeavesDisconnected) {
    probe->connectFails = true;
    session.Connect(std::make_unique<FakeDriver>(probe), kLimits, true, "mm");
    ASSERT_TRUE(WaitFor([&] { return probe->disconnects == 1; }));
    Settle();
    EXPECT_EQ(session.GetSnapshot().activity, Activity::Disconnected);
}

TEST_F(SessionTest, UnverifiedScaleBlocksEnable) {
    ConnectFake(false);
    session.Enable();
    Settle();
    EXPECT_EQ(probe->enables, 0);
}

TEST_F(SessionTest, MoveRequiresReference) {
    ConnectFake();
    session.Enable();
    session.MoveTo(10.0, kProfile, 0.01);
    Settle();
    EXPECT_EQ(probe->moves, 0);
}

TEST_F(SessionTest, MoveOutsideLimitsRejected) {
    ConnectFake();
    EnableAndZero();
    session.MoveTo(301.0, kProfile, 0.01);
    session.MoveTo(10.0, {500.0, 3000.0, 3000.0, 0.0}, 0.01);
    CycleSpec c;
    c.a       = 0.0;
    c.b       = 400.0; // 另一端越界，必须在起步前拒绝
    c.profile = kProfile;
    session.StartCycle(c, 0.01);
    Settle();
    EXPECT_EQ(probe->moves, 0);
}

TEST_F(SessionTest, EStopLatchesAndDropsQueuedCommands) {
    ConnectFake();
    EnableAndZero();
    session.EmergencyStop();
    ASSERT_TRUE(WaitFor([&] { return session.GetSnapshot().estopLatched; }));
    EXPECT_EQ(probe->estops, 1);
    const int before = probe->enables;
    session.Enable();
    Settle();
    EXPECT_EQ(probe->enables, before); // 未复位不得使能
    session.ClearFault();
    session.Enable();
    ASSERT_TRUE(WaitFor([&] { return session.GetSnapshot().status.enabled; }));

    // 排队中的命令在急停后不得执行。
    const int moves = probe->moves;
    probe->holdOnDequeue = true;
    session.SetLimits(kLimits);
    ASSERT_TRUE(WaitFor([&] { return probe->held.load(); }));
    session.MoveTo(5.0, kProfile, 0.01); // 工作线程被扣住，这条一定还在队列里
    session.EmergencyStop();
    probe->release = true;
    ASSERT_TRUE(Latched());
    Settle();
    EXPECT_EQ(probe->moves, moves);
}

// 以下四例：命令已取出（或本拍已在执行）时按急停，不得再向驱动下发使能/运动。
TEST_F(SessionTest, EStopAfterDequeueBlocksEnable) {
    ConnectFake();
    probe->estopOnDequeue = true;
    session.Enable();
    ASSERT_TRUE(Latched());
    EXPECT_EQ(probe->enables, 0);
}

TEST_F(SessionTest, EStopAfterDequeueBlocksMove) {
    ConnectFake();
    EnableAndZero();
    probe->estopOnDequeue = true;
    session.MoveTo(5.0, kProfile, 0.01);
    ASSERT_TRUE(Latched());
    EXPECT_EQ(probe->moves, 0);
}

TEST_F(SessionTest, EStopBlocksNextCycleLeg) {
    probe->pressEstop = [this] { session.EmergencyStop(); };
    ConnectFake();
    EnableAndZero();
    CycleSpec c;
    c.a        = 0.0;
    c.b        = 10.0;
    c.dwellSec = 0.0;
    c.count    = 2;
    c.profile  = kProfile;
    session.StartCycle(c, 0.01);
    ASSERT_TRUE(WaitFor([&] { return probe->moves == 1; }));
    probe->estopBeforeNextLeg = true;
    probe->finishMoves        = true;
    ASSERT_TRUE(Latched());
    EXPECT_EQ(probe->moves, 1);
}

TEST_F(SessionTest, EStopBlocksJogStillHeld) {
    probe->pressEstop = [this] { session.EmergencyStop(); };
    probe->holdJog    = [this] { session.JogHold(10.0, kProfile); };
    ConnectFake();
    EnableAndZero();
    probe->estopThenJog = true;
    ASSERT_TRUE(Latched());
    Settle();
    EXPECT_EQ(probe->leases, 0);
}

TEST_F(SessionTest, TripsOnFollowErrorFaultFeedbackAndCommLoss) {
    ConnectFake();
    const auto rearm = [&] {
        probe->failPoll = probe->loseFeedback = false;
        probe->followErr                      = 0.0;
        Settle();
        session.ClearFault();
        EnableAndZero();
    };
    EnableAndZero();
    probe->followErr = 25.0;
    ASSERT_TRUE(WaitFor([&] { return probe->estops == 1; }));
    rearm();
    probe->fault = true;
    ASSERT_TRUE(WaitFor([&] { return probe->estops == 2; }));
    rearm();
    probe->loseFeedback = true;
    ASSERT_TRUE(WaitFor([&] { return probe->estops == 3; }));
    rearm();
    probe->failPoll = true;
    ASSERT_TRUE(WaitFor([&] { return probe->estops == 4; }));
    EXPECT_FALSE(session.GetSnapshot().status.online);
}

TEST_F(SessionTest, JogStopsWhenNotRenewed) {
    ConnectFake();
    EnableAndZero();
    for (int i = 0; i < 10; ++i) {
        session.JogHold(10.0, kProfile);
        std::this_thread::sleep_for(std::chrono::milliseconds(16));
    }
    EXPECT_GT(probe->leases, 2);
    EXPECT_EQ(session.GetSnapshot().activity, Activity::Jogging);
    // 不再续期，模拟界面卡死。
    ASSERT_TRUE(WaitFor([&] { return probe->stops >= 1; }, std::chrono::milliseconds(1000)));
    const int leases = probe->leases;
    Settle();
    EXPECT_EQ(probe->leases, leases);
}

TEST_F(SessionTest, UnreferencedJogIsSpeedLimited) {
    ConnectFake();
    session.Enable();
    ASSERT_TRUE(WaitFor([&] { return session.GetSnapshot().status.enabled; }));
    session.JogHold(100.0, kProfile); // 上限 300 的 10% = 30
    Settle();
    EXPECT_EQ(probe->leases, 0);
    session.JogHold(20.0, kProfile);
    ASSERT_TRUE(WaitFor([&] { return probe->leases > 0; }));
    session.JogRelease();
}

TEST_F(SessionTest, DestructorDisables) {
    auto p = std::make_shared<Probe>();
    {
        AxisSession s;
        s.Connect(std::make_unique<FakeDriver>(p), kLimits, true, "mm");
        s.Enable();
        ASSERT_TRUE(WaitFor([&] { return s.GetSnapshot().status.enabled; }));
    }
    EXPECT_EQ(p->disables, 1);
    EXPECT_EQ(p->disconnects, 1);
}

TEST_F(SessionTest, SimMoveProducesValidCapture) {
    ConnectSim();
    EnableAndZero();
    session.MoveTo(50.0, kProfile, 0.05);
    ASSERT_TRUE(WaitFor([&] { return !Take<CaptureEvent>().empty(); }));
    const auto c = Take<CaptureEvent>().front().capture;
    EXPECT_NEAR(c->start, 0.0, 0.05);
    EXPECT_EQ(c->target, 50.0);
    EXPECT_GE(c->samples.size(), 400U);
    EXPECT_NEAR(c->samples.front().t, 0.0, 1e-9);
    ASSERT_TRUE(c->metrics.valid) << c->metrics.invalidReason;
}

TEST_F(SessionTest, SimCycleRunsBothDirections) {
    ConnectSim();
    EnableAndZero();
    CycleSpec c;
    c.a        = 0.0;
    c.b        = 10.0;
    c.dwellSec = 0.0;
    c.count    = 2;
    c.profile  = {200.0, 8000.0, 8000.0, 0.0};
    session.StartCycle(c, 0.05);
    ASSERT_TRUE(WaitFor([&] { return Take<CaptureEvent>().size() >= 4; }));
    ASSERT_TRUE(WaitFor([&] { return session.GetSnapshot().activity == Activity::Idle; }));
    const auto captures = Take<CaptureEvent>();
    ASSERT_EQ(captures.size(), 4U);
    EXPECT_EQ(captures[0].capture->target, 10.0);
    EXPECT_EQ(captures[1].capture->target, 0.0);
}

TEST_F(SessionTest, ReadsAndWritesParameters) {
    ConnectSim();
    const ParamCatalog c = Panasonic();
    session.ReadParameters(c);
    ASSERT_TRUE(WaitFor([&] { return Take<ParamReadEvent>().size() == c.params.size(); }));
    ParamSet set(c);
    for (const auto& e : Take<ParamReadEvent>()) {
        ASSERT_TRUE(e.status);
        set.SetDevice(e.index, e.raw);
    }
    ASSERT_TRUE(set.Stage(Index(c, "Pr1.00"), 640));
    session.WriteParameters(c, set.Plan());
    ASSERT_TRUE(WaitFor([&] { return !Take<ParamWriteEvent>().empty(); }));
    EXPECT_TRUE(Take<ParamWriteEvent>().front().report.status);
    // 再用旧基准写一次：设备值已变，应拒绝。
    session.WriteParameters(c, {{Index(c, "Pr1.00"), 250, 300}});
    ASSERT_TRUE(WaitFor([&] { return Take<ParamWriteEvent>().size() == 2; }));
    EXPECT_FALSE(Take<ParamWriteEvent>().back().report.status);
}

TEST_F(SessionTest, ParameterWriteRejectedWhileMoving) {
    ConnectSim();
    EnableAndZero();
    session.MoveTo(200.0, kProfile, 0.05);
    const ParamCatalog c = Panasonic();
    session.WriteParameters(c, {{Index(c, "Pr1.00"), 250, 300}});
    ASSERT_TRUE(WaitFor([&] { return !Take<ParamWriteEvent>().empty(); }));
    EXPECT_FALSE(Take<ParamWriteEvent>().front().report.status);
}
