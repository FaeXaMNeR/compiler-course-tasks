cmake_minimum_required(VERSION 3.16)

project(compiler_course_tools LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(GRAPH_ENABLE_DEBUG_CHECKS "Проверять инварианты графа после каждого изменения" ON)
if(GRAPH_ENABLE_DEBUG_CHECKS)
    add_compile_definitions(DEBUG)
endif()

add_library(graph STATIC tools/graph.cpp)
target_include_directories(graph PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/tools)

add_library(ilyxa_vm STATIC runtime/ilyxa_vm.cpp)
target_include_directories(ilyxa_vm PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/runtime)

add_library(backend STATIC
    backend/ast_to_hir.cpp
    backend/c_emitter.cpp
    backend/optimize.cpp
    backend/verify.cpp
    backend/cfg.cpp
    backend/lower.cpp)
target_include_directories(backend PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/backend)
target_link_libraries(backend PUBLIC graph)

add_executable(graph_use examples/graph_use.cpp)
target_link_libraries(graph_use PRIVATE graph)

add_executable(frontend ilyxacc/frontend.cpp)
target_link_libraries(frontend PRIVATE graph backend ilyxa_vm)

include(CTest)
if(BUILD_TESTING)
    find_package(GTest REQUIRED)
    include(GoogleTest)

    add_executable(graph_tests tests/graph_test.cpp tests/tree_test.cpp)
    target_link_libraries(graph_tests PRIVATE graph GTest::gtest GTest::gtest_main)
    gtest_discover_tests(graph_tests)

    add_executable(optimizer_tests tests/optimizer_test.cpp)
    target_link_libraries(optimizer_tests PRIVATE backend GTest::gtest GTest::gtest_main)
    gtest_discover_tests(optimizer_tests)

    add_executable(hir_tests tests/hir_test.cpp)
    target_link_libraries(hir_tests PRIVATE backend GTest::gtest GTest::gtest_main)
    gtest_discover_tests(hir_tests)

    add_executable(lower_tests tests/lower_test.cpp)
    target_link_libraries(lower_tests PRIVATE backend GTest::gtest GTest::gtest_main)
    gtest_discover_tests(lower_tests)
endif()
