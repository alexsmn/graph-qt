# graph-qt

A Qt 6 Widgets library for live time-series charts. MIT licensed, no
dependencies beyond Qt.

![A line chart whose time axis scrolls as new points arrive](docs/live-trend.gif)

*[examples/live_trend.cpp](examples/live_trend.cpp), sped up 20 times.*

- **Follows live data.** The time axis scrolls with the newest data until the
  user pans.
- **Stacked panes.** Several plots share one time axis.
- **Made for long histories.** The widget asks your data source only for the
  points in the visible range, and shortens a range that holds more than about
  10,000 points of a line.
- **Built for process data.** Low and high alarm limits, points marked as bad
  quality, gaps, stepped or straight lines, cursors.

## Add it to your project

```cmake
include(FetchContent)
find_package(Qt6 REQUIRED COMPONENTS Widgets)

FetchContent_Declare(graph_qt
  GIT_REPOSITORY https://github.com/alexsmn/graph-qt.git
  GIT_TAG main)  # or a full commit hash, to pin the version
FetchContent_MakeAvailable(graph_qt)

target_link_libraries(my_app PRIVATE graph_qt)
```

You need CMake 3.27, Qt 6 and a C++23 compiler. Your own code can stay on C++20.

A copy inside your repository works too: replace the `FetchContent` lines with
`add_subdirectory(third_party/graph-qt)`. The directory may have any name; the
headers are always included as `"graph_qt/graph.h"`. Either way the unit tests,
the demo and the examples are not built, and GoogleTest is not needed.

### Use an installed copy

Build and install the library once:

```bash
git clone https://github.com/alexsmn/graph-qt.git
cmake -S graph-qt -B graph-qt/build/install -G Ninja \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=/path/to/qt \
  -DGRAPH_QT_BUILD_TESTS=OFF
cmake --build graph-qt/build/install
cmake --install graph-qt/build/install --prefix /path/to/graph_qt
```

Then find it from your project, with both paths in `CMAKE_PREFIX_PATH`:

```cmake
find_package(graph_qt 0.1 CONFIG REQUIRED)
target_link_libraries(my_app PRIVATE graph_qt::graph_qt)
```

The package finds Qt Widgets itself. Use the same Qt as for the build, or a
newer Qt 6.

## Your first chart

```cpp
views::Graph graph;
graph.horizontal_axis().SetRange({now - 300, now, views::GraphRange::TIME});

views::GraphPane* pane = graph.AddPane();
views::GraphLine* line = pane->plot().AddLine(source);
line->SetColor(QColor{0, 114, 178});

graph.horizontal_axis().SetTimeFit(true);  // follow live data
graph.show();
```

`source` is your implementation of `views::GraphDataSource`, and `now` is Unix
time in seconds. The complete program, with a data source you can copy, is
[examples/live_trend.cpp](examples/live_trend.cpp).

## Screenshots

![Basic Graph](testdata/basic_graph.png)
![Multiple Lines](testdata/multiple_lines.png)
![Multiple Panes](testdata/multiple_panes.png)

## Build the library itself

You need CMake 3.27 or later, Ninja, a C++23 compiler and
[vcpkg](https://github.com/microsoft/vcpkg), with `VCPKG_ROOT` set in the
environment. CI builds with Visual Studio on Windows, GCC on Ubuntu 24.04 and
AppleClang on macOS.

```bash
# Configure
cmake --preset ninja

# Build
cmake --build --preset release      # or: debug, relwithdebinfo

# Run tests
ctest --preset test-release         # or: test-debug
```

The first configure builds Qt from `vcpkg.json`, which takes a while. To use a
Qt you already have, configure without the preset:

```bash
cmake -S . -B build/system-qt -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH=/path/to/qt -DGRAPH_QT_BUILD_TESTS=OFF
cmake --build build/system-qt
```

On Linux, the Qt that `vcpkg.json` describes cannot open windows: it has no
`xcb` platform plugin. Set `QT_QPA_PLATFORM=offscreen` for `ctest`, and use a Qt
of your own, as above, to run the demo and the example.

On Windows, run from a Visual Studio Developer Command Prompt so `cl.exe` is on
`PATH`. Other machine-specific settings, such as the target triplet or a
compiler launcher, go in `.scada-local.cmake` beside `build-support/`; see
[build-support/README.md](build-support/README.md).

The preset puts its output in `build/ninja/bin/<config>/`:

- `graph_qt`: the static library
- `graph_qt_tester`: a demo application
- `graph_qt_live_trend`: the example above
- `graph_qt_unittests`, `graph_qt_model_unittests`: the unit tests

[CONTRIBUTING.md](CONTRIBUTING.md) covers the golden images and clang-tidy.

## License

MIT. See [LICENSE](LICENSE).
