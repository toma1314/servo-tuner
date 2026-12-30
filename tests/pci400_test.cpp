// 用假板卡验证 PCI400 驱动的调用顺序与安全约束。只能证明软件逻辑，不能代替实机验证。
#include "drivers/pci400/pci400_driver.h"
#include "test_util.h"

#include <algorithm>
#include <cmath>

using namespace st;

namespace {

struct Board {
    std::vector<std::string>               calls;
    std::map<std::uint16_t, std::uint32_t> sdo;
    std::int32_t                           planner  = 0;
    std::int32_t                           encoder  = 123456;
    std::int32_t                           target   = 0;
    std::uint16_t                          enabled  = 0;
    std::uint16_t                          mode     = 6; // bus_init 后处于 home 模式
    std::uint16_t                          busState = 1;
    std::uint32_t                          status   = 0x0250;
    std::int32_t                           softNeg = 0, softPos = 0;
    double                                 maxVel    = 0.0;
    int                                    done      = 1;
    int                                    initRc    = 1;
    bool                                   modeStuck = false, neverEnables = false, torqueMapped = true;
};
Board* g = nullptr; // 函数表是裸函数指针，假板卡只能用全局状态

void Note(std::string s) {
    g->calls.push_back(std::move(s));
}

Pci400Api FakeApi() {
    using U16 = std::uint16_t;
    using U32 = std::uint32_t;
    using I32 = std::int32_t;
    Pci400Api a;
    a.card_init_one  = [](U16) { return g->initRc; };
    a.card_ifopened  = [](U16) -> U16 { return g->initRc > 0 ? 1 : 0; };
    a.card_close_one = [](U16) {
        Note("close");
        return 0;
    };
    a.get_lib_version = []() -> U32 { return 0x1234; };
    a.config_EMG_PIN  = [](U16, U16, U16) -> U32 {
        Note("emg_pin");
        return 0;
    };
    a.config_ALM_PIN      = [](U16, U16, U16, U16) -> U32 { return 0; };
    a.config_EL_PIN       = [](U16, U16, U16, U16) -> U32 { return 0; };
    a.config_INP_PIN      = [](U16, U16, U16) -> U32 { return 0; };
    a.config_softlimit_ex = [](U16, U16, U16 on, U16, U16, I32 n, I32 p) -> U32 {
        Note(on != 0 ? "softlimit" : "softlimit_off");
        g->softNeg = n;
        g->softPos = p;
        return 0;
    };
    a.get_position = [](U16) -> I32 { return g->planner; };
    a.set_position = [](U16, I32 p) -> U32 {
        Note("set_position");
        g->planner = p;
        return 0;
    };
    a.check_done         = [](U16) { return g->done; };
    a.axis_io_status     = [](U16) -> U32 { return 0x8; };
    a.read_current_speed = [](U16) { return 0.0; };
    a.set_profile_ex     = [](U16, double, double v, double, double, double) -> U32 {
        g->maxVel = v;
        return 0;
    };
    a.set_s_profile = [](U16, double) -> U32 { return 0; };
    a.pmove         = [](U16, I32 d, U16) -> U32 {
        Note("pmove");
        g->target = d;
        g->done   = 0;
        return 0;
    };
    a.reset_target_position = [](U16, I32 d) -> U32 {
        Note("retarget");
        g->target = d;
        return 0;
    };
    a.decel_stop = [](U16, double) -> U32 {
        Note("decel_stop");
        g->done = 1;
        return 0;
    };
    a.imd_stop = [](U16) -> U32 {
        Note("imd_stop");
        return 0;
    };
    a.emg_stop = [](U16) -> U32 {
        Note("emg_stop");
        return 7;
    }; // 故意失败
    a.ect_bus_init = [](U16, U16, U16*, U16*, U16*) -> U32 {
        Note("bus_init");
        g->busState = 8;
        return 0;
    };
    a.ect_bus_close = [](U16, U16) -> U32 {
        Note("bus_close");
        return 0;
    };
    a.ect_get_master_state = [](U16, U16, U16* s, U16) -> U32 {
        *s = g->busState;
        return 0;
    };
    a.ect_get_slave_state = [](U16, U16, U16, U16* s, U16) -> U32 {
        *s = g->busState;
        return 0;
    };
    a.ect_get_slaveinfo = [](U16, U16, U16, U32* i) -> U32 {
        i[2] = 0x66F;
        i[3] = 0x60380005;
        return 0;
    };
    a.ect_set_slave_pdotype = [](U16, U16, U16, U16) -> U32 {
        Note("pdotype");
        return 0;
    };
    a.ect_set_axistype    = [](U16, U16, U16, U16) -> U32 { return 0; };
    a.ect_set_axismap     = [](U16, U16, U16, U16) -> U32 { return 0; };
    a.ect_set_axis_opmode = [](U16, U16, U16, U16 m) -> U32 {
        Note("opmode");
        if (!g->modeStuck) {
            g->mode = m;
        }
        return 0;
    };
    a.ect_get_axis_opmode = [](U16, U16, U16, U16* m) -> U32 {
        *m = g->mode;
        return 0;
    };
    a.ect_set_axis_enable = [](U16, U16, U16 e) -> U32 {
        Note(e != 0 ? "enable" : "disable");
        g->enabled = e;
        g->status  = e != 0 && !g->neverEnables ? 0x0237 : 0x0250;
        return 0;
    };
    a.ect_get_axisenable       = [](U16, U16) -> U16 { return g->enabled; };
    a.ect_clear_axis_errorcode = [](U16, U16, U16) -> U32 { return 0; };
    a.ect_read_txpdo           = [](U16, U16, U16, U16 idx, U16, U16, U32* v) -> U32 {
        switch (idx) {
        case 0x6041:
            *v = g->status;
            return 0;
        case 0x6064:
            *v = static_cast<U32>(g->encoder);
            return 0;
        case 0x6077:
            *v = 0xFF9CU;
            return g->torqueMapped ? 0U : 5U; // -100 = -10.0 %
        default:
            *v = 0;
            return 0;
        }
    };
    a.ect_read_sdo = [](U16, U16, U16, U16 idx, U16, U16, U32* v) -> U32 {
        *v = g->sdo[idx];
        return 0;
    };
    a.ect_write_sdo = [](U16, U16, U16, U16 idx, U16, U16, U32 v) -> U32 {
        Note("write_sdo");
        g->sdo[idx] = v;
        return 0;
    };
    return a;
}

class Pci400Test : public ::testing::Test {
protected:
    void SetUp() override {
        g                    = &board;
        config.countsPerUnit = 10000.0;
        driver               = MakePci400Driver(FakeApi(), config, [](int) {});
    }
    void TearDown() override {
        driver.reset();
        g = nullptr;
    }
    [[nodiscard]] std::ptrdiff_t Pos(const std::string& name) const {
        const auto it = std::ranges::find(board.calls, name);
        return it == board.calls.end() ? -1 : it - board.calls.begin();
    }
    void Ready() {
        ASSERT_TRUE(driver->Connect());
        ASSERT_TRUE(driver->Enable());
        ASSERT_TRUE(driver->SetZeroHere(-10.0, 200.0));
        board.calls.clear();
    }
    Board                        board;
    Pci400Config                 config;
    std::unique_ptr<IAxisDriver> driver;
};

const MotionProfile kProfile{100.0, 1000.0, 1000.0, 0.0};

} // namespace

