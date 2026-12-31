add_library(graph_qt_model STATIC
  graph_data_source.cpp
  graph_data_source.h
  graph_range.h
  graph_types.h
)

target_include_directories(graph_qt_model PUBLIC
  "$<BUILD_INTERFACE:${GRAPH_QT_INCLUDE_ROOT}>")

# The headers default a comparison operator, which a consumer still on C++17
# compiles only as a compiler extension.
target_compile_features(graph_qt_model PUBLIC cxx_std_20)

target_link_libraries(graph_qt_model
  Qt6::Widgets
)

if(GRAPH_QT_BUILD_TESTS)
  # Unit tests.
  add_executable(graph_qt_model_unittests
    graph_data_source_unittest.cpp
    graph_range_unittest.cpp
  )
  target_link_libraries(graph_qt_model_unittests PRIVATE GTest::gtest_main graph_qt_model)
  add_test(NAME graph_qt_model_unittests COMMAND graph_qt_model_unittests)
endif()
