add_library(cachelab
    json.cpp
    memory.cpp
    random.cpp
    stats.cpp
    timer.cpp
)
add_library(cachelab::cachelab ALIAS cachelab)
add_dependencies(cachelab cachelab_build_info)
target_include_directories(cachelab PUBLIC
    ${PROJECT_SOURCE_DIR}/include
    ${CACHELAB_GENERATED_DIR})
target_compile_features(cachelab PUBLIC cxx_std_20)
target_link_libraries(cachelab
    PUBLIC cachelab_variant Threads::Threads
    PRIVATE cachelab_warnings)