TEST_F(Pci400Test, NoCard) {
    board.initRc = 0;
    EXPECT_FALSE(driver->Connect());
}

TEST_F(Pci400Test, RunningBusIsReusedNotRestarted) {
    board.busState = 8;
    ASSERT_TRUE(driver->Connect());
    EXPECT_EQ(Pos("bus_init"), -1);
    EXPECT_EQ(Pos("bus_close"), -1);
}

TEST_F(Pci400Test, RefusesAxisEnabledByOthersBeforeTouchingConfig) {
    board.enabled = 1;
    EXPECT_FALSE(driver->Connect());
    driver->Disconnect();
    EXPECT_EQ(board.enabled, 1); // 不得关掉别人的使能
    EXPECT_EQ(Pos("emg_pin"), -1);
    EXPECT_EQ(Pos("softlimit_off"), -1);
}

TEST_F(Pci400Test, EnableAlignsPlannerInCspFirst) {
    ASSERT_TRUE(driver->Connect());
    ASSERT_TRUE(driver->Enable());
    EXPECT_EQ(board.planner, board.encoder);
    EXPECT_LT(Pos("opmode"), Pos("set_position"));
    EXPECT_LT(Pos("set_position"), Pos("enable"));
}

TEST_F(Pci400Test, EnableFailuresLeaveAxisDisabled) {
    ASSERT_TRUE(driver->Connect());
    board.neverEnables = true;
    EXPECT_FALSE(driver->Enable());
    EXPECT_EQ(board.enabled, 0);
    board.neverEnables = false;
    board.modeStuck    = true;
    board.mode         = 6;
    EXPECT_FALSE(driver->Enable());
    EXPECT_EQ(board.enabled, 0);
}

