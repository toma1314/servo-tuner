cmake_minimum_required(VERSION 3.23)

project(imgui_framework VERSION 0.1.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# 被其他项目 add_subdirectory / FetchContent 引入时，默认只构建库本身。
option(IMFW_BUILD_DEMO "Build imfw_demo" ${PROJECT_IS_TOP_LEVEL})
option(IMFW_BUILD_PLOT "Build imfw_plot (requires ImPlot)" ${PROJECT_IS_TOP_LEVEL})
option(IMFW_BUILD_TESTS "Build imfw unit tests" ${PROJECT_IS_TOP_LEVEL})
option(IMFW_WARNINGS_AS_ERRORS "Treat warnings as errors" ${PROJECT_IS_TOP_LEVEL})

if(PROJECT_IS_TOP_LEVEL)
    include(CTest)
endif()

function(imfw_apply_warnings target_name)
    if(MSVC)
        target_compile_options(${target_name} PRIVATE /W4 $<$<BOOL:${IMFW_WARNINGS_AS_ERRORS}>:/WX>)
    else()
        target_compile_options(${target_name} PRIVATE -Wall -Wextra -Wpedantic
                                                      $<$<BOOL:${IMFW_WARNINGS_AS_ERRORS}>:-Werror>)
    endif()
endfunction()

find_package(imgui CONFIG REQUIRED)

# ----------------------------------------------------------------------------
# imfw_core：可移植层，只依赖 Dear ImGui，可在任意平台无头测试
# ----------------------------------------------------------------------------
add_library(imfw_core STATIC
    include/imfw/app_config.h
    include/imfw/panel.h
    include/imfw/panel_manager.h
    include/imfw/page.h
    include/imfw/theme.h
    include/imfw/log_buffer.h
    include/imfw/log_panel.h
    include/imfw/i18n.h
    include/imfw/ui/metrics.h
    include/imfw/ui/button.h
    include/imfw/ui/input.h
    include/imfw/ui/layout.h
    include/imfw/ui/feedback.h
    include/imfw/ui/select.h
    include/imfw/ui/text.h
    include/imfw/ui/scoped.h
    include/imfw/ui/widgets.h
    src/detail/id_validation.h
    src/detail/pixel_copy.h
    src/detail/settings.h
    src/detail/shell.h
    src/detail/task_queue.h
    src/task_queue.cpp
    src/pixel_copy.cpp
    src/theme.cpp
    src/panel.cpp
    src/panel_manager.cpp
    src/page.cpp
    src/settings.cpp
    src/shell.cpp
    src/log_buffer.cpp
    src/log_panel.cpp
    src/detail/status_color.h
    src/detail/field_style.h
    src/detail/dialog.h
    src/i18n.cpp
    src/ui/button.cpp
    src/ui/input.cpp
    src/ui/layout.cpp
    src/ui/feedback.cpp
    src/ui/select.cpp
    src/ui/text.cpp
)
add_library(imfw::core ALIAS imfw_core)

target_include_directories(imfw_core
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
    PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
)

target_compile_features(imfw_core PUBLIC cxx_std_20)

target_compile_options(imfw_core
    PUBLIC
        $<$<CXX_COMPILER_ID:MSVC>:/utf-8 /permissive- /Zc:__cplusplus>
)

target_link_libraries(imfw_core PUBLIC imgui::imgui)

imfw_apply_warnings(imfw_core)

# ----------------------------------------------------------------------------
# imfw_plot：可选图表模块（ImPlot），可移植
# ----------------------------------------------------------------------------
if(IMFW_BUILD_PLOT)
    find_package(implot CONFIG REQUIRED)

    add_library(imfw_plot STATIC
        include/imfw/plot/series.h
        include/imfw/plot/charts.h
        src/plot/charts.cpp
    )
    add_library(imfw::plot ALIAS imfw_plot)
    target_link_libraries(imfw_plot PUBLIC imfw_core implot::implot)
    imfw_apply_warnings(imfw_plot)
endif()

# ----------------------------------------------------------------------------
# imfw：Win32 + DX11 平台层（应用仍只需链接 imfw）
# ----------------------------------------------------------------------------
if(WIN32)
    add_library(imfw STATIC
        include/imfw/imfw.h
        include/imfw/application.h
        include/imfw/texture.h
        include/imfw/ui/image_viewport.h
        src/fonts.h
        src/fonts.cpp
        src/win32_dx11_host.h
        src/win32_dx11_host.cpp
        src/texture.cpp
        src/application.cpp
        src/ui/image_viewport.cpp
    )
    add_library(imfw::imfw ALIAS imfw)

    target_include_directories(imfw PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")

    target_compile_definitions(imfw
        PRIVATE
            UNICODE
            _UNICODE
            NOMINMAX
            WIN32_LEAN_AND_MEAN
    )

    target_link_libraries(imfw
        PUBLIC
            imfw_core
        PRIVATE
            d3d11
            dxgi
            d3dcompiler
            windowscodecs
            ole32
    )

    imfw_apply_warnings(imfw)
endif()

# ----------------------------------------------------------------------------
# Demo executable
# ----------------------------------------------------------------------------
if(WIN32 AND IMFW_BUILD_DEMO)
    add_executable(imfw_demo
        examples/demo/main.cpp
        examples/demo/machine_model.h
        examples/demo/demo_app.h
        examples/demo/demo_app.cpp
        examples/demo/pages/page_widgets.h
        examples/demo/pages/overview_page.h
        examples/demo/pages/overview_page.cpp
        examples/demo/pages/vision_page.h
        examples/demo/pages/vision_page.cpp
        examples/demo/pages/manual_page.h
        examples/demo/pages/manual_page.cpp
        examples/demo/pages/recipe_page.h
        examples/demo/pages/recipe_page.cpp
    )

    target_include_directories(imfw_demo
        PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}/examples/demo"
    )

    target_link_libraries(imfw_demo PRIVATE imfw)

    imfw_apply_warnings(imfw_demo)

    add_executable(imfw_minimal examples/minimal/main.cpp)
    target_link_libraries(imfw_minimal PRIVATE imfw)
    imfw_apply_warnings(imfw_minimal)

    add_executable(imfw_gallery
        examples/gallery/main.cpp
        examples/gallery/state_matrix.h
        examples/gallery/state_matrix.cpp
    )
    target_link_libraries(imfw_gallery PRIVATE imfw)
    if(TARGET imfw_plot)
        target_link_libraries(imfw_gallery PRIVATE imfw_plot)
        target_compile_definitions(imfw_gallery PRIVATE IMFW_HAS_PLOT)
    endif()
    imfw_apply_warnings(imfw_gallery)
endif()

# ----------------------------------------------------------------------------
# Unit tests
# ----------------------------------------------------------------------------
if(IMFW_BUILD_TESTS AND BUILD_TESTING)
    find_package(GTest CONFIG REQUIRED)
    include(GoogleTest)

    add_executable(imfw_tests
        tests/headless_fixture.h
        tests/panel_manager_test.cpp
        tests/task_queue_test.cpp
        tests/panel_render_test.cpp
        tests/page_router_test.cpp
        tests/settings_test.cpp
        tests/pixel_copy_test.cpp
        tests/log_buffer_test.cpp
        tests/theme_test.cpp
        tests/widgets_test.cpp
        tests/shell_test.cpp
        tests/i18n_test.cpp
        tests/input_test.cpp
        tests/select_test.cpp
    )

    target_include_directories(imfw_tests
        PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}/src"
    )

    target_link_libraries(imfw_tests PRIVATE imfw_core GTest::gtest_main)

    if(TARGET imfw_plot)
        target_sources(imfw_tests PRIVATE tests/plot_test.cpp)
        target_link_libraries(imfw_tests PRIVATE imfw_plot)
    endif()

    imfw_apply_warnings(imfw_tests)

    gtest_discover_tests(imfw_tests)

    if(TARGET imfw)
        add_executable(imfw_app_tests tests/application_test.cpp)
        target_link_libraries(imfw_app_tests PRIVATE imfw GTest::gtest_main)
        imfw_apply_warnings(imfw_app_tests)
        add_test(NAME imfw_app_tests COMMAND imfw_app_tests)
        set_tests_properties(imfw_app_tests PROPERTIES RUN_SERIAL TRUE TIMEOUT 60)
    endif()

    if(TARGET imfw_demo)
        add_test(NAME imfw_demo_smoke COMMAND imfw_demo --smoke-frames 120)
        set_tests_properties(imfw_demo_smoke PROPERTIES
            RUN_SERIAL TRUE
            TIMEOUT 60
        )
    endif()
    if(TARGET imfw_gallery)
        add_test(NAME imfw_gallery_smoke COMMAND imfw_gallery --smoke-frames 120)
        set_tests_properties(imfw_gallery_smoke PROPERTIES RUN_SERIAL TRUE TIMEOUT 60)
    endif()
endif()
