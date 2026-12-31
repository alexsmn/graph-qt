---
name: graph-qt
description: Integrate the graph-qt (graph_qt) Qt 6 / C++ time-series graph widget into an application. Use when a project adds, builds or links graph_qt, includes "graph_qt/graph.h", uses views::Graph, GraphPane, GraphLine or GraphDataSource, or needs an interactive trend chart built on this library. Not for Qt Charts, Qt Graphs, QCustomPlot or Qwt.
---

# graph-qt

A Qt 6 Widgets library, namespace `views`, for stacked time-series panes with a
shared horizontal axis. MIT licence. If this file and the headers disagree, trust
the headers.

`Graph` (a `QFrame`) holds one horizontal `GraphAxis` and any number of
`GraphPane`s. Each pane has a vertical axis and a `GraphPlot`; each plot has
`GraphLine`s; each line reads one `GraphDataSource`, which you implement.

## Add it to a build

Build it from source, as part of your project or installed beforehand. It needs
CMake 3.27+, Qt 6 Widgets and C++20 or later (the library compiles itself as
C++23).

```cmake
find_package(Qt6 REQUIRED COMPONENTS Widgets)
add_subdirectory(third_party/graph-qt EXCLUDE_FROM_ALL)
target_link_libraries(my_app PRIVATE graph_qt)
```

Or, without vendoring it (`EXCLUDE_FROM_ALL` here needs CMake 3.28):

```cmake
include(FetchContent)
FetchContent_Declare(graph_qt
  GIT_REPOSITORY https://github.com/alexsmn/graph-qt.git
  GIT_TAG <full commit hash>
  EXCLUDE_FROM_ALL)
FetchContent_MakeAvailable(graph_qt)
```

