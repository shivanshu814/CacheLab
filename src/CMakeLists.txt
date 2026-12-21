add_library(cachelab
    bench.cpp
    cli.cpp
    counters.cpp
    env.cpp
    json.cpp
    memory.cpp
    placement.cpp
    random.cpp
    runner.cpp
    stats.cpp
    thread_pool.cpp
    timer.cpp
)
if(APPLE)
    target_sources(cachelab PRIVATE env_macos.cpp)
    if(CMAKE_SYSTEM_PROCESSOR MATCHES "arm64|aarch64")
        target_sources(cachelab PRIVATE counters_kperf.cpp)
        target_link_libraries(cachelab PRIVATE ${CMAKE_DL_LIBS})
    else()
        target_sources(cachelab PRIVATE counters_null.cpp)
    endif()
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_sources(cachelab PRIVATE env_linux.cpp counters_perf.cpp)
else()
    message(FATAL_ERROR "CacheLab supports macOS and Linux")
endif()

add_library(cachelab::cachelab ALIAS cachelab)
add_dependencies(cachelab cachelab_build_info)
target_include_directories(cachelab PUBLIC
    ${PROJECT_SOURCE_DIR}/include
    ${CACHELAB_GENERATED_DIR})
target_compile_features(cachelab PUBLIC cxx_std_20)
target_link_libraries(cachelab
    PUBLIC cachelab_variant Threads::Threads
    PRIVATE cachelab_warnings)

add_library(cachelab_main STATIC main.cpp)
target_link_libraries(cachelab_main PUBLIC cachelab PRIVATE cachelab_warnings)
