#pragma once
// 仿真轴：三环控制 + 双惯量传动链 + 摩擦 + 转矩限幅。
// 增益按参数目录里的 role 取值，因此任何带 role 的厂商目录都能配合使用。
// 它用来练习流程和验证软件，不是任何厂商控制算法的复刻。

#include "core/driver.h"
#include "core/param_catalog.h"

#include <functional>
#include <memory>

namespace st {

struct SimConfig {
    double leadMmPerRev    = 10.0;
    double ratedTorqueNm   = 0.64;   // 200 W 电机
    double rotorInertia    = 1.4e-5; // kg·m²
    double loadInertia     = 7.0e-5; // kg·m²，即惯量比 500%
    double resonanceHz     = 450.0;  // 电机-负载扭振频率
    double coulombNm       = 0.03;
    double viscousNmSec    = 1.0e-4;
    double followErrorTrip = 15.0; // mm，驱动器内部跟随误差报警
};

// now 返回秒；测试可注入手动时钟，默认使用 steady_clock。
[[nodiscard]] std::unique_ptr<IAxisDriver> MakeSimDriver(ParamCatalog catalog, SimConfig config = {},
                                                         std::function<double()> now = {});

} // namespace st