Or, from a copy installed with `cmake --install` (README.md, "Use an installed
copy"):

```cmake
find_package(graph_qt 0.1 CONFIG REQUIRED)
target_link_libraries(my_app PRIVATE graph_qt::graph_qt)
```

- The CMake target and the include prefix are `graph_qt`, whatever the directory
  is called: `#include "graph_qt/graph.h"`.
- `GRAPH_QT_BUILD_TESTS`, `GRAPH_QT_BUILD_EXAMPLES`, `GRAPH_QT_BUILD_DEMO` and
  `GRAPH_QT_INSTALL` are off in a consuming project, so GoogleTest is not
  needed.
- With vcpkg, list `qtbase` (feature `widgets`) in your own `vcpkg.json`; the
  library's manifest is not read when it is a subdirectory.

**Older checkouts.** If its `CMakeLists.txt` has no `GRAPH_QT_BUILD_TESTS`, update
it. Before that option, the directory had to be named `graph_qt`, GoogleTest was
required, and several behaviours below crashed or hung.

## Start from the example

Copy [examples/live_trend.cpp](../../../examples/live_trend.cpp), at the root of
the graph-qt checkout: a complete program with
a data source, one line, and a window that follows live data. Set-up order
matters:

1. `horizontal_axis().SetRange(...)`: the initial window. Without it nothing is
   drawn. Set before the lines, it also lets the scroll bar size itself.
2. `AddPane()`, then `pane->plot().AddLine(source)`.
3. `horizontal_axis().SetTimeFit(true)` to follow new data. Do it last, because
   `SetRange()` turns following off.

## Write the data source

- `EnumPoints(from, to, ...)` returns points in ascending x **within the range**.
  A source that ignores the range defeats the point limit below, and every
  repaint and update then walks the whole history.
- `GetCount()` must equal the number of points `EnumNext()` will return.
- The two `include_*_bound` flags are undocumented. The example reads them as
  "add the neighbour just outside", which carries the line to the plot edge.
- `GraphPoint::good` defaults to `false`, drawn thin and dotted. Set it to `true`
  for normal data; a bad point is still joined to its neighbours. To break the
  line, set `GraphPoint::gap` on the last known point: nothing is drawn from it
  to the next one. Filter out NaN.
- Time is Unix seconds as `double`: `ValueFromTime(QDateTime)`. Return a
  `GraphRange` of kind `GraphRange::TIME` from `GetHorizontalRange()`, and use the
  same kind for every source in a graph, or a debug assertion fails.
- "No value" is `kGraphUnknownValue`, not NaN.
- After a change, call `OnDataSourceHistoryChanged()` on `observer_` if it is not
  null, and `OnDataSourceCurrentValueChanged()` for the value badge on the axis.
  Each history call re-reads the visible points, so notify once per batch.

The horizontal axis shows at most about 10,000 points per line: a wider range is
cut from the left, so `range()` can differ from what you set. The cut happens
only when the range changes while the lines are attached. A wide range set before
the lines stays uncut, and slow, until then, so for long history that is not
followed live call `SetRange()` after `AddLine()`. Or return down-sampled points
when the range is wide.

## Ownership and threads

- `Graph` owns panes and plots own lines. Create them with `AddPane()` and
  `AddLine()`, and remove them with `DeletePane()` and `DeleteLine()`. Never put
  them on the stack or `delete` them yourself.
- **Data sources stay yours and must outlive their lines.** Otherwise a debug
  build asserts and a release build uses freed memory. The usual trap is a window
  with a source member and `graph_ = new Graph(this)`: members die before child
  widgets. Call `graph_->DeleteAllPanes()` in the window's destructor.
- One source object feeds one line, because it holds a single observer. To show
  the same data twice, use two sources over shared storage.
- To detach a source, call `line->SetDataSource(nullptr)` or delete the line.
- `AddCursor()` returns a reference that stays valid until that cursor is deleted.
- A `Graph::Controller` is not owned either; it must outlive its use.
- Everything runs on the GUI thread and nothing is locked. Hand data over from a
  worker with a queued signal or `QMetaObject::invokeMethod`.

## Common tasks

| Task | Call |
| --- | --- |
| Stack another pane | `graph.AddPane()` |
| Show or zoom to a time window | `graph.horizontal_axis().SetRange({t0, t1, GraphRange::TIME})` |
| Follow live data, or stop | `graph.horizontal_axis().SetTimeFit(bool)` |
| Scroll bar | `graph.SetHorizontalScrollBarVisible(true)` |
| Line look | `SetColor`, `SetLineWeight` (1 to 10), `set_stepped`, `set_dots_shown`, `set_dashed` |
| Alarm limits | `source.limit_hi_ = 80;` (also `limit_lo_`, `limit_hihi_`, `limit_lolo_`), styled with `line->SetLimitStyle(GraphLine::LimitBand::kHi, {color, "HI"})` |
| Cursor | `graph.horizontal_axis().AddCursor(x)`, then `graph.MoveCursor`, `SelectCursor`, `DeleteCursor` |
| React to panning or cursors | subclass `Graph::Controller`, `graph.set_controller(&c)` |
| React to any range change | connect to `GraphAxis::rangeChanged` |
| Value labels and units | override `GetYAxisLabel` in the source; a pane's ticks use its first line |
| Time labels | override `Graph::GetXAxisLabel` and `GetCursorLabel` |
| Background | set the palette colour for `graph.backgroundRole()`; grid and text follow it |

Built-in mouse actions: drag the plot to pan, drag the time axis to stretch it,
click an axis to add a cursor, right-click to delete the selected one.

**Fixed vertical scale.** Lines scale to the visible data by default, and a
constant signal then has an empty range and sits on the bottom edge. Call
`line->SetVerticalRange({0, 100})`; it holds until `set_auto_range(true)`. If the
scale belongs to the data, override `GetVerticalRange()` in the source and call
`line->set_auto_range(false)` before attaching it.

## Do not rely on

- `GraphPlot::set_zooming(true)`: it starts a rubber band, but the code that would
  zoom is commented out. There is no wheel zoom either. Change the axis range.
- `Graph::Zoom()` with auto-ranged lines: the vertical part is recalculated at
  once. Use `SetVerticalRange()` on the lines and `SetRange()` on the time axis.
- `set_smooth(true)`: stored, never drawn.
- `set_*` flags repainting by themselves: call `pane->plot().update()`.
- The scroll range shrinking when you drop old points: call
  `horizontal_axis().SetScrollRange(...)` yourself.
- A `LINEAR` x axis with very large numbers: ticks come from a time table and are
  never more than 86,400 apart. Rescale x instead.
- Anything in `graph_qt/test/`: those sources ignore the requested range or leave
  `good` unset.
