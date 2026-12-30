# 没有 vcpkg 时（Linux 本机测试、MinGW 交叉编译）按固定版本拉取依赖源码。
# 版本与 vcpkg.json 的 builtin-baseline 中的端口版本一致。
# 离线构建：-DFETCHCONTENT_SOURCE_DIR_IMGUI_SRC=<目录> 等。
include(FetchContent)
if(POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
endif()
set(FETCHCONTENT_QUIET ON)

FetchContent_Declare(imgui_src
    URL https://github.com/ocornut/imgui/archive/144727fad6ded3055d388dadc4072c9c25ee1891.tar.gz) # v1.93.1-docking
FetchContent_Declare(implot_src
    URL https://github.com/epezent/implot/archive/819f200639455a58b6b3d4156b70e4271aeb2d00.tar.gz) # v1.1
FetchContent_MakeAvailable(imgui_src implot_src)

if(NOT TARGET st_imgui)
    add_library(st_imgui STATIC
        ${imgui_src_SOURCE_DIR}/imgui.cpp ${imgui_src_SOURCE_DIR}/imgui_draw.cpp
        ${imgui_src_SOURCE_DIR}/imgui_tables.cpp ${imgui_src_SOURCE_DIR}/imgui_widgets.cpp)
    target_include_directories(st_imgui SYSTEM PUBLIC ${imgui_src_SOURCE_DIR})
    if(WIN32)
        target_sources(st_imgui PRIVATE ${imgui_src_SOURCE_DIR}/backends/imgui_impl_win32.cpp
                                        ${imgui_src_SOURCE_DIR}/backends/imgui_impl_dx11.cpp)
        target_include_directories(st_imgui SYSTEM PUBLIC ${imgui_src_SOURCE_DIR}/backends)
        target_link_libraries(st_imgui PUBLIC d3d11 dxgi d3dcompiler dwmapi gdi32 imm32)
    endif()
    add_library(imgui::imgui ALIAS st_imgui)

    add_library(st_implot STATIC ${implot_src_SOURCE_DIR}/implot.cpp ${implot_src_SOURCE_DIR}/implot_items.cpp)
    target_include_directories(st_implot SYSTEM PUBLIC ${implot_src_SOURCE_DIR})
    target_link_libraries(st_implot PUBLIC st_imgui)
    add_library(implot::implot ALIAS st_implot)
endif()

FetchContent_Declare(json_src URL https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz)
FetchContent_MakeAvailable(json_src)

# 让 third_party/imfw 里的 find_package(imgui) / find_package(implot) 命中上面的目标。
set(imgui_DIR "${CMAKE_CURRENT_LIST_DIR}/shim" CACHE PATH "" FORCE)
set(implot_DIR "${CMAKE_CURRENT_LIST_DIR}/shim" CACHE PATH "" FORCE)
