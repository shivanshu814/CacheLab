include(FetchContent)
FetchContent_Declare(googletest
    URL https://github.com/google/googletest/archive/refs/tags/v1.15.2.tar.gz
    URL_HASH SHA256=7b42b4d6ed48810c5362c265a17faebe90dc2373c885e5216439d37927f02926
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SYSTEM)
set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)
set_target_properties(gtest gtest_main gmock gmock_main PROPERTIES COMPILE_WARNING_AS_ERROR OFF)
include(GoogleTest)

add_executable(cachelab_tests
    test_bench.cpp
    test_cli.cpp
    test_counters.cpp
    test_json.cpp
    test_memory.cpp
    test_random.cpp
    test_runner.cpp
    test_stats.cpp
    test_thread_pool.cpp
    test_timer.cpp
)
target_link_libraries(cachelab_tests PRIVATE cachelab::cachelab cachelab_warnings GTest::gtest_main)
gtest_discover_tests(cachelab_tests DISCOVERY_TIMEOUT 60)
