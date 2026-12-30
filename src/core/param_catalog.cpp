#include "core/param_catalog.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <fstream>
#include <iterator>
#include <set>
#include <stdexcept>
#include <system_error>

namespace st {
namespace {

using nlohmann::json;

std::uint32_t ParseHex(const std::string& text) {
    std::string_view body = text;
    if (!body.starts_with("0x") && !body.starts_with("0X")) {
        throw std::runtime_error("地址须为 0x 开头的十六进制: " + text);
    }
    body.remove_prefix(2);
    std::uint32_t value  = 0;
    const auto [end, ec] = std::from_chars(body.data(), body.data() + body.size(), value, 16);
    if (ec != std::errc{} || end != body.data() + body.size() || body.empty()) {
        throw std::runtime_error("无效的十六进制数: " + text);
    }
    return value;
}

ParamAccess ParseAccess(const std::string& s) {
    if (s == "rw") {
        return ParamAccess::ReadWrite;
    }
    if (s == "ro") {
        return ParamAccess::ReadOnly;
    }
    if (s == "forbidden") {
        return ParamAccess::Forbidden;
    }
    throw std::runtime_error("未知 access: " + s);
}

ParamApply ParseApply(const std::string& s) {
    if (s == "immediate") {
        return ParamApply::Immediate;
    }
    if (s == "power_cycle") {
        return ParamApply::PowerCycle;
    }
    throw std::runtime_error("未知 apply: " + s);
}

ParamDef ParseParam(const json& j) {
    ParamDef d;
    d.code = j.at("code").get<std::string>();
    try {
        d.name                    = j.at("name").get<std::string>();
        d.group                   = j.at("group").get<std::string>();
        d.unit                    = j.value("unit", "");
        d.role                    = j.value("role", "");
        d.note                    = j.value("note", "");
        const std::uint32_t index = ParseHex(j.at("index").get<std::string>());
        const int           sub   = j.value("sub", 0);
        const int           bits  = j.at("bits").get<int>();
        if (index > 0xFFFFU || sub < 0 || sub > 255) {
            throw std::runtime_error("对象地址越界");
        }
        if (bits != 8 && bits != 16 && bits != 32) {
            throw std::runtime_error("bits 只能是 8/16/32");
        }
        d.address = {static_cast<std::uint16_t>(index), static_cast<std::uint8_t>(sub),
                     static_cast<std::uint8_t>(bits), j.value("signed", false)};
        d.scale   = j.value("scale", 1.0);
        d.min     = j.at("min").get<std::int64_t>();
        d.max     = j.at("max").get<std::int64_t>();
        d.access  = ParseAccess(j.value("access", "rw"));
        d.apply   = ParseApply(j.value("apply", "immediate"));
        d.special = j.value("special", std::vector<std::int64_t>{});
        if (!(d.scale > 0.0) || !std::isfinite(d.scale)) {
            throw std::runtime_error("scale 必须大于 0");
        }
        const std::int64_t lo = d.address.isSigned ? -(std::int64_t{1} << (bits - 1)) : 0;
        const std::int64_t hi = (std::int64_t{1} << (d.address.isSigned ? bits - 1 : bits)) - 1;
        if (d.min > d.max || d.min < lo || d.max > hi) {
            throw std::runtime_error("min/max 无效或超出位宽");
        }
    } catch (const std::exception& e) {
        throw std::runtime_error(d.code + ": " + e.what());
    }
    return d;
}

} // namespace

std::int64_t ParamDef::ToRaw(double display) const noexcept {
    if (!std::isfinite(display)) {
        return min;
    }
    // 先在浮点域钳制，避免超大输入使 llround 溢出。
    const double raw = std::clamp(display / scale, static_cast<double>(min), static_cast<double>(max));
    return std::llround(raw);
}

int ParamDef::Decimals() const noexcept {
    int    decimals = 0;
    double s        = scale;
    while (decimals < 6 && std::abs(s - std::round(s)) > 1e-9) {
        s *= 10.0;
        ++decimals;
    }
    return decimals;
}

const ParamDef* ParamCatalog::Find(std::string_view code) const noexcept {
    const auto it = std::ranges::find(params, code, &ParamDef::code);
    return it == params.end() ? nullptr : &*it;
}

std::optional<std::size_t> ParamCatalog::IndexOfRole(std::string_view role) const noexcept {
    if (role.empty()) {
        return std::nullopt;
    }
    const auto it = std::ranges::find(params, role, &ParamDef::role);
    if (it == params.end()) {
        return std::nullopt;
    }
    return static_cast<std::size_t>(std::distance(params.begin(), it));
}

CatalogLoadResult ParseCatalog(std::string_view text) {
    CatalogLoadResult out;
    try {
        const json j         = json::parse(text);
        out.catalog.id       = j.at("id").get<std::string>();
        out.catalog.title    = j.at("title").get<std::string>();
        out.catalog.source   = j.at("source").get<std::string>();
        out.catalog.vendorId = j.contains("vendorId") ? ParseHex(j.at("vendorId").get<std::string>()) : 0U;
        std::set<std::string>                            codes;
        std::set<std::string>                            roles;
        std::set<std::pair<std::uint16_t, std::uint8_t>> addresses;
        for (const json& item : j.at("params")) {
            ParamDef d = ParseParam(item);
            if (!codes.insert(d.code).second) {
                throw std::runtime_error("编号重复: " + d.code);
            }
            if (!addresses.emplace(d.address.index, d.address.subindex).second) {
                throw std::runtime_error("对象地址重复: " + d.code);
            }
            if (!d.role.empty() && !roles.insert(d.role).second) {
                throw std::runtime_error("role 重复: " + d.role);
            }
            out.catalog.params.push_back(std::move(d));
        }
        if (out.catalog.params.empty()) {
            throw std::runtime_error("params 为空");
        }
    } catch (const std::exception& e) {
        out.catalog = {};
        out.status  = Result::Fail(std::string("参数目录无效: ") + e.what());
    }
    return out;
}

CatalogLoadResult LoadCatalog(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return {Result::Fail("无法打开参数目录文件"), {}};
    }
    const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    return ParseCatalog(text);
}

std::vector<ParamCatalog> LoadCatalogDirectory(const std::filesystem::path& dir,
                                               std::vector<std::string>&    errors) {
    std::vector<ParamCatalog> out;
    std::error_code           ec;
    for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
        if (entry.path().extension() != ".json") {
            continue;
        }
        CatalogLoadResult   loaded = LoadCatalog(entry.path());
        const std::u8string name   = entry.path().filename().u8string();
        const std::string   file(name.begin(), name.end());
        if (!loaded.status) {
            errors.push_back(file + ": " + loaded.status.message);
        } else if (std::ranges::find(out, loaded.catalog.id, &ParamCatalog::id) != out.end()) {
            errors.push_back(file + ": 目录 id 重复");
        } else {
            out.push_back(std::move(loaded.catalog));
        }
    }
    if (ec) {
        errors.push_back("无法读取参数目录文件夹: " + ec.message());
    }
    std::ranges::sort(out, {}, &ParamCatalog::id);
    return out;
}

} // namespace st
