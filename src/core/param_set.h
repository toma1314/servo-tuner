#pragma once
// 参数工作副本：设备值 + 暂存修改。界面只改暂存值，写入由工作线程按计划执行。

#include "core/param_catalog.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace st {

struct ParamEntry {
    std::optional<std::int64_t> device; // 最近一次从驱动器读到的值
    std::optional<std::int64_t> staged; // 待写入的值，与 device 不同才存在
    std::string                 error;  // 最近一次读取失败的原因
};

struct WriteItem {
    std::size_t  index = 0; // 在 catalog.params 中的下标
    std::int64_t from  = 0;
    std::int64_t to    = 0;
};

struct ImportReport {
    Result                   status;
    int                      staged    = 0;
    int                      unchanged = 0;
    std::vector<std::string> skipped;
};

class ParamSet {
public:
    ParamSet() = default;
    explicit ParamSet(ParamCatalog catalog);

    [[nodiscard]] const ParamCatalog&            Catalog() const noexcept { return catalog_; }
    [[nodiscard]] const std::vector<ParamEntry>& Entries() const noexcept { return entries_; }

    void SetDevice(std::size_t index, std::int64_t raw);
    void SetReadError(std::size_t index, std::string error);

    // 校验后暂存；与设备值相同则清除暂存。设备值未知时拒绝，因为无法回滚。
    Result Stage(std::size_t index, std::int64_t raw);
    void   Unstage(std::size_t index);
    void   UnstageAll();

    [[nodiscard]] std::size_t                 StagedCount() const noexcept;
    [[nodiscard]] std::vector<WriteItem>      Plan() const;
    [[nodiscard]] std::optional<std::int64_t> Effective(std::string_view role) const; // 暂存优先
    [[nodiscard]] std::optional<std::int64_t> DeviceValue(std::string_view role) const;

    // 备份文件只含设备值；导入只产生暂存，绝不直接写设备。
    [[nodiscard]] std::string ExportJson(std::string_view identity, std::string_view timestamp) const;
    ImportReport              ImportJson(std::string_view text);

private:
    ParamCatalog            catalog_;
    std::vector<ParamEntry> entries_;
};

struct WriteReport {
    Result                   status;
    std::vector<WriteItem>   written;            // 最终保持为新值的项
    bool                     rolledBack = false; // 已把先前写入的项恢复为原值
    std::vector<std::string> rollbackFailures;   // 非空 = 设备处于新旧混合状态，必须提示用户
};

// 写入一组参数并逐项读回；任何一项失败就按相反顺序恢复已写入的项。
// abort 每项之前调用一次，返回 true 时中止并回滚。
[[nodiscard]] WriteReport ExecuteWritePlan(IParameterPort& port, const ParamCatalog& catalog,
                                           const std::vector<WriteItem>& plan,
                                           const std::function<bool()>&  abort = {});

[[nodiscard]] Result WriteTextFile(const std::filesystem::path& path, std::string_view text);

} // namespace st
