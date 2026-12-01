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

# Демонстрация использования графа и дерева (задание №1).
add_executable(graph_use examples/graph_use.cpp)
target_link_libraries(graph_use PRIVATE graph)

include(CTest)
if(BUILD_TESTING)
    find_package(GTest REQUIRED)
    include(GoogleTest)

    add_executable(graph_tests tests/graph_test.cpp tests/tree_test.cpp)
    target_link_libraries(graph_tests PRIVATE graph GTest::gtest GTest::gtest_main)
    gtest_discover_tests(graph_tests)
endif()
