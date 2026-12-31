# Install rules: the libraries, the public headers and a CMake package, so that
# another project can write
#
#   find_package(graph_qt CONFIG REQUIRED)
#   target_link_libraries(my_app PRIVATE graph_qt::graph_qt)
#
# Included by the root CMakeLists.txt when GRAPH_QT_INSTALL is on.

include(CMakePackageConfigHelpers)
include(GNUInstallDirs)

set(_graph_qt_package_dir "${CMAKE_INSTALL_LIBDIR}/cmake/graph_qt")

# graph_qt_model is an implementation detail of the split into directories, but
# a static library's dependencies have to be installed with it.
#
# The postfix keeps the Debug libraries apart from the others, so that both can
# be installed into one prefix.
set_target_properties(graph_qt graph_qt_model PROPERTIES DEBUG_POSTFIX d)
install(TARGETS graph_qt graph_qt_model
  EXPORT graph_qt-targets
  ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
  INCLUDES DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")

foreach(_graph_qt_header IN LISTS GRAPH_QT_PUBLIC_HEADERS)
  get_filename_component(_graph_qt_header_dir "${_graph_qt_header}" DIRECTORY)
  install(FILES "${_graph_qt_header}"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/graph_qt/${_graph_qt_header_dir}")
endforeach()
unset(_graph_qt_header)
unset(_graph_qt_header_dir)

install(EXPORT graph_qt-targets
  NAMESPACE graph_qt::
  DESTINATION "${_graph_qt_package_dir}")

configure_package_config_file(
  "${CMAKE_CURRENT_LIST_DIR}/graph_qt-config.cmake.in"
  "${CMAKE_CURRENT_BINARY_DIR}/graph_qt-config.cmake"
  INSTALL_DESTINATION "${_graph_qt_package_dir}"
  NO_SET_AND_CHECK_MACRO)

# Before 1.0 a minor version may change the interface.
write_basic_package_version_file(
  "${CMAKE_CURRENT_BINARY_DIR}/graph_qt-config-version.cmake"
  VERSION "${graph_qt_VERSION}"
  COMPATIBILITY SameMinorVersion)

install(FILES
  "${CMAKE_CURRENT_BINARY_DIR}/graph_qt-config.cmake"
  "${CMAKE_CURRENT_BINARY_DIR}/graph_qt-config-version.cmake"
  DESTINATION "${_graph_qt_package_dir}")
unset(_graph_qt_package_dir)
