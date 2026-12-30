// 伺服整定与运动控制卡调试工具。唯一依赖 Windows 宿主的源文件。
//
//   servo_tuner                         正常启动
//   servo_tuner --smoke-frames 120      冒烟测试
//   servo_tuner --demo-shots <dir>      仿真轴自动走一遍流程并截图后退出
//   servo_tuner --font <ttc>            指定中文字体
#include "pages/pages.h"

#include <imfw/application.h>
#include <imfw/plot/charts.h>
#include <imfw/ui/widgets.h>

#include <windows.h>

#include <array>
#include <charconv>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>

namespace {

std::filesystem::path ExeDir() {
    std::wstring buf(32768, L'\0');
    buf.resize(::GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size())));
    return std::filesystem::path(buf).parent_path();
}

class TunerApp final : public imfw::Application {
public:
    TunerApp(imfw::AppConfig cfg, std::string shotDir)
        : imfw::Application(std::move(cfg)), shotDir_(std::move(shotDir)) {}

    [[nodiscard]] bool Failed() const noexcept { return failed_; }

protected:
    void OnStartup() override {
        plot_                        = std::make_unique<imfw::plot::Context>();
        auto                     log = std::make_shared<imfw::LogBuffer>(5000);
        std::vector<std::string> errors;
        auto                     catalogs = st::LoadCatalogDirectory(ExeDir() / "catalogs", errors);
        for (const std::string& e : errors) {
            log->Append(imfw::LogLevel::Error, e);
        }
        if (catalogs.empty()) {
            log->Append(imfw::LogLevel::Error, "没有可用的参数目录，请检查程序目录下的 catalogs 文件夹");
        }
        model_  = std::make_unique<st::AppModel>(std::move(catalogs), ExeDir() / "backups", std::move(log));
        router_ = &st::BuildWorkspace(Panels(), *model_);
        failed_ = !shotDir_.empty();
    }

    void OnShutdown() override {
        // 页面引用 model_，先清面板；AppModel 析构会受控停止并断使能。
        Panels().Clear();
        model_.reset();
        plot_.reset();
    }

    void OnUpdate(double dt) override {
        model_->Update();
        if (Config().smokeFrames > 0) {
            constexpr std::array pages{"st.connect", "st.motion", "st.params", "st.scope", "st.log"};
            router_->NavigateTo(pages[(FrameCount() / 10) % pages.size()]);
        } else if (!shotDir_.empty()) {
            DemoStep(dt);
        }
    }

    void OnHeaderBar() override { st::DrawHeader(*model_); }

    bool OnCloseRequested() override {
        if (model_->snap.activity == st::Activity::Idle || !model_->Connected()) {
            return true;
        }
        model_->session.Stop();
        model_->Log(imfw::LogLevel::Warn, "运动或参数操作进行中，已请求停止；停稳后请再次关闭");
        return false;
    }

private:
    void Shot(const char* page, const char* name) {
        router_->NavigateTo(page);
        shotName_ = name;
        settle_   = 0.6;
    }

