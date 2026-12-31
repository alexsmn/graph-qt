# A project outside graph_qt that uses the installed package. It names nothing
# from the source tree, and is configured on its own.
cmake_minimum_required(VERSION 3.27)
project(graph_qt_package_test LANGUAGES CXX)

# The oldest standard README.md promises to a consumer.
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(graph_qt 0.1 CONFIG REQUIRED)

add_executable(graph_qt_package_test main.cpp)
target_link_libraries(graph_qt_package_test PRIVATE graph_qt::graph_qt)
