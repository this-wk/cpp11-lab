cmake_minimum_required(VERSION 3.10)
project(Cpp11Lav CXX)

option(CPP11LAB_ENABLE_GTEST "Enable GoogleTest via FetchContent (requires network)" ON)

if(CPP11LAB_ENABLE_GTEST)
    include(FetchContent)

    FetchContent_Declare(
        googletest
        URL https://github.com/google/googletest/archive/refs/tags/v1.14.0.zip
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )

    set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(googletest)
endif()

enable_testing()
set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(PROJECT_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/include")

add_executable(app src/week00/hello.cpp)
add_executable(asan_test src/week00/asan-test.cpp)
add_executable(perf_test src/week00/perf_test.cpp)
add_executable(math_tests src/week00/test_math.cpp)
add_executable(modern_cpp_test src/week00/modern_cpp_test.cpp)

target_include_directories(app PRIVATE "${PROJECT_INCLUDE_DIR}")
target_include_directories(asan_test PRIVATE "${PROJECT_INCLUDE_DIR}")
target_include_directories(perf_test PRIVATE "${PROJECT_INCLUDE_DIR}")
target_include_directories(math_tests PRIVATE "${PROJECT_INCLUDE_DIR}")

target_link_options(asan_test PRIVATE -fsanitize=address)
target_link_libraries(math_tests PRIVATE gtest_main)
include(GoogleTest)
gtest_discover_tests(math_tests)

target_compile_options(app PRIVATE -Wall -Wextra -Werror)
target_compile_options(asan_test PRIVATE -fsanitize=address -g -Wall -Wextra)
target_compile_options(perf_test PRIVATE -O2 -g -fno-omit-frame-pointer -Wall -Wextra)
target_compile_options(modern_cpp_test PRIVATE -Wall -Wextra -Werror)