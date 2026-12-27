if(NOT TARGET graph_qt)
  # Only the SCADA products come through here, and each runs this product's
  # tests with its own. CMakeLists.txt leaves them off for everyone else.
  if(NOT DEFINED GRAPH_QT_BUILD_TESTS)
    set(GRAPH_QT_BUILD_TESTS ON)
  endif()
  add_subdirectory(${CMAKE_CURRENT_LIST_DIR} graph_qt)
endif()
