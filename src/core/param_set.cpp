#include "core/param_set.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <fstream>
#include <stdexcept>
#include <system_error>

namespace st {
namespace {

constexpr int kBackupVersion = 1;

Result WriteVerified(IParameterPort& port, const ParamDef& def, std::int64_t value) {
    if (Result w = port.Write(def.address, value); !w) {
        return Result::Fail(def.code + " 写入失败: " + w.message);
    }
    const ParamReadResult r = port.Read(def.address);
    if (!r.status) {
        return Result::Fail(def.code + " 读回失败: " + r.status.message);
    }
    if (r.raw != value) {
        return Result::Fail(def.code + " 读回不一致: 写入 " + std::to_string(value) + "，读回 " +
                            std::to_string(r.raw));
    }
    return Result::Ok();
}

} // namespace

ParamSet::ParamSet(ParamCatalog catalog) : catalog_(std::move(catalog)), entries_(catalog_.params.size()) {
}

void ParamSet::SetDevice(std::size_t index, std::int64_t raw) {
    ParamEntry& e = entries_.at(index);
    e.device      = raw;
    e.error.clear();
    if (e.staged == raw) {
        e.staged.reset();
    }
}

void ParamSet::SetReadError(std::size_t index, std::string error) {
    ParamEntry& e = entries_.at(index);
    e.device.reset();
    e.staged.reset(); // 基准值已失效，保留暂存会让回滚没有依据
    e.error = std::move(error);
}

Result ParamSet::Stage(std::size_t index, std::int64_t raw) {
    const ParamDef& def = catalog_.params.at(index);
    ParamEntry&     e   = entries_.at(index);
    if (def.access != ParamAccess::ReadWrite) {
        return Result::Fail(def.code + " 不允许写入");
    }
    if (!e.device) {
        return Result::Fail(def.code + " 尚未读取设备值，无法修改");
    }
    if (raw < def.min || raw > def.max) {
        return Result::Fail(def.code + " 超出范围 [" + std::to_string(def.min) + ", " +
                            std::to_string(def.max) + "]");
    }
    if (raw == *e.device) {
        e.staged.reset();
    } else {
        e.staged = raw;
    }
    return Result::Ok();
}

void ParamSet::Unstage(std::size_t index) {
    entries_.at(index).staged.reset();
}

void ParamSet::UnstageAll() {
    for (ParamEntry& e : entries_) {
        e.staged.reset();
    }
}

std::size_t ParamSet::StagedCount() const noexcept {
    return static_cast<std::size_t>(
        std::ranges::count_if(entries_, [](const ParamEntry& e) { return e.staged.has_value(); }));
}

std::vector<WriteItem> ParamSet::Plan() const {
    std::vector<WriteItem> plan;
    for (std::size_t i = 0; i < entries_.size(); ++i) {
        if (entries_[i].staged && entries_[i].device) {
            plan.push_back({i, *entries_[i].device, *entries_[i].staged});
        }
    }
    return plan;
}

std::optional<std::int64_t> ParamSet::Effective(std::string_view role) const {
    const auto i = catalog_.IndexOfRole(role);
    if (!i) {
        return std::nullopt;
    }
    return entries_[*i].staged ? entries_[*i].staged : entries_[*i].device;
}

std::optional<std::int64_t> ParamSet::DeviceValue(std::string_view role) const {
    const auto i = catalog_.IndexOfRole(role);
    return i ? entries_[*i].device : std::nullopt;
}

std::string ParamSet::ExportJson(std::string_view identity, std::string_view timestamp) const {
    nlohmann::ordered_json j;
    j["version"]  = kBackupVersion;
    j["catalog"]  = catalog_.id;
    j["identity"] = identity;
    j["time"]     = timestamp;
    auto& values = j["values"] = nlohmann::ordered_json::object();
    for (std::size_t i = 0; i < entries_.size(); ++i) {
        if (entries_[i].device) {
            values[catalog_.params[i].code] = *entries_[i].device;
        }
    }
    return j.dump(2) + "\n";
}

ImportReport ParamSet::ImportJson(std::string_view text) {
    ImportReport report;
    try {
        const auto j = nlohmann::json::parse(text);
        if (j.at("version").get<int>() != kBackupVersion) {
            throw std::runtime_error("不支持的文件版本");
        }
        if (j.at("catalog").get<std::string>() != catalog_.id) {
            throw std::runtime_error("文件属于参数目录 " + j.at("catalog").get<std::string>() + "，与当前的 " +
                                     catalog_.id + " 不同");
        }
        // 先完整解析再暂存，避免坏文件只导入一半。
        std::vector<std::pair<std::string, std::int64_t>> values;
        for (const auto& [code, value] : j.at("values").items()) {
            if (!value.is_number_integer()) {
                throw std::runtime_error(code + " 不是整数");
            }
            values.emplace_back(code, value.get<std::int64_t>());
        }
        for (const auto& [code, value] : values) {
            const auto it = std::ranges::find(catalog_.params, code, &ParamDef::code);
            if (it == catalog_.params.end()) {
                report.skipped.push_back(code + ": 目录中不存在");
                continue;
            }
            const auto index = static_cast<std::size_t>(it - catalog_.params.begin());
            if (entries_[index].device == value) {
                entries_[index].staged.reset();
                ++report.unchanged;
            } else if (const Result r = Stage(index, value); r) {
                ++report.staged;
            } else {
                report.skipped.push_back(r.message);
            }
        }
    } catch (const std::exception& e) {
        report.status = Result::Fail(std::string("导入失败: ") + e.what());
    }
    return report;
}

WriteReport ExecuteWritePlan(IParameterPort& port, const ParamCatalog& catalog,
                             const std::vector<WriteItem>& plan, const std::function<bool()>& abort) {
    WriteReport report;
    // 全部校验通过才写第一项。
    for (const WriteItem& item : plan) {
        if (item.index >= catalog.params.size()) {
            report.status = Result::Fail("写入计划与参数目录不匹配");
            return report;
        }
        const ParamDef& def = catalog.params[item.index];
        if (def.access != ParamAccess::ReadWrite || item.to < def.min || item.to > def.max) {
            report.status = Result::Fail(def.code + " 不允许写入该值");
            return report;
        }
        // 设备值可能已被其他工具修改；基准不符就停下，避免覆盖和错误回滚。
        const ParamReadResult current = port.Read(def.address);
        if (!current.status) {
            report.status = Result::Fail(def.code + " 写入前读取失败: " + current.status.message);
            return report;
        }
        if (current.raw != item.from) {
            report.status = Result::Fail(def.code + " 的设备值已变为 " + std::to_string(current.raw) +
                                         "，请重新读取后再写入");
            return report;
        }
    }
    for (std::size_t i = 0; i < plan.size(); ++i) {
        const ParamDef& def  = catalog.params[plan[i].index];
        const bool      stop = abort && abort();
        const Result    r    = stop ? Result::Fail("写入被中止") : WriteVerified(port, def, plan[i].to);
        if (r) {
            report.written.push_back(plan[i]);
            continue;
        }
        report.status     = r;
        report.rolledBack = true;
        // 失败项也要恢复：写入可能已生效，只是读回失败。
        const std::size_t first = stop ? i : i + 1;
        for (std::size_t k = first; k-- > 0;) {
            const ParamDef& d = catalog.params[plan[k].index];
            if (const Result back = WriteVerified(port, d, plan[k].from); !back) {
                report.rollbackFailures.push_back(back.message);
            }
        }
        report.written.clear();
        return report;
    }
    return report;
}

Result WriteTextFile(const std::filesystem::path& path, std::string_view text) {
    std::error_code ec;
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path(), ec);
    }
    // 先写临时文件再改名，断电或磁盘满时不会损坏已有备份。
    std::filesystem::path tmp = path;
    tmp += ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        out.write(text.data(), static_cast<std::streamsize>(text.size()));
        out.flush();
        if (!out) {
            return Result::Fail("无法写入文件");
        }
    }
    std::filesystem::rename(tmp, path, ec);
    if (ec) {
        return Result::Fail("无法保存文件: " + ec.message());
    }
    return Result::Ok();
}

} // namespace st
