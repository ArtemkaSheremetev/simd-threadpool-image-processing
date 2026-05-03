cmake_minimum_required(VERSION 3.14)
project(LAB2 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(PNG REQUIRED)
include(FetchContent)

set(BENCHMARK_ENABLE_TESTING OFF CACHE BOOL "" FORCE)
set(BENCHMARK_ENABLE_GTEST_TESTS OFF CACHE BOOL "" FORCE)

FetchContent_Declare(
    benchmark
    GIT_REPOSITORY https://github.com/google/benchmark.git
    GIT_TAG v1.8.3
)

FetchContent_MakeAvailable(benchmark)

add_executable(lab
    main.cpp
    src/task.cpp
    src/threadpool.cpp
)

target_include_directories(lab PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/inc
)

target_compile_options(lab PRIVATE -mavx2)

target_link_libraries(lab PRIVATE
    PNG::PNG
    benchmark::benchmark
)
