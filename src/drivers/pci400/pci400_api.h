#pragma once
// 恒昱 PCI400.dll 函数表。签名逐条抄自厂商头文件 PCI400.h：
//   WORD -> uint16_t，DWORD -> uint32_t，long -> int32_t（Windows x64 上 long 为 32 位）。
// 仅支持 x64：x64 只有一种调用约定，__stdcall 被忽略。
// 用函数表而不是直接链接导入库：没有板卡的电脑也能启动软件，测试可以注入假板卡。

#include "core/types.h"

#include <cstdint>
#include <memory>
#include <string>

namespace st {

struct Pci400Api {
    int (*card_init_one)(std::uint16_t card)           = nullptr; // <0 失败
    std::uint16_t (*card_ifopened)(std::uint16_t card) = nullptr;
    int (*card_close_one)(std::uint16_t card)          = nullptr;
    std::uint32_t (*get_lib_version)()                 = nullptr;

    std::uint32_t (*config_EMG_PIN)(std::uint16_t card, std::uint16_t enable, std::uint16_t logic) = nullptr;
    std::uint32_t (*config_ALM_PIN)(std::uint16_t axis, std::uint16_t enable, std::uint16_t logic,
                                    std::uint16_t action)                                          = nullptr;
    std::uint32_t (*config_EL_PIN)(std::uint16_t axis, std::uint16_t enable, std::uint16_t logic,
                                   std::uint16_t mode)                                             = nullptr;
    std::uint32_t (*config_INP_PIN)(std::uint16_t axis, std::uint16_t enable, std::uint16_t logic) = nullptr;
    std::uint32_t (*config_softlimit_ex)(std::uint16_t card, std::uint16_t axis, std::uint16_t on,
                                         std::uint16_t source, std::uint16_t action, std::int32_t neg,
                                         std::int32_t pos)                                         = nullptr;

    std::int32_t (*get_position)(std::uint16_t axis)                                      = nullptr;
    std::uint32_t (*set_position)(std::uint16_t axis, std::int32_t position)              = nullptr;
    int (*check_done)(std::uint16_t axis)                                                 = nullptr;
    std::uint32_t (*axis_io_status)(std::uint16_t axis)                                   = nullptr;
    double (*read_current_speed)(std::uint16_t axis)                                      = nullptr;
    std::uint32_t (*set_profile_ex)(std::uint16_t axis, double minVel, double maxVel, double stopVel,
                                    double tacc, double tdec)                             = nullptr;
    std::uint32_t (*set_s_profile)(std::uint16_t axis, double sPara)                      = nullptr;
    std::uint32_t (*pmove)(std::uint16_t axis, std::int32_t dist, std::uint16_t absolute) = nullptr;
    std::uint32_t (*reset_target_position)(std::uint16_t axis, std::int32_t target)       = nullptr;
    std::uint32_t (*decel_stop)(std::uint16_t axis, double tdec)                          = nullptr;
    std::uint32_t (*imd_stop)(std::uint16_t axis)                                         = nullptr;
    std::uint32_t (*emg_stop)(std::uint16_t card)                                         = nullptr;

    std::uint32_t (*ect_bus_init)(std::uint16_t card, std::uint16_t port, std::uint16_t* axisNum,
                                  std::uint16_t* slaveList, std::uint16_t* moduleNum)   = nullptr;
    std::uint32_t (*ect_bus_close)(std::uint16_t card, std::uint16_t port)              = nullptr;
    std::uint32_t (*ect_get_master_state)(std::uint16_t card, std::uint16_t port, std::uint16_t* state,
                                          std::uint16_t timeoutMs)                      = nullptr;
    std::uint32_t (*ect_get_slave_state)(std::uint16_t card, std::uint16_t port, std::uint16_t slave,
                                         std::uint16_t* state, std::uint16_t timeoutMs) = nullptr;
    std::uint32_t (*ect_get_slaveinfo)(std::uint16_t card, std::uint16_t port, std::uint16_t slave,
                                       std::uint32_t* info)                             = nullptr;
    std::uint32_t (*ect_set_slave_pdotype)(std::uint16_t card, std::uint16_t port, std::uint16_t slave,
                                           std::uint16_t type)                          = nullptr;
    std::uint32_t (*ect_set_axistype)(std::uint16_t card, std::uint16_t port, std::uint16_t axis,
                                      std::uint16_t type)                               = nullptr;
    std::uint32_t (*ect_set_axismap)(std::uint16_t card, std::uint16_t port, std::uint16_t slave,
                                     std::uint16_t axis)                                = nullptr;
    std::uint32_t (*ect_set_axis_opmode)(std::uint16_t card, std::uint16_t port, std::uint16_t axis,
                                         std::uint16_t mode)                            = nullptr;
    std::uint32_t (*ect_get_axis_opmode)(std::uint16_t card, std::uint16_t port, std::uint16_t axis,
                                         std::uint16_t* mode)                           = nullptr;
    std::uint32_t (*ect_set_axis_enable)(std::uint16_t card, std::uint16_t axis,
                                         std::uint16_t enable)                          = nullptr;
    std::uint16_t (*ect_get_axisenable)(std::uint16_t card, std::uint16_t axis)         = nullptr;
    std::uint32_t (*ect_clear_axis_errorcode)(std::uint16_t card, std::uint16_t port,
                                              std::uint16_t axis)                       = nullptr;
    std::uint32_t (*ect_read_txpdo)(std::uint16_t card, std::uint16_t port, std::uint16_t slave,
                                    std::uint16_t index, std::uint16_t sub, std::uint16_t bits,
                                    std::uint32_t* value)                               = nullptr;
    std::uint32_t (*ect_read_sdo)(std::uint16_t card, std::uint16_t port, std::uint16_t slave,
                                  std::uint16_t index, std::uint16_t sub, std::uint16_t bits,
                                  std::uint32_t* value)                                 = nullptr;
    std::uint32_t (*ect_write_sdo)(std::uint16_t card, std::uint16_t port, std::uint16_t slave,
                                   std::uint16_t index, std::uint16_t sub, std::uint16_t bits,
                                   std::uint32_t value)                                 = nullptr;

    std::shared_ptr<void> library; // 持有 DLL 句柄；函数表存活期间不得卸载
};

// 从可执行文件同目录加载 PCI400.dll；非 Windows 平台返回失败。
[[nodiscard]] Result LoadPci400Api(Pci400Api& api);

} // namespace st
