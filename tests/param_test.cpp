#include "core/param_set.h"
#include "test_util.h"

#include <filesystem>
#include <fstream>

using namespace st;
using namespace st::test;

namespace {

ParamSet Loaded() {
    ParamSet p(Panasonic());
    for (std::size_t i = 0; i < p.Catalog().params.size(); ++i) {
        p.SetDevice(i, p.Catalog().params[i].min);
    }
    return p;
}

std::string OneParam(const std::string& body) {
    return R"({"id":"x","title":"x","source":"x","params":[)" + body + "]}";
}

} // namespace

TEST(Catalog, PanasonicMatchesManual) {
    const ParamCatalog c  = Panasonic();
    const ParamDef*    kp = c.Find("Pr1.00");
    ASSERT_NE(kp, nullptr);
    EXPECT_EQ(kp->address.index, 0x3100);
    EXPECT_EQ(kp->address.bits, 16);
    EXPECT_DOUBLE_EQ(kp->ToDisplay(480), 48.0);
    EXPECT_EQ(kp->max, 30000);
    // BCD 映射：Pr1.10 是 0x3110，不是 0x310A。
    EXPECT_EQ(c.Find("Pr1.10")->address.index, 0x3110);
    EXPECT_EQ(c.Find("Pr2.12")->address.index, 0x3212);
    EXPECT_EQ(c.Find("Pr5.04")->access, ParamAccess::Forbidden);
    for (const char* role :
         {"position_gain", "velocity_gain", "velocity_integral", "torque_filter", "velocity_ff", "torque_ff",
          "inertia_ratio", "torque_limit", "auto_tuning", "notch_frequency"}) {
        EXPECT_TRUE(c.IndexOfRole(role)) << role;
    }
    EXPECT_FALSE(c.IndexOfRole(""));
}

TEST(Catalog, RejectsBadFiles) {
    EXPECT_FALSE(ParseCatalog("{").status);
    EXPECT_FALSE(ParseCatalog(OneParam("")).status);
    const std::string ok = R"({"code":"a","name":"a","group":"g","index":"0x3000","bits":16,"min":0,"max":10})";
    EXPECT_TRUE(ParseCatalog(OneParam(ok)).status);
    EXPECT_FALSE(ParseCatalog(OneParam(ok + "," + ok)).status);               // 重复
    for (const char* bad : {R"("index":"3000","bits":16,"min":0,"max":10)",   // 缺 0x
                            R"("index":"0x3000","bits":12,"min":0,"max":10)", // 位宽
                            R"("index":"0x3000","bits":8,"min":0,"max":300)", // 超位宽
                            R"("index":"0x3000","bits":16,"min":5,"max":1)",
                            R"("index":"0x3000","bits":16,"min":0,"max":1,"scale":0)",
                            R"("index":"0x3000","bits":16,"min":0,"max":1,"access":"write")"}) {
        const std::string body = std::string(R"({"code":"a","name":"a","group":"g",)") + bad + "}";
        EXPECT_FALSE(ParseCatalog(OneParam(body)).status) << bad;
    }
}

TEST(Catalog, ToRawClampsExtremeInput) {
    const ParamCatalog c = Panasonic();
    EXPECT_EQ(c.Find("Pr1.00")->ToRaw(1e300), 30000);
    EXPECT_EQ(c.Find("Pr1.00")->ToRaw(-1.0), 0);
    EXPECT_EQ(c.Find("Pr1.00")->ToRaw(48.04), 480);
    EXPECT_EQ(c.Find("Pr1.00")->Decimals(), 1);
    EXPECT_EQ(c.Find("Pr1.04")->Decimals(), 2);
    EXPECT_EQ(c.Find("Pr0.04")->Decimals(), 0);
}

TEST(ParamSetTest, StageRules) {
    ParamSet          p(Panasonic());
    const std::size_t kp = Index(p.Catalog(), "Pr1.00");
    EXPECT_FALSE(p.Stage(kp, 100)); // 未读取
    p.SetDevice(kp, 480);
    EXPECT_FALSE(p.Stage(kp, 30001));
    EXPECT_TRUE(p.Stage(kp, 500));
    EXPECT_EQ(p.StagedCount(), 1U);
    EXPECT_EQ(p.Effective("position_gain"), 500);
    EXPECT_EQ(p.DeviceValue("position_gain"), 480);
    EXPECT_TRUE(p.Stage(kp, 480)); // 改回原值 = 无修改
    EXPECT_EQ(p.StagedCount(), 0U);
    const std::size_t locked = Index(p.Catalog(), "Pr5.04");
    p.SetDevice(locked, 1);
    EXPECT_FALSE(p.Stage(locked, 0));
    // 读取失败后基准失效，暂存也要清掉。
    EXPECT_TRUE(p.Stage(kp, 500));
    p.SetReadError(kp, "timeout");
    EXPECT_EQ(p.StagedCount(), 0U);
}

