#pragma once
// 厂商参数目录：一款伺服 = 一个 JSON 文件，不需要改代码。

#include "core/driver.h"
#include "core/types.h"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace st {

enum class ParamAccess : std::uint8_t {
    ReadWrite,
    ReadOnly,
    Forbidden, // 可读，但任何途径都不允许写
};

enum class ParamApply : std::uint8_t {
    Immediate,  // 写入即生效
    PowerCycle, // 固化后断电重启生效
};

struct ParamDef {
    std::string               code; // 厂商编号，如 "Pr1.00"，在目录内唯一
    std::string               name;
    std::string               group;
    std::string               unit;
    std::string               role; // 通用语义，如 "position_gain"；整定功能只认 role，不认厂商编号
    std::string               note;
    ParamAddress              address;
    double                    scale  = 1.0; // 显示值 = 原始值 * scale
    std::int64_t              min    = 0;   // 原始值范围
    std::int64_t              max    = 0;
    ParamAccess               access = ParamAccess::ReadWrite;
    ParamApply                apply  = ParamApply::Immediate;
    std::vector<std::int64_t> special; // 特殊含义的原始值（如“无效”），自动建议不得取到

    [[nodiscard]] double ToDisplay(std::int64_t raw) const noexcept { return static_cast<double>(raw) * scale; }
    [[nodiscard]] std::int64_t ToRaw(double display) const noexcept;
    [[nodiscard]] int          Decimals() const noexcept; // 由 scale 推出显示小数位
};

struct ParamCatalog {
    std::string           id;
    std::string           title;
    std::string           source; // 数据出处，便于追溯
    std::uint32_t         vendorId = 0;
    std::vector<ParamDef> params;

    [[nodiscard]] const ParamDef*            Find(std::string_view code) const noexcept;
    [[nodiscard]] std::optional<std::size_t> IndexOfRole(std::string_view role) const noexcept;
};

struct CatalogLoadResult {
    Result       status;
    ParamCatalog catalog;
};

[[nodiscard]] CatalogLoadResult ParseCatalog(std::string_view json);
[[nodiscard]] CatalogLoadResult LoadCatalog(const std::filesystem::path& path);
// 加载目录下全部 *.json，按 id 排序；坏文件的原因写入 errors，不影响其他文件。
[[nodiscard]] std::vector<ParamCatalog> LoadCatalogDirectory(const std::filesystem::path& dir,
                                                             std::vector<std::string>&    errors);

} // namespace st
