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
    timer.cpp
)
if(APPLE)
    target_sources(cachelab PRIVATE env_macos.cpp counters_null.cpp)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_sources(cachelab PRIVATE env_linux.cpp counters_null.cpp)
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
