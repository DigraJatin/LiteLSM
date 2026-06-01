include(GoogleTest)

add_executable(litelsm_tests
    test_encoding.cpp
    test_memtable.cpp
    test_sstable.cpp
    test_db.cpp
)

target_link_libraries(litelsm_tests
    PRIVATE
        litelsm
        GTest::gtest_main
)

# The internal headers (encoding.h, sstable.h, ...) live under src/.
target_include_directories(litelsm_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)

gtest_discover_tests(litelsm_tests)