TEST_F(Pci400Test, ZeroOffsetAppliedToTargetsAndLimits) {
    Ready();
    EXPECT_EQ(board.softNeg, 123456 - 100000);
    EXPECT_EQ(board.softPos, 123456 + 2000000);
    ASSERT_TRUE(driver->MoveAbsolute(50.0, kProfile));
    EXPECT_EQ(board.target, 123456 + 500000);
    std::vector<Sample> s;
    AxisStatus          st;
    ASSERT_TRUE(driver->Poll(s, st));
    EXPECT_DOUBLE_EQ(s.back().actPos, 0.0);
    EXPECT_DOUBLE_EQ(s.back().torquePct, -10.0);
    EXPECT_TRUE(st.moving);
    EXPECT_FALSE(st.estop);
}

TEST_F(Pci400Test, UnmappedTorqueIsNaN) {
    board.torqueMapped = false;
    Ready();
    std::vector<Sample> s;
    AxisStatus          st;
    ASSERT_TRUE(driver->Poll(s, st));
    EXPECT_TRUE(std::isnan(s.back().torquePct));
    EXPECT_FALSE(driver->Info().hasTorque);
}

TEST_F(Pci400Test, RejectsOverflowAndOverspeed) {
    ASSERT_TRUE(driver->Connect());
    ASSERT_TRUE(driver->Enable());
    EXPECT_FALSE(driver->SetZeroHere(-1e6, 1e6));
    EXPECT_FALSE(driver->MoveAbsolute(1.0, kProfile)); // 未设零
    ASSERT_TRUE(driver->SetZeroHere(-10.0, 200.0));
    EXPECT_FALSE(driver->MoveAbsolute(201.0, kProfile));
    EXPECT_FALSE(driver->MoveAbsolute(1.0, {960.0, 1000.0, 1000.0, 0.0})); // 9.6 MHz
    EXPECT_EQ(Pos("pmove"), -1);
}

TEST_F(Pci400Test, JogLeaseIsBoundedRenewedAndClamped) {
    Ready();
    ASSERT_TRUE(driver->JogLease(100.0, 0.15, kProfile));
    // 100*0.15 + 100^2/(2*1000) = 20 mm
    EXPECT_EQ(board.target, 123456 + 200000);
    board.planner += 50000;
    ASSERT_TRUE(driver->JogLease(100.0, 0.15, kProfile));
    EXPECT_EQ(board.target, 123456 + 250000);
    EXPECT_NE(Pos("retarget"), -1);
    board.planner = 123456 + 1950000;
    ASSERT_TRUE(driver->JogLease(100.0, 0.15, kProfile));
    EXPECT_EQ(board.target, board.softPos);
    ASSERT_TRUE(driver->JogLease(-100.0, 0.15, kProfile)); // 换向先停
    EXPECT_EQ(board.calls.back(), "decel_stop");
}

TEST_F(Pci400Test, DisableWhileMovingDeceleratesFirst) {
    Ready();
    ASSERT_TRUE(driver->MoveAbsolute(50.0, kProfile));
    ASSERT_TRUE(driver->Disable());
    EXPECT_LT(Pos("decel_stop"), Pos("disable"));
    EXPECT_GE(Pos("decel_stop"), 0);
}

TEST_F(Pci400Test, EmergencyStopDisablesEvenIfStopCallsFail) {
    Ready();
    driver->EmergencyStop();
    EXPECT_EQ(board.enabled, 0);
    EXPECT_LT(Pos("emg_stop"), Pos("disable"));
}

TEST_F(Pci400Test, DisconnectDisablesButKeepsBus) {
    Ready();
    driver->Disconnect();
    EXPECT_EQ(board.enabled, 0);
    EXPECT_EQ(Pos("bus_close"), -1);
    EXPECT_NE(Pos("close"), -1);
}

TEST_F(Pci400Test, SdoGuards) {
    Ready();
    IParameterPort&    port = *driver->Parameters();
    const ParamAddress kp{0x3100, 0, 16, true};
    EXPECT_FALSE(port.Write(kp, 480)); // 使能中
    ASSERT_TRUE(driver->Disable());
    EXPECT_TRUE(port.Write(kp, -1));
    EXPECT_EQ(board.sdo[0x3100], 0xFFFFU); // 16 位掩码
    EXPECT_EQ(port.Read(kp).raw, -1);      // 符号扩展
    EXPECT_FALSE(port.Write({0x3504, 0, 16, true}, 1));
    EXPECT_FALSE(port.Write({0x1010, 1, 32, false}, 0x65766173));
    board.done = 0;
    EXPECT_FALSE(port.Read(kp).status); // 运动中
    board.done = 1;
    EXPECT_TRUE(port.SaveToNonVolatile());
    EXPECT_EQ(board.sdo[0x1010], 0x65766173U);
    EXPECT_FALSE(port.SaveToNonVolatile()); // 冷却期
}
