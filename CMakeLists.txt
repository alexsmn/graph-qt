cmake_minimum_required(VERSION 3.27)

# The shared build-support kit (ADR 0011): at this product's root in an export,
# at the tree root in the monorepo. Before project(), so the machine config it
# reads can still set the vcpkg variables the toolchain consumes there.
set(_scada_dir "${CMAKE_CURRENT_SOURCE_DIR}")
while(NOT EXISTS "${_scada_dir}/build-support/ScadaProducts.cmake")
  get_filename_component(_scada_parent "${_scada_dir}" DIRECTORY)
  if(_scada_parent STREQUAL _scada_dir)
    message(FATAL_ERROR
      "build-support/ not found above ${CMAKE_CURRENT_SOURCE_DIR}")
  endif()
  set(_scada_dir "${_scada_parent}")
endwhile()
include("${_scada_dir}/build-support/ScadaProducts.cmake")
include("${_scada_dir}/build-support/ScadaProductBase.cmake")
unset(_scada_dir)
unset(_scada_parent)

scada_product_prologue()

project(graph_qt VERSION 0.1.0)

scada_product_base()

find_package(Qt6 COMPONENTS Widgets REQUIRED)

# The shared kit's headers (`scada_qt_offscreen_platform.h`,
# `scada_qt_golden_image.h`) reach only the test executable that includes them,
# through its own target_include_directories() below -- never the whole
# directory, which also reached graph_qt and every consumer that splices this
# product in (backlog 1063). The path resolves in both layouts --
# SCADA_PRODUCT_SEARCH_ROOT is the tree root in the monorepo and this product
# root in an export, and `build-support/` sits beneath it in both.
#
# Configure fails if this product adds a directory-scoped include path again.
# It compares against what the directory inherited, since a consumer that
# splices graph_qt in may legitimately carry its own.
get_directory_property(_graph_qt_inherited_include_dirs INCLUDE_DIRECTORIES)
function(_graph_qt_forbid_directory_include_dirs)
  get_directory_property(_dirs DIRECTORY ${graph_qt_SOURCE_DIR}
                         INCLUDE_DIRECTORIES)
  if(NOT "${_dirs}" STREQUAL "${_graph_qt_inherited_include_dirs}")
    message(FATAL_ERROR
      "graph_qt sets directory-scoped include directories (${_dirs}); "
      "publish them from a target instead (backlog 1063).")
  endif()
endfunction()
cmake_language(DEFER DIRECTORY ${graph_qt_SOURCE_DIR} CALL
  _graph_qt_forbid_directory_include_dirs)

# On for a build of this product itself and for the SCADA products, which
# splice it in through FindGraphQt.cmake and run its suite. Off for any other
# project that calls add_subdirectory(): it then needs no GoogleTest, and its
# ctest does not list test executables it never builds.
option(GRAPH_QT_BUILD_TESTS "Build the graph_qt unit tests (needs GoogleTest)"
  ${PROJECT_IS_TOP_LEVEL})
if(GRAPH_QT_BUILD_TESTS)
  enable_testing()
  find_package(GTest REQUIRED)
endif()

# The headers are included as "graph_qt/<header>", and the directory this
# product is checked out into may have any other name: a plain `git clone` of
# the public repository makes it graph-qt. So the include root is generated: a
# graph_qt/ of one-line headers, each including the real one. Forwarding
# headers rather than a symlink, which Windows does not let every user create.
set(GRAPH_QT_INCLUDE_ROOT "${CMAKE_CURRENT_BINARY_DIR}/include")
set(GRAPH_QT_PUBLIC_HEADERS
    graph.h
    graph_axis.h
    graph_cursor.h
    graph_line.h
    graph_pane.h
    graph_plot.h
    graph_time_helper.h
    graph_widget.h
    horizontal_scroll_bar_controller.h
    model/graph_data_source.h
    model/graph_range.h
    model/graph_types.h)
# test/test_data_source.h is for tests and the demo, and is never installed.
foreach(_graph_qt_header IN LISTS GRAPH_QT_PUBLIC_HEADERS
                         ITEMS test/test_data_source.h)
  # Written as is: file(CONFIGURE) would expand an @...@ in the path. Only when
  # the text differs, so that a reconfigure rebuilds nothing.
  set(_graph_qt_forward "${GRAPH_QT_INCLUDE_ROOT}/graph_qt/${_graph_qt_header}")
  set(_graph_qt_text
    "#pragma once\n#include \"${CMAKE_CURRENT_SOURCE_DIR}/${_graph_qt_header}\"\n")
  set(_graph_qt_old_text "")
  if(EXISTS "${_graph_qt_forward}")
    file(READ "${_graph_qt_forward}" _graph_qt_old_text)
  endif()
  if(NOT "${_graph_qt_old_text}" STREQUAL "${_graph_qt_text}")
    file(WRITE "${_graph_qt_forward}" "${_graph_qt_text}")
  endif()
