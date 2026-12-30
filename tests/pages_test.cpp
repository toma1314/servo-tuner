// 无窗口运行真实页面和 AppModel（仿真轴），检查流程、安全联锁和 Begin/End 配对。
#include "pages/pages.h"
#include "test_util.h"

#include <imfw/plot/charts.h>
#include <imfw/theme.h>
#include <imgui_internal.h>

#include <filesystem>
#include <fstream>

namespace st {
namespace {

namespace fs = std::filesystem;

class PagesTest : public ::testing::Test {
protected:
    void SetUp() override {
        dir_ = fs::temp_directory_path() /
               (std::string("st_pages_") + ::testing::UnitTest::GetInstance()->current_test_info()->name());
        fs::remove_all(dir_);
        fs::create_directories(dir_);
        ImGui::CreateContext();
        ImGuiIO& io    = ImGui::GetIO();
        io.DisplaySize = ImVec2(1440.0f, 900.0f);
        io.IniFilename = nullptr;
        io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
        io.ConfigErrorRecoveryEnableAssert = true;
        ImFontConfig font;
        font.SizePixels = 16.0f;
        io.Fonts->AddFontDefaultBitmap(&font);
        plot_ = std::make_unique<imfw::plot::Context>();
        imfw::ApplyTheme(imfw::MakeTokens(imfw::ThemeKind::Dark), 1.0f, 16.0f);
        Make(dir_ / "backups");
    }
    void TearDown() override {
        model_.reset();
        plot_.reset();
        ImGui::DestroyContext();
        fs::remove_all(dir_);
    }
    void Make(const fs::path& backups) {
        model_ = std::make_unique<AppModel>(std::vector{test::Panasonic()}, backups,
                                            std::make_shared<imfw::LogBuffer>(500));
    }
    void Frame(imfw::Page* page = nullptr, float width = 1200.0f) {
        ImGuiIO& io  = ImGui::GetIO();
        io.DeltaTime = 1.0f / 60.0f;
        model_->Update();
        ImGui::NewFrame();
        ImGui::SetNextWindowPos({0, 0});
        ImGui::SetNextWindowSize({1400, 60});
        ImGui::Begin("header", nullptr, ImGuiWindowFlags_NoDecoration);
        DrawHeader(*model_);
        ImGui::End();
        if (page != nullptr) {
            ImGui::SetNextWindowPos({0, 60});
            ImGui::SetNextWindowSize({width, 820});
            ImGui::Begin("page", nullptr, ImGuiWindowFlags_NoDecoration);
            page->OnGui();
            ImGui::End();
        }
        ImGui::Render();
        for (ImTextureData* t : ImGui::GetPlatformIO().Textures) {
            if (t->Status == ImTextureStatus_WantCreate || t->Status == ImTextureStatus_WantUpdates) {
                t->SetTexID(1);
                t->SetStatus(ImTextureStatus_OK);
            }
        }
    }
    template <class Fn> bool Until(Fn&& done) {
        return test::WaitFor([&] {
            Frame();
            return done();
        });
    }
    bool ConnectAndRead() {
        model_->Connect();
        return Until([&] { return model_->params.Entries().back().device && !model_->Busy(); });
    }
    bool EnableAtZero() {
        model_->session.Enable();
        model_->session.SetZeroHere();
        return Until([&] { return model_->MotionReady(); });
    }
    bool Move(double target) {
        const std::uint64_t before = model_->latest ? model_->latest->sequence : 0;
        model_->session.MoveTo(target, model_->profile, model_->goal.settleBand);
        return Until([&] { return model_->latest && model_->latest->sequence > before && !model_->Busy(); });
    }
    bool LogHas(const std::string& text) const {
        std::vector<imfw::LogEntry> entries;
        model_->log->Snapshot(entries);
        return std::ranges::any_of(entries,
                                   [&](const auto& e) { return e.text.find(text) != std::string::npos; });
    }
    fs::path                             dir_;
    std::unique_ptr<imfw::plot::Context> plot_;
    std::unique_ptr<AppModel>            model_;
};

TEST_F(PagesTest, AllPagesRenderInEveryState) {
    ConnectPage connect(*model_);
    MotionPage  motion(*model_);
    ParamPage   params(*model_);
    ScopePage   scope(*model_);
    const auto  all = [&] {
        for (imfw::Page* p : std::initializer_list<imfw::Page*>{&connect, &motion, &params, &scope}) {
            for (const float w : {1200.0f, 420.0f}) {
                Frame(p, w);
                Frame(p, w);
            }
        }
    };
    all();
    model_->form.driver = DriverKind::Pci400;
    all();
    model_->form.driver = DriverKind::Simulated;
    ASSERT_TRUE(ConnectAndRead());
    all();
    ASSERT_TRUE(EnableAtZero());
    ASSERT_TRUE(Move(20.0));
    model_->UseLatestAsBaseline();
    ASSERT_TRUE(Move(0.0)); // 方向相反，走镜像分支
    all();
    model_->session.EmergencyStop();
    ASSERT_TRUE(Until([&] { return model_->snap.estopLatched; }));
    all();
}

TEST_F(PagesTest, WriteBacksUpFirstAndUpdatesDeviceValue) {
    ASSERT_TRUE(ConnectAndRead());
    const std::size_t i    = test::Index(model_->params.Catalog(), "Pr1.00");
    const auto        from = *model_->params.Entries()[i].device;
    ASSERT_TRUE(model_->params.Stage(i, from + 50));
    model_->WriteStaged();
    ASSERT_TRUE(Until([&] { return !model_->writing; }));
    EXPECT_EQ(model_->params.Entries()[i].device, from + 50);
    EXPECT_EQ(model_->params.StagedCount(), 0u);
    ASSERT_EQ(model_->backups.size(), 1u);

    // 备份记录的是写入前的值，导入后只暂存、不写设备。
    model_->Import(fs::path(model_->backups[0]));
    EXPECT_EQ(model_->params.Entries()[i].staged, from);
    EXPECT_EQ(model_->params.Entries()[i].device, from + 50);
}

TEST_F(PagesTest, NoWriteWhenBackupFails) {
    std::ofstream(dir_ / "file") << "x";
    Make(dir_ / "file" / "backups"); // 父路径是普通文件，无法建目录
    ASSERT_TRUE(ConnectAndRead());
    const std::size_t i = test::Index(model_->params.Catalog(), "Pr1.00");
    ASSERT_TRUE(model_->params.Stage(i, *model_->params.Entries()[i].device + 50));
    model_->WriteStaged();
    EXPECT_FALSE(model_->writing);
    EXPECT_EQ(model_->params.StagedCount(), 1u);
    EXPECT_TRUE(LogHas("备份失败"));
}

TEST_F(PagesTest, WritingInvalidatesAdvice) {
    ASSERT_TRUE(ConnectAndRead());
    ASSERT_TRUE(EnableAtZero());
    ASSERT_TRUE(Move(50.0));
    ASSERT_TRUE(model_->advice);
    ASSERT_FALSE(model_->advice->suggestions.empty());
    model_->StageSuggestions();
    ASSERT_GT(model_->params.StagedCount(), 0u);
    model_->WriteStaged();
    ASSERT_TRUE(Until([&] { return !model_->writing; }));
    EXPECT_FALSE(model_->advice) << "旧曲线不能再用来评价新参数";
}

TEST_F(PagesTest, F12StopsMotion) {
    ASSERT_TRUE(ConnectAndRead());
    ASSERT_TRUE(EnableAtZero());
    model_->session.MoveTo(80.0, model_->profile, 0.01);
    ASSERT_TRUE(Until([&] { return model_->snap.activity == Activity::Moving; }));
    ImGui::GetIO().AddKeyEvent(ImGuiKey_F12, true);
    ASSERT_TRUE(Until([&] { return model_->snap.estopLatched; }));
    EXPECT_FALSE(model_->snap.status.enabled);
}

TEST_F(PagesTest, JogRunsOnlyWhileMouseHeld) {
    ASSERT_TRUE(ConnectAndRead());
    ASSERT_TRUE(EnableAtZero());
    MotionPage motion(*model_);
    Frame(&motion);
    Frame(&motion);
    // 找到正向点动按钮：扫描鼠标位置直到进入点动。
    ImGuiIO& io  = ImGui::GetIO();
    bool     jog = false;
    for (float y = 200.0f; y < 420.0f && !jog; y += 12.0f) {
        io.AddMousePosEvent(480.0f, y);
        Frame(&motion);
        // 只对名字匹配的按钮按下，避免误触发其他控件。
        if (ImGui::GetHoveredID() == 0 || ImGui::GetCurrentContext()->HoveredIdPreviousFrameItemCount == 0) {
            continue;
        }
        io.AddMouseButtonEvent(0, true);
        jog = test::WaitFor(
            [&] {
                Frame(&motion);
                return model_->snap.activity == Activity::Jogging;
            },
            std::chrono::milliseconds(80));
        if (!jog) {
            io.AddMouseButtonEvent(0, false);
            Frame(&motion);
        }
    }
    ASSERT_TRUE(jog);
    io.AddMouseButtonEvent(0, false);
    EXPECT_TRUE(test::WaitFor([&] {
        Frame(&motion);
        return model_->snap.activity == Activity::Idle && !model_->snap.status.moving;
    }));
}

TEST_F(PagesTest, MissingVendorDllReportsErrorAndStaysDisconnected) {
    model_->form.driver = DriverKind::Pci400;
    model_->Connect();
    Frame();
    EXPECT_FALSE(model_->Connected());
    EXPECT_FALSE(model_->connecting);
    EXPECT_TRUE(LogHas("连接失败"));
}

} // namespace
} // namespace st
