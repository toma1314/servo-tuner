#pragma once
#include "core/param_catalog.h"

#include <gtest/gtest.h>

#include <chrono>
#include <map>
#include <thread>

namespace st::test {

inline ParamCatalog Panasonic() {
    CatalogLoadResult r = LoadCatalog(std::string(ST_CATALOG_DIR) + "/panasonic-a6b.json");
    EXPECT_TRUE(r.status) << r.status.message;
    return std::move(r.catalog);
}

inline std::size_t Index(const ParamCatalog& c, std::string_view code) {
    return static_cast<std::size_t>(c.Find(code) - c.params.data());
}

template <class Fn> bool WaitFor(Fn&& done, std::chrono::milliseconds timeout = std::chrono::seconds(4)) {
    const auto until = std::chrono::steady_clock::now() + timeout;
    while (std::chrono::steady_clock::now() < until) {
        if (done()) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return done();
}

// 可注入故障的参数口。
class FakePort final : public IParameterPort {
public:
    std::map<int, std::int64_t> values;
    int                         writes      = 0;
    int                         failWriteAt = -1; // 第 N 次写入失败
    int                         corruptAt   = -1; // 第 N 次写入静默写错
    int                         failFrom    = -1; // 第 N 次起全部失败

    ParamReadResult Read(const ParamAddress& a) override { return {Result::Ok(), values[a.index]}; }
    Result          Write(const ParamAddress& a, std::int64_t raw) override {
        const int n = writes++;
        if (n == failWriteAt || (failFrom >= 0 && n >= failFrom)) {
            return Result::Fail("injected");
        }
        values[a.index] = n == corruptAt ? raw + 1 : raw;
        return Result::Ok();
    }
    Result SaveToNonVolatile() override { return Result::Ok(); }
};

} // namespace st::test