TEST(ParamSetTest, ExportImportRoundTrip) {
    ParamSet          a  = Loaded();
    const std::size_t kp = Index(a.Catalog(), "Pr1.00");
    a.SetDevice(kp, 640);
    const std::string file = a.ExportJson("dev", "2026-12-29T00:00:00");

    ParamSet           b = Loaded();
    const ImportReport r = b.ImportJson(file);
    ASSERT_TRUE(r.status) << r.status.message;
    EXPECT_EQ(r.staged, 1);
    EXPECT_TRUE(r.skipped.empty()); // 禁写项的值相同，不算冲突
    EXPECT_EQ(*b.Entries()[kp].staged, 640);
    EXPECT_NE(b.Entries()[kp].device, 640); // 导入绝不改设备值
}

TEST(ParamSetTest, ImportRejectsForeignOrBroken) {
    ParamSet p = Loaded();
    EXPECT_FALSE(p.ImportJson("nope").status);
    EXPECT_FALSE(p.ImportJson(R"({"version":1,"catalog":"other","values":{}})").status);
    EXPECT_FALSE(p.ImportJson(R"({"version":2,"catalog":"panasonic-a6b","values":{}})").status);
    // 后面有坏值时，前面的也不得暂存。
    EXPECT_FALSE(
        p.ImportJson(R"({"version":1,"catalog":"panasonic-a6b","values":{"Pr1.00":500,"Pr1.01":1.5}})").status);
    EXPECT_EQ(p.StagedCount(), 0U);
    const ImportReport r = p.ImportJson(
        R"({"version":1,"catalog":"panasonic-a6b","values":{"Pr1.00":500,"Pr1.01":99999,"PrX":1,"Pr5.04":2}})");
    EXPECT_TRUE(r.status);
    EXPECT_EQ(r.staged, 1);
    EXPECT_EQ(r.skipped.size(), 3U);
}

class WritePlanTest : public ::testing::Test {
protected:
    void SetUp() override {
        for (const char* code : {"Pr1.00", "Pr1.01", "Pr1.02"}) {
            const std::size_t i                          = Index(catalog, code);
            port.values[catalog.params[i].address.index] = 100;
            plan.push_back({i, 100, 200});
        }
    }
    [[nodiscard]] bool AllEqual(std::int64_t v) const {
        for (const auto& [k, value] : port.values) {
            if (value != v) {
                return false;
            }
        }
        return true;
    }
    ParamCatalog           catalog = Panasonic();
    FakePort               port;
    std::vector<WriteItem> plan;
};

TEST_F(WritePlanTest, WritesAll) {
    const WriteReport r = ExecuteWritePlan(port, catalog, plan);
    EXPECT_TRUE(r.status);
    EXPECT_EQ(r.written.size(), 3U);
    EXPECT_TRUE(AllEqual(200));
}

TEST_F(WritePlanTest, RollsBackOnWriteFailure) {
    port.failWriteAt    = 2;
    const WriteReport r = ExecuteWritePlan(port, catalog, plan);
    EXPECT_FALSE(r.status);
    EXPECT_TRUE(r.rolledBack);
    EXPECT_TRUE(r.rollbackFailures.empty());
    EXPECT_TRUE(r.written.empty());
    EXPECT_TRUE(AllEqual(100));
}

TEST_F(WritePlanTest, RollsBackSilentCorruption) {
    port.corruptAt      = 1; // 写入“成功”但值不对，必须靠读回发现并恢复该项本身
    const WriteReport r = ExecuteWritePlan(port, catalog, plan);
    EXPECT_FALSE(r.status);
    EXPECT_TRUE(AllEqual(100));
}

TEST_F(WritePlanTest, ReportsFailedRollback) {
    port.failFrom       = 1;
    const WriteReport r = ExecuteWritePlan(port, catalog, plan);
    EXPECT_FALSE(r.status);
    EXPECT_FALSE(r.rollbackFailures.empty());
}

TEST_F(WritePlanTest, RefusesWhenDeviceChangedElsewhere) {
    port.values[catalog.params[plan[2].index].address.index] = 150;
    const WriteReport r                                      = ExecuteWritePlan(port, catalog, plan);
    EXPECT_FALSE(r.status);
    EXPECT_EQ(port.writes, 0);
}

TEST_F(WritePlanTest, AbortRollsBack) {
    int               calls = 0;
    const WriteReport r     = ExecuteWritePlan(port, catalog, plan, [&] { return ++calls > 2; });
    EXPECT_FALSE(r.status);
    EXPECT_TRUE(AllEqual(100));
}

TEST_F(WritePlanTest, NeverWritesForbidden) {
    plan.push_back({Index(catalog, "Pr5.04"), 0, 1});
    EXPECT_FALSE(ExecuteWritePlan(port, catalog, plan).status);
    EXPECT_EQ(port.writes, 0);
}

TEST(FileTest, WriteTextFileReplacesAtomically) {
    const auto dir = std::filesystem::temp_directory_path() /
                     ("st_test_" + std::to_string(::testing::UnitTest::GetInstance()->random_seed()));
    const auto path = dir / "a.json";
    ASSERT_TRUE(WriteTextFile(path, "one"));
    ASSERT_TRUE(WriteTextFile(path, "two"));
    std::string text;
    {
        // Windows 下打开中的文件不可删除，读完即析构
        std::ifstream in(path);
        in >> text;
    }
    EXPECT_EQ(text, "two");
    EXPECT_FALSE(std::filesystem::exists(dir / "a.json.tmp"));
    std::filesystem::remove_all(dir);
}
