cmake_minimum_required(VERSION 3.25)
project(cachelab VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(CACHELAB_BUILD_TESTS "Build unit tests" ON)
option(CACHELAB_BUILD_EXPERIMENTS "Build experiment binaries" ON)
option(CACHELAB_NATIVE "Tune for the build machine's CPU" OFF)
option(CACHELAB_NO_VECTORIZE "Disable auto-vectorization" OFF)
option(CACHELAB_FAST_MATH "Allow the compiler to reorder floating-point math" OFF)
option(CACHELAB_LTO "Link-time optimization" OFF)
set(CACHELAB_SANITIZER "" CACHE STRING "Sanitizers to enable, e.g. address,undefined or thread")
set(CACHELAB_VARIANT "custom" CACHE STRING "Name of the flag variant, recorded in every result")

find_package(Threads REQUIRED)
include(CheckCXXCompilerFlag)

set(CACHELAB_VARIANT_FLAGS "")
if(CACHELAB_NATIVE)
    check_cxx_compiler_flag(-mcpu=native CACHELAB_HAS_MCPU_NATIVE)
    check_cxx_compiler_flag(-march=native CACHELAB_HAS_MARCH_NATIVE)
    if(CMAKE_SYSTEM_PROCESSOR MATCHES "arm64|aarch64" AND CACHELAB_HAS_MCPU_NATIVE)
        list(APPEND CACHELAB_VARIANT_FLAGS -mcpu=native)
    elseif(CACHELAB_HAS_MARCH_NATIVE)
        list(APPEND CACHELAB_VARIANT_FLAGS -march=native)
    endif()
endif()
if(CACHELAB_NO_VECTORIZE)
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        list(APPEND CACHELAB_VARIANT_FLAGS -fno-vectorize -fno-slp-vectorize)
    else()
        list(APPEND CACHELAB_VARIANT_FLAGS -fno-tree-vectorize)
    endif()
endif()
# Fast math applies to experiment code only: the harness relies on IEEE NaN and infinity for
# missing counters and statistics.
set(CACHELAB_KERNEL_FLAGS "")
if(CACHELAB_FAST_MATH)
    list(APPEND CACHELAB_KERNEL_FLAGS -ffast-math)
endif()
if(CACHELAB_LTO)
    list(APPEND CACHELAB_VARIANT_FLAGS -flto)
endif()
if(CACHELAB_SANITIZER)
    list(APPEND CACHELAB_VARIANT_FLAGS -fsanitize=${CACHELAB_SANITIZER} -fno-omit-frame-pointer)
endif()

add_library(cachelab_variant INTERFACE)
target_compile_options(cachelab_variant INTERFACE ${CACHELAB_VARIANT_FLAGS})
target_link_options(cachelab_variant INTERFACE ${CACHELAB_VARIANT_FLAGS})

add_library(cachelab_kernel_flags INTERFACE)
target_compile_options(cachelab_kernel_flags INTERFACE ${CACHELAB_KERNEL_FLAGS})

add_library(cachelab_warnings INTERFACE)
target_compile_options(cachelab_warnings INTERFACE
    -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion)

string(TOUPPER "${CMAKE_BUILD_TYPE}" CACHELAB_BUILD_TYPE_UPPER)
string(JOIN " " CACHELAB_FLAGS_STRING
    ${CMAKE_CXX_FLAGS} ${CMAKE_CXX_FLAGS_${CACHELAB_BUILD_TYPE_UPPER}} ${CACHELAB_VARIANT_FLAGS} ${CACHELAB_KERNEL_FLAGS})
string(STRIP "${CACHELAB_FLAGS_STRING}" CACHELAB_FLAGS_STRING)

set(CACHELAB_GENERATED_DIR ${CMAKE_CURRENT_BINARY_DIR}/generated)
add_custom_target(cachelab_build_info
    COMMAND ${CMAKE_COMMAND}
        -DOUT=${CACHELAB_GENERATED_DIR}/cachelab/build_info.hpp
        -DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}
        -DCOMPILER_ID=${CMAKE_CXX_COMPILER_ID}
        -DCOMPILER_VERSION=${CMAKE_CXX_COMPILER_VERSION}
        "-DFLAGS=${CACHELAB_FLAGS_STRING}"
        -DVARIANT=${CACHELAB_VARIANT}
        -DBUILD_TYPE=${CMAKE_BUILD_TYPE}
        -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/BuildInfo.cmake
    BYPRODUCTS ${CACHELAB_GENERATED_DIR}/cachelab/build_info.hpp
    COMMENT "Recording compiler, flags and git commit"
    VERBATIM)

if(CACHELAB_BUILD_TESTS)
    enable_testing()
endif()

add_subdirectory(src)

if(CACHELAB_BUILD_EXPERIMENTS AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/experiments/CMakeLists.txt)
    add_subdirectory(experiments)
endif()

if(CACHELAB_BUILD_TESTS)
    add_subdirectory(tests)
endif()
