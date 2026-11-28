cmake_minimum_required(VERSION 3.16)
project(safety_interlock_swo LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

add_library(sis_core
    src/domain_io.cpp
    src/interlock_scheduler.cpp
    src/pressure_monitor.cpp
    tools/checker/comparator_registry.cpp
    tools/checker/registered_checks.cpp
)
target_include_directories(sis_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/tools/checker
)
if(MSVC)
    target_compile_options(sis_core PRIVATE /W4 /permissive-)
else()
    target_compile_options(sis_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

# 注册表靠静态对象的构造副作用登记,静态库中的注册单元没有显式符号引用,
# 必须强制整库加载,否则注册项会被链接器死剥离(表现为 0 个比较器)。
function(link_core_whole target)
    # force_load/whole-archive 是字符串链接标志,不会自动建立对 sis_core 的
    # 目标级依赖,必须显式声明,否则干净树并行构建时可能在库生成前就链接。
    add_dependencies(${target} sis_core)
    if(APPLE)
        target_link_libraries(${target} PRIVATE
            "-Wl,-force_load,$<TARGET_FILE:sis_core>")
    else()
        target_link_libraries(${target} PRIVATE
            -Wl,--whole-archive sis_core -Wl,--no-whole-archive)
    endif()
endfunction()

# 随机化比较器检查工具:发布编译,不依赖调试版标准库。
add_executable(comparator_check tools/checker/main.cpp)
link_core_whole(comparator_check)

# 单元/性质/等价测试 + 时延基准。
add_executable(sis_tests
    tests/test_main.cpp
    tests/test_legacy_repro.cpp
    tests/test_equivalence.cpp
    tests/test_checker_selftest.cpp
    tests/bench_latency.cpp
)
target_include_directories(sis_tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/tests
    ${CMAKE_CURRENT_SOURCE_DIR}/tools/checker
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)
link_core_whole(sis_tests)

enable_testing()
add_test(NAME unit_and_property_tests COMMAND sis_tests)
add_test(NAME comparator_check_release
         COMMAND comparator_check --mode new --runs 100)
# 旧比较器必须被检查工具判失败(退出码 1),证明工具能抓住事故根因。
add_test(NAME comparator_check_detects_legacy
         COMMAND comparator_check --mode legacy --runs 20)
set_tests_properties(comparator_check_detects_legacy PROPERTIES
    WILL_FAIL TRUE)
