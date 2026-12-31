// Builds a chart from the installed headers and library, and draws it once.

// Every public header, so that one left out of the install fails here.
#include "graph_qt/graph.h"
#include "graph_qt/graph_axis.h"
#include "graph_qt/graph_cursor.h"
#include "graph_qt/graph_line.h"
#include "graph_qt/graph_pane.h"
#include "graph_qt/graph_plot.h"
#include "graph_qt/graph_time_helper.h"
#include "graph_qt/graph_widget.h"
#include "graph_qt/horizontal_scroll_bar_controller.h"
#include "graph_qt/model/graph_data_source.h"
#include "graph_qt/model/graph_range.h"
#include "graph_qt/model/graph_types.h"

#if __has_include("graph_qt/test/test_data_source.h")
#error "A test header is installed."
#endif

#include <QApplication>
#include <QImage>
#include <memory>

namespace {

// A line with no points.
class EmptyPoints : public views::PointEnumerator {
 public:
  size_t GetCount() const override { return 0; }
  bool EnumNext(views::GraphPoint&) override { return false; }
};

class EmptySource : public views::GraphDataSource {
 public:
  std::unique_ptr<views::PointEnumerator> EnumPoints(double,
                                                     double,
                                                     bool,
                                                     bool) override {
    return std::make_unique<EmptyPoints>();
  }
};

}  // namespace

int main(int argc, char** argv) {
  QApplication app{argc, argv};

  EmptySource source;
  views::Graph graph;
  graph.horizontal_axis().SetRange({0, 300, views::GraphRange::TIME});
  graph.AddPane()->plot().AddLine(source);
  graph.resize(400, 300);

  return graph.grab().toImage().isNull() ? 1 : 0;
}
