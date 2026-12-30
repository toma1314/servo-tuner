cmake_minimum_required(VERSION 3.23)
project(servo_tuner VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(CTest)
option(ST_FETCH_DEPS "Fetch pinned dependency sources instead of using vcpkg" OFF)
set(ST_SANITIZE "" CACHE STRING "Sanitizers for non-MSVC builds, e.g. address,undefined or thread")

if(ST_SANITIZE)
    add_compile_options(-fsanitize=${ST_SANITIZE} -fno-omit-frame-pointer)
    add_link_options(-fsanitize=${ST_SANITIZE})
endif()

if(ST_FETCH_DEPS)
    include(cmake/deps.cmake)
else()
    find_package(nlohmann_json CONFIG REQUIRED)
endif()
find_package(Threads REQUIRED)

set(IMFW_BUILD_PLOT ON)
add_subdirectory(third_party/imfw)

function(st_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /WX /utf-8)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Werror)
    endif()
endfunction()

# 核心与驱动：不依赖 ImGui，任意平台可测。
add_library(st_core STATIC
    src/core/types.h src/core/driver.h
    src/core/safety.h src/core/safety.cpp
    src/core/param_catalog.h src/core/param_catalog.cpp
    src/core/param_set.h src/core/param_set.cpp
    src/core/step_metrics.h src/core/step_metrics.cpp
    src/core/tuning_advisor.h src/core/tuning_advisor.cpp
    src/core/session.h src/core/session.cpp
    src/drivers/sim/sim_driver.h src/drivers/sim/sim_driver.cpp
    src/drivers/pci400/pci400_api.h src/drivers/pci400/pci400_api.cpp
    src/drivers/pci400/pci400_driver.h src/drivers/pci400/pci400_driver.cpp)
target_include_directories(st_core PUBLIC src)
target_link_libraries(st_core PUBLIC nlohmann_json::nlohmann_json Threads::Threads)
if(WIN32)
    target_compile_definitions(st_core PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()
st_warnings(st_core)

# 页面层：只依赖可移植的 imfw_core / imfw_plot，可无窗口测试。
file(GLOB ST_PAGE_SOURCES CONFIGURE_DEPENDS src/pages/*.h src/pages/*.cpp)
if(ST_PAGE_SOURCES)
    add_library(st_pages STATIC ${ST_PAGE_SOURCES})
    target_link_libraries(st_pages PUBLIC st_core imfw_core imfw_plot)
    st_warnings(st_pages)
endif()

if(BUILD_TESTING AND NOT CMAKE_CROSSCOMPILING)
    find_package(GTest REQUIRED)
    function(st_test name)
        add_executable(${name} ${ARGN})
        target_link_libraries(${name} PRIVATE st_core GTest::gtest GTest::gtest_main)
        target_compile_definitions(${name} PRIVATE ST_CATALOG_DIR="${PROJECT_SOURCE_DIR}/catalogs")
        st_warnings(${name})
        add_test(NAME ${name} COMMAND ${name})
        set_tests_properties(${name} PROPERTIES TIMEOUT 60)
    endfunction()
    st_test(st_param_tests tests/param_test.cpp)
    st_test(st_tuning_tests tests/tuning_test.cpp)
    st_test(st_session_tests tests/session_test.cpp)
    st_test(st_pci400_tests tests/pci400_test.cpp)
    if(TARGET st_pages AND EXISTS "${PROJECT_SOURCE_DIR}/tests/pages_test.cpp")
        st_test(st_pages_tests tests/pages_test.cpp)
        target_link_libraries(st_pages_tests PRIVATE st_pages)
    endif()
endif()

if(WIN32 AND EXISTS "${PROJECT_SOURCE_DIR}/src/main.cpp")
    add_executable(servo_tuner src/main.cpp)
    target_link_libraries(servo_tuner PRIVATE st_pages imfw)
    st_warnings(servo_tuner)
    target_compile_definitions(servo_tuner PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    add_custom_command(TARGET servo_tuner POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory "${PROJECT_SOURCE_DIR}/catalogs"
                "$<TARGET_FILE_DIR:servo_tuner>/catalogs")
endif()
