#pragma once
// 恒昱 PCI400（HY-E400-SX）+ EtherCAT 伺服。时序与约束移植自 mechSight 的实机验证结论：
//   - 使能前必须切 CSP(8) 并把规划器位置对齐到 0x6064，否则可能飞车；
//   - 断使能前先在使能态受控减速，再关使能；
//   - 点动用有界短行程续期实现，不用无界连续运动；
//   - 运动中禁止同步 SDO（单次约数毫秒，占用总线锁）；写 SDO 要求断使能。

#include "core/driver.h"
#include "drivers/pci400/pci400_api.h"

#include <functional>
#include <memory>

namespace st {

struct Pci400Config {
    std::uint16_t card          = 0;
    std::uint16_t port          = 2;    // 厂商头文件：默认 2
    std::uint16_t slave         = 1001; // 从站号从 1001 开始
    std::uint16_t axis          = 0;
    std::uint16_t pdoType       = 4;        // 松下 A6BE：含 0x6077 转矩
    double        countsPerUnit = 838860.8; // 23 位、10 mm 导程、电子齿轮 1:1
    bool          emgWired      = true;     // 板卡 EMG 输入已接线（常闭，低电平触发）
};

using SleepFn = std::function<void(int milliseconds)>;

// sleep 仅用于测试注入；默认真实休眠。
[[nodiscard]] std::unique_ptr<IAxisDriver> MakePci400Driver(Pci400Api api, Pci400Config config,
                                                            SleepFn sleep = {});

} // namespace st
