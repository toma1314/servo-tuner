#include "pages/app_model.h"

#include "drivers/sim/sim_driver.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <iterator>
#include <system_error>

namespace st {
namespace {

std::string Timestamp(const char* format) {
    const std::time_t now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm           tm{};
#if defined(_WIN32)
    localtime_s(&tm, &now);
#else
    localtime_r(&now, &tm);
#endif
    char buf[64];
    std::strftime(buf, sizeof(buf), format, &tm);
    return buf;
}

std::string Utf8(const std::filesystem::path& p) {
    const std::u8string s = p.u8string();
    return {s.begin(), s.end()};
}

imfw::LogLevel ToLevel(LogEvent::Level l) {
    switch (l) {
    case LogEvent::Level::Warning:
        return imfw::LogLevel::Warn;
    case LogEvent::Level::Error:
        return imfw::LogLevel::Error;
    case LogEvent::Level::Info:
        break;
    }
    return imfw::LogLevel::Info;
}

} // namespace

AppModel::AppModel(std::vector<ParamCatalog> c, std::filesystem::path backupDir,
                   std::shared_ptr<imfw::LogBuffer> l)
    : catalogs(std::move(c)), log(std::move(l)), backupDir_(std::move(backupDir)) {
    if (!catalogs.empty()) {
        params = ParamSet(catalogs.front());
    }
    RefreshBackups();
}

double AppModel::CountsPerUnit() const {
    return form.driver == DriverKind::Simulated ? 1.0 : form.countsPerRev / form.unitsPerRev;
}

void AppModel::Update() {
    session.DrainEvents(events_);
    for (const Event& e : events_) {
        Handle(e);
    }
    snap = session.GetSnapshot();
}

void AppModel::Handle(const Event& event) {
    if (const auto* logEvent = std::get_if<LogEvent>(&event)) {
        Log(ToLevel(logEvent->level), logEvent->text);
        if (logEvent->level != LogEvent::Level::Info) {
            connecting = false; // 连接失败只以日志形式返回
        }
    } else if (std::holds_alternative<ConnectedEvent>(event)) {
        connecting      = false;
        const auto info = std::get<ConnectedEvent>(event).info;
        if (info.vendorId != 0 && params.Catalog().vendorId != 0 &&
            info.vendorId != params.Catalog().vendorId) {
            catalogMismatch = true;
            Log(imfw::LogLevel::Error,
                "驱动器厂商与所选参数目录不符，参数读写已禁用。请断开后选择正确的目录。");
            return;
        }
        ReadParameters();
    } else if (std::holds_alternative<DisconnectedEvent>(event)) {
        params          = ParamSet(params.Catalog());
        paramsComplete_ = false;
        connecting      = false;
        writing         = false;
        advice.reset();
    } else if (const auto* read = std::get_if<ParamReadEvent>(&event)) {
        if (read->index < params.Entries().size()) {
            if (read->status) {
                params.SetDevice(read->index, read->raw);
            } else {
                params.SetReadError(read->index, read->status.message);
            }
            if (read->index + 1 == params.Entries().size()) {
                paramsComplete_ = true;
                RefreshAdvice();
            }
        }
    } else if (const auto* write = std::get_if<ParamWriteEvent>(&event)) {
        writing       = false;
        captureStale_ = true; // 失败时回滚也可能不完整，旧曲线一律视为过期
        advice.reset();
        if (write->report.status) {
            for (const WriteItem& w : write->report.written) {
                params.SetDevice(w.index, w.to);
            }
        } else if (Connected()) {
            ReadParameters(); // 失败后以设备实际值为准
        }
    } else if (const auto* capture = std::get_if<CaptureEvent>(&event)) {
        latest        = capture->capture;
        captureStale_ = false;
        RefreshAdvice();
    }
}

void AppModel::RefreshAdvice() {
    advice.reset();
    if (latest && !captureStale_ && paramsComplete_) {
        advice = Advise(latest->metrics, goal, params, memory_);
    }
}

void AppModel::Connect() {
    if (catalogs.empty() || Connected() || connecting) {
        return;
    }
    form.catalogIndex           = std::min(form.catalogIndex, catalogs.size() - 1);
    const ParamCatalog& catalog = catalogs[form.catalogIndex];
    params                      = ParamSet(catalog);
    paramsComplete_             = false;
    catalogMismatch             = false;
    memory_                     = {};
    latest.reset();
    baseline.reset();
    advice.reset();

    std::unique_ptr<IAxisDriver> driver;
    bool                         allowMotion = true;
    if (form.driver == DriverKind::Simulated) {
        driver = MakeSimDriver(catalog);
    } else {
        Pci400Api api;
        if (const Result r = LoadPci400Api(api); !r) {
            Log(imfw::LogLevel::Error, "连接失败：" + r.message);
            return;
        }
        Pci400Config config  = form.pci400;
        config.countsPerUnit = CountsPerUnit();
        driver               = MakePci400Driver(std::move(api), config);
        allowMotion          = form.scaleVerified;
    }
    connecting = true;
    session.Connect(std::move(driver), limits, allowMotion, "mm");
}

void AppModel::ReadParameters() {
    if (catalogMismatch) {
        return;
    }
    paramsComplete_ = false;
    session.ReadParameters(params.Catalog());
}

void AppModel::SaveEeprom() {
    if (!catalogMismatch) {
        session.SaveParameters();
    }
}

std::optional<std::string> AppModel::WriteBlocker() const {
    if (!Connected()) {
        return "未连接";
    }
    if (catalogMismatch) {
        return "驱动器与参数目录不符";
    }
    if (writing) {
        return "正在写入";
    }
    if (snap.activity != Activity::Idle || snap.status.moving) {
        return "须等待当前操作结束";
    }
    if (snap.info.parameterWriteNeedsDisable && snap.status.enabled) {
        return "该驱动要求先断使能";
    }
    if (params.StagedCount() == 0) {
        return "没有待写入的修改";
    }
    return std::nullopt;
}

void AppModel::WriteStaged() {
    if (WriteBlocker()) {
        return;
    }
    // 备份失败就不写：没有备份的写入无法找回原始状态。
    if (!SaveBackup("auto")) {
        return;
    }
    writing = true;
    session.WriteParameters(params.Catalog(), params.Plan());
}

bool AppModel::SaveBackup(const std::string& prefix) {
    const std::string stamp = Timestamp("%Y%m%d-%H%M%S");
    // 同一秒内多次写入时加序号，绝不覆盖已有备份。
    std::filesystem::path path;
    std::error_code       ec;
    for (int n = 0;; ++n) {
        path = backupDir_ / (prefix + "-" + stamp + (n == 0 ? "" : "-" + std::to_string(n)) + ".json");
        if (!std::filesystem::exists(path, ec)) {
            break;
        }
    }
    const Result r = WriteTextFile(path, params.ExportJson(snap.info.identity, Timestamp("%Y-%m-%dT%H:%M:%S")));
    if (!r) {
        Log(imfw::LogLevel::Error, "参数备份失败，已取消操作：" + r.message);
        return false;
    }
    Log(imfw::LogLevel::Info, "参数已备份到 " + Utf8(path));
    RefreshBackups();
    return true;
}

void AppModel::Backup() {
    if (!paramsComplete_) {
        Log(imfw::LogLevel::Warn, "尚未读取完整参数，无法备份");
        return;
    }
    (void)SaveBackup("manual");
}

void AppModel::RefreshBackups() {
    backups.clear();
    std::error_code ec;
    for (const auto& e : std::filesystem::directory_iterator(backupDir_, ec)) {
        if (e.path().extension() == ".json") {
            backups.push_back(Utf8(e.path().filename()));
        }
    }
    // 文件名为“前缀-时间戳”，按时间戳部分倒序。
    std::ranges::sort(backups, std::greater{}, [](const std::string& s) {
        const std::size_t dash = s.find('-');
        return dash == std::string::npos ? s : s.substr(dash + 1);
    });
}

void AppModel::Import(const std::filesystem::path& file) {
    const std::filesystem::path path = file.is_absolute() ? file : backupDir_ / file;
    std::ifstream               in(path, std::ios::binary);
    if (!in) {
        Log(imfw::LogLevel::Error, "无法打开 " + Utf8(path));
        return;
    }
    const std::string  text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    const ImportReport r = params.ImportJson(text);
    if (!r.status) {
        Log(imfw::LogLevel::Error, r.status.message);
        return;
    }
    Log(imfw::LogLevel::Info, "已导入为暂存修改：" + std::to_string(r.staged) + " 项不同，" +
                                  std::to_string(r.unchanged) + " 项相同。确认后再写入设备。");
    for (const std::string& s : r.skipped) {
        Log(imfw::LogLevel::Warn, "导入跳过 " + s);
    }
}

void AppModel::StageSuggestions() {
    if (!advice) {
        return;
    }
    for (const TuningSuggestion& s : advice->suggestions) {
        if (const Result r = params.Stage(s.paramIndex, s.to); !r) {
            Log(imfw::LogLevel::Warn, r.message);
        }
    }
}

void AppModel::UseLatestAsBaseline() {
    baseline = latest;
}

} // namespace st
