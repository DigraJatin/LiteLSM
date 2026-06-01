cmake_minimum_required(VERSION 3.20)
project(LiteLSM VERSION 1.0.0 LANGUAGES CXX
        DESCRIPTION "An embedded LSM-tree key-value storage engine")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(LITELSM_BUILD_TESTS "Build unit tests" ON)
option(LITELSM_BUILD_EXAMPLES "Build example programs" ON)

# Compiler-specific options
if(MSVC)
    add_compile_options(/W4 /permissive- /EHsc)
else()
    add_compile_options(-Wall -Wextra -Wpedantic)
endif()

find_package(Threads REQUIRED)

# ---- Core library ----
add_library(litelsm
    src/encoding.cpp
    src/memtable.cpp
    src/wal.cpp
    src/sstable.cpp
    src/db_impl.cpp
)
target_include_directories(litelsm
    PUBLIC  ${CMAKE_CURRENT_SOURCE_DIR}/include
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
)
target_link_libraries(litelsm PUBLIC Threads::Threads)

# ---- Examples ----
if(LITELSM_BUILD_EXAMPLES)
    add_executable(litelsm_demo examples/demo.cpp)
    target_link_libraries(litelsm_demo PRIVATE litelsm)
endif()

# ---- Tests ----
if(LITELSM_BUILD_TESTS)
    include(FetchContent)
    FetchContent_Declare(
        googletest
        GIT_REPOSITORY https://github.com/google/googletest.git
        GIT_TAG        v1.14.0
    )
    set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(googletest)

    enable_testing()
    add_subdirectory(tests)
endif()

install(DIRECTORY include/ DESTINATION include)
install(TARGETS litelsm
        RUNTIME DESTINATION bin
        LIBRARY DESTINATION lib
        ARCHIVE DESTINATION lib)
