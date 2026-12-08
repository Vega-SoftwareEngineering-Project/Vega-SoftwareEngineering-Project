cmake_minimum_required(VERSION 3.16)

project(currency_arbitrage LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

add_library(arbitrage
    lib/graph.cpp
    lib/data_loader.cpp
    lib/bellman_ford.cpp
    lib/profit.cpp
    lib/report.cpp
    lib/http_client.cpp
    lib/live_data.cpp
)
target_include_directories(arbitrage PUBLIC include)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(arbitrage PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(main main.cpp)
target_link_libraries(main PRIVATE arbitrage)

include(FetchContent)

set(JSON_BuildTests OFF CACHE BOOL "Disable JSON library tests" FORCE)
FetchContent_Declare(
    nlohmann_json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG v3.11.3
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(nlohmann_json)
target_link_libraries(arbitrage PRIVATE nlohmann_json::nlohmann_json)

set(INSTALL_GTEST OFF CACHE BOOL "Disable GoogleTest installation" FORCE)

FetchContent_Declare(
    googletest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG v1.14.0
)

FetchContent_MakeAvailable(googletest)

enable_testing()

add_executable(tests tests/test_arbitrage.cpp tests/test_live_data.cpp)
target_link_libraries(tests PRIVATE GTest::gtest_main arbitrage)
target_compile_definitions(tests PRIVATE TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")

include(GoogleTest)
gtest_discover_tests(tests)
add_test(NAME Cli.Integration COMMAND ${CMAKE_COMMAND}
    -DAPP=$<TARGET_FILE:main> -DDATA=${CMAKE_CURRENT_SOURCE_DIR}/data
    -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_cli.cmake)

set(BENCHMARK_ENABLE_TESTING OFF CACHE BOOL "Disable Google Benchmark tests" FORCE)
set(BENCHMARK_ENABLE_INSTALL OFF CACHE BOOL "Disable Google Benchmark install" FORCE)

FetchContent_Declare(
    googlebenchmark
    GIT_REPOSITORY https://github.com/google/benchmark.git
    GIT_TAG v1.8.3
)

FetchContent_MakeAvailable(googlebenchmark)

add_executable(benchmark_add benchmark/benchmark_arbitrage.cpp)
target_link_libraries(benchmark_add PRIVATE benchmark::benchmark arbitrage)
