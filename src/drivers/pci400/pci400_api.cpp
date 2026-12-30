#include "drivers/pci400/pci400_api.h"

#if defined(_WIN32) && defined(_WIN64)

#include <windows.h>

#include <cstring>

namespace st {
namespace {

template <class Fn> bool Resolve(HMODULE module, const char* name, Fn& out, std::string& missing) {
    const FARPROC p = ::GetProcAddress(module, name);
    if (p == nullptr) {
        missing += missing.empty() ? name : std::string(", ") + name;
        return false;
    }
    static_assert(sizeof(out) == sizeof(p));
    std::memcpy(&out, &p, sizeof(out));
    return true;
}

} // namespace

Result LoadPci400Api(Pci400Api& api) {
    // 只在 exe 目录与系统目录查找，防止从当前目录加载到同名 DLL。
    const HMODULE module = ::LoadLibraryExW(L"PCI400.dll", nullptr,
                                            LOAD_LIBRARY_SEARCH_APPLICATION_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (module == nullptr) {
        return Result::Fail("无法加载 PCI400.dll（错误 " + std::to_string(::GetLastError()) +
                            "），请把厂商提供的 x64 版本放到程序目录");
    }
    Pci400Api loaded;
    loaded.library = std::shared_ptr<void>(module, [](void* h) { ::FreeLibrary(static_cast<HMODULE>(h)); });
    std::string missing;
#define ST_RESOLVE(name) Resolve(module, "PCI400_" #name, loaded.name, missing)
    ST_RESOLVE(card_init_one);
    ST_RESOLVE(card_ifopened);
    ST_RESOLVE(card_close_one);
    ST_RESOLVE(get_lib_version);
    ST_RESOLVE(config_EMG_PIN);
    ST_RESOLVE(config_ALM_PIN);
    ST_RESOLVE(config_EL_PIN);
    ST_RESOLVE(config_INP_PIN);
    ST_RESOLVE(config_softlimit_ex);
    ST_RESOLVE(get_position);
    ST_RESOLVE(set_position);
    ST_RESOLVE(check_done);
    ST_RESOLVE(axis_io_status);
    ST_RESOLVE(read_current_speed);
    ST_RESOLVE(set_profile_ex);
    ST_RESOLVE(set_s_profile);
    ST_RESOLVE(pmove);
    ST_RESOLVE(reset_target_position);
    ST_RESOLVE(decel_stop);
    ST_RESOLVE(imd_stop);
    ST_RESOLVE(emg_stop);
    ST_RESOLVE(ect_bus_init);
    ST_RESOLVE(ect_bus_close);
    ST_RESOLVE(ect_get_master_state);
    ST_RESOLVE(ect_get_slave_state);
    ST_RESOLVE(ect_get_slaveinfo);
    ST_RESOLVE(ect_set_slave_pdotype);
    ST_RESOLVE(ect_set_axistype);
    ST_RESOLVE(ect_set_axismap);
    ST_RESOLVE(ect_set_axis_opmode);
    ST_RESOLVE(ect_get_axis_opmode);
    ST_RESOLVE(ect_set_axis_enable);
    ST_RESOLVE(ect_get_axisenable);
    ST_RESOLVE(ect_clear_axis_errorcode);
    ST_RESOLVE(ect_read_txpdo);
    ST_RESOLVE(ect_read_sdo);
    ST_RESOLVE(ect_write_sdo);
#undef ST_RESOLVE
    if (!missing.empty()) {
        return Result::Fail("PCI400.dll 版本不匹配，缺少导出：" + missing);
    }
    api = std::move(loaded);
    return Result::Ok();
}

} // namespace st

#else

namespace st {

Result LoadPci400Api(Pci400Api&) {
    return Result::Fail("PCI400 仅支持 64 位 Windows");
}

} // namespace st

#endif