endforeach()
unset(_graph_qt_header)
unset(_graph_qt_forward)
unset(_graph_qt_text)
unset(_graph_qt_old_text)

add_subdirectory(model)

add_library(graph_qt STATIC
  graph.cpp
  graph.h
  graph_axis.cpp
  graph_axis.h
  graph_cursor.h
  graph_line.cpp
  graph_line.h
  graph_pane.cpp
  graph_pane.h
  graph_plot.cpp
  graph_plot.h
  graph_time_helper.h
  graph_widget.cpp
  graph_widget.h
  horizontal_scroll_bar_controller.cpp
  horizontal_scroll_bar_controller.h
  test/test_data_source.h
)

target_link_libraries(graph_qt
  Qt6::Widgets
  graph_qt_model
)

target_include_directories(graph_qt PUBLIC
  "$<BUILD_INTERFACE:${GRAPH_QT_INCLUDE_ROOT}>")

# The name find_package() gives the installed library, so that a project links
# the same target whichever way it gets graph_qt.
add_library(graph_qt::graph_qt ALIAS graph_qt)

set_property(TARGET graph_qt PROPERTY AUTOMOC ON)

if(GRAPH_QT_BUILD_TESTS)
  # Unit tests.
  add_executable(graph_qt_unittests
    graph_rendering_unittest.cpp
    graph_unittest.cpp
    test/unittest_main.cpp
    # The shared golden-image helper's own test, from the build kit. One copy,
    # compiled by every product that uses the header, so each still verifies it
    # in its own build. Named by absolute path because the kit is at the tree
    # root in the monorepo and at this product's root in an export.
    "${SCADA_BUILD_SUPPORT_DIR}/scada_qt_golden_image_unittest.cpp"
  )
  target_link_libraries(graph_qt_unittests PRIVATE GTest::gmock graph_qt)
  target_include_directories(graph_qt_unittests PRIVATE "${SCADA_BUILD_SUPPORT_DIR}")
  add_test(NAME graph_qt_unittests COMMAND graph_qt_unittests
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
  )

  # Installs this build and has a project outside it find, link and run the
  # result. Not on Windows, where it has never been run.
  if(PROJECT_IS_TOP_LEVEL AND NOT WIN32)
    add_test(NAME graph_qt_package COMMAND "${CMAKE_COMMAND}"
      "-DBUILD_DIR=${CMAKE_CURRENT_BINARY_DIR}"
      "-DCONFIG=$<CONFIG>"
      "-DCXX_COMPILER=${CMAKE_CXX_COMPILER}"
      "-DTOOLCHAIN_FILE=${CMAKE_TOOLCHAIN_FILE}"
      "-DVCPKG_INSTALLED_DIR=${VCPKG_INSTALLED_DIR}"
      "-DVCPKG_TARGET_TRIPLET=${VCPKG_TARGET_TRIPLET}"
      "-DPREFIX_PATH=${CMAKE_PREFIX_PATH}"
      -P "${CMAKE_CURRENT_SOURCE_DIR}/test/package/run_test.cmake")
  endif()
endif()

# On for a build of this product itself; off for a project that adds the
# library to its own build, unless it asks for the install rules too.
option(GRAPH_QT_INSTALL "Generate the graph_qt install rules"
  ${PROJECT_IS_TOP_LEVEL})
if(GRAPH_QT_INSTALL)
  include(cmake/GraphQtInstall.cmake)
endif()

# On for a build of this product itself, and off for every consumer.
option(GRAPH_QT_BUILD_DEMO "Build the graph_qt_tester demo application"
  ${PROJECT_IS_TOP_LEVEL})
if(GRAPH_QT_BUILD_DEMO)
  add_subdirectory(app)
endif()

# The programs README.md points at. On for a build of this product itself, so
# that they cannot stop compiling unnoticed; off for every consumer.
option(GRAPH_QT_BUILD_EXAMPLES "Build the graph_qt example programs"
  ${PROJECT_IS_TOP_LEVEL})
if(GRAPH_QT_BUILD_EXAMPLES)
  add_subdirectory(examples)
endif()

# Last, because it walks the targets that exist by now: the test executables
# get the offscreen platform plugin linked in, so a static Qt can honour the
# headless default `test/unittest_main.cpp` applies on macOS and so
# `QT_QPA_PLATFORM=offscreen` works for a standalone ctest run. Neither was
# true until 2026-09-20 -- see the same comment in view_manager_qt, and
# backlog 808.
if(GRAPH_QT_BUILD_TESTS)
  scada_qt_import_offscreen_platform_into_tests()
endif()