    // 仅用于仿真轴的自动演示；每一步等条件满足后再继续。
    void DemoStep(double dt) {
        elapsed_ += dt;
        if (elapsed_ > 120.0) {
            std::fprintf(stderr, "[servo_tuner] demo timed out at step %d\n", step_);
            Quit();
            return;
        }
        if (settle_ > 0.0) {
            settle_ -= dt;
            if (settle_ <= 0.0) {
                RequestScreenshot((std::filesystem::path(shotDir_) / shotName_).string());
                pause_ = 0.3;
            }
            return;
        }
        if (pause_ > 0.0) {
            pause_ -= dt;
            return;
        }
        st::AppModel& m     = *model_;
        const auto    moved = [&](std::uint64_t n) { return m.latest && m.latest->sequence >= n && !m.Busy(); };
        switch (step_) {
        case 0:
            Shot("st.connect", "1-connect.png");
            break;
        case 1:
            m.Connect();
            break;
        case 2:
            if (m.params.Entries().back().device && !m.Busy()) {
                m.session.Enable();
                m.session.SetZeroHere();
                break;
            }
            return;
        case 3:
            if (m.MotionReady()) {
                m.goal.settlingTime = 0.05;
                m.goal.followError  = 0.6;
                m.session.MoveTo(50.0, m.profile, m.goal.settleBand);
                break;
            }
            return;
        case 4:
            if (moved(1)) {
                Shot("st.scope", "2-first-test.png");
                break;
            }
            return;
        case 5: // 反复采纳建议，直到达标或到极限
            if (!m.advice || m.Busy()) {
                return;
            }
            if (!m.baseline) {
                m.UseLatestAsBaseline();
            }
            if (m.advice->goalMet || m.advice->suggestions.empty()) {
                failed_ = !m.advice->goalMet;
                Shot("st.scope", "3-tuned.png");
                break;
            }
            m.StageSuggestions();
            if (rounds_++ == 0) {
                Shot("st.params", "4-params-staged.png");
            }
            step_ = 6;
            return;
        case 6:
            m.WriteStaged();
            step_ = 7;
            return;
        case 7:
            if (!m.writing && m.MotionReady()) {
                m.session.MoveTo(m.snap.latest.cmdPos > 25.0 ? 0.0 : 50.0, m.profile, m.goal.settleBand);
                want_ = m.latest->sequence + 1;
                step_ = 8;
            }
            return;
        case 8:
            if (moved(want_)) {
                step_ = 5;
            }
            return;
        case 20:
            m.cycle.count   = 50;
            m.cycle.a       = 0.0;
            m.cycle.b       = 50.0;
            m.cycle.profile = m.profile;
            m.session.StartCycle(m.cycle, m.goal.settleBand);
            Shot("st.motion", "5-cycling.png");
            break;
        case 21:
            m.session.Stop();
            m.session.Disconnect();
            break;
        case 22:
            if (m.Connected()) {
                return;
            }
            m.form.driver = st::DriverKind::Pci400;
            Shot("st.connect", "6-pci400.png");
            break;
        case 23:
            m.Connect(); // 本机没有厂商 DLL，应给出清楚的错误
            Shot("st.log", "7-log.png");
            break;
        default:
            Quit();
            return;
        }
        if (step_ == 5) {
            step_ = 20;
            return;
        }
        ++step_;
    }

    std::string                          shotDir_;
    std::string                          shotName_;
    std::unique_ptr<imfw::plot::Context> plot_;
    std::unique_ptr<st::AppModel>        model_;
    imfw::PageRouter*                    router_  = nullptr;
    int                                  step_    = 0;
    int                                  rounds_  = 0;
    std::uint64_t                        want_    = 0;
    double                               elapsed_ = 0.0;
    double                               settle_  = 0.0;
    double                               pause_   = 0.0;
    bool                                 failed_  = false;
};

} // namespace

int main(int argc, char** argv) {
    try {
        imfw::AppConfig cfg;
        cfg.title             = "伺服整定与运动控制卡调试";
        cfg.width             = 1440;
        cfg.height            = 900;
        cfg.showMainMenuBar   = false;
        cfg.headerBarHeightEm = 3.5f;
        std::string shots;
        for (int i = 1; i < argc; i += 2) {
            const std::string_view name(argv[i]);
            const std::string_view value(i + 1 < argc ? argv[i + 1] : "");
            bool                   ok = !value.empty();
            if (name == "--smoke-frames") {
                ok = ok && std::from_chars(value.data(), value.data() + value.size(), cfg.smokeFrames).ec ==
                               std::errc{};
                cfg.iniPath = "";
            } else if (name == "--demo-shots") {
                shots       = value;
                cfg.iniPath = "";
            } else if (name == "--font") {
                cfg.cjkFontPath = value;
            } else {
                ok = false;
            }
            if (!ok) {
                std::fprintf(stderr, "[servo_tuner] bad argument: %s\n", argv[i]);
                return 2;
            }
        }
        if (!shots.empty()) {
            std::filesystem::create_directories(shots);
        }
        TunerApp  app(std::move(cfg), std::move(shots));
        const int code = app.Run();
        return code != 0 ? code : (app.Failed() ? 3 : 0);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "[servo_tuner] %s\n", e.what());
        return 1;
    }
}
