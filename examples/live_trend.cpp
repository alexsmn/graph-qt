// Smallest useful graph_qt program: one live time series that follows "now".
// Link against the CMake target `graph_qt`.

#include "graph_qt/graph.h"
#include "graph_qt/graph_axis.h"
#include "graph_qt/graph_line.h"
#include "graph_qt/graph_pane.h"
#include "graph_qt/graph_plot.h"
#include "graph_qt/graph_time_helper.h"
#include "graph_qt/model/graph_data_source.h"

#include <QApplication>
#include <QDateTime>
#include <QString>
#include <QTimer>
#include <algorithm>
#include <cmath>
#include <memory>
#include <span>
#include <vector>

class SeriesEnumerator : public views::PointEnumerator {
 public:
  explicit SeriesEnumerator(std::span<const views::GraphPoint> points)
      : points_{points} {}

  // The points still to be returned. Must be exact: the axis uses it to limit
  // how many points are visible.
  size_t GetCount() const override { return points_.size(); }

  bool EnumNext(views::GraphPoint& value) override {
    if (points_.empty())
      return false;
    value = points_.front();
    points_ = points_.subspan(1);
    return true;
  }

 private:
  std::span<const views::GraphPoint> points_;
};

// Points sorted by x, where x is Unix time in seconds.
class SeriesSource : public views::GraphDataSource {
 public:
  void Append(double x, double y, bool good = true) {
    views::GraphPoint point{x, y};
    point.good = good;  // Defaults to false, which draws a thin dotted line.
    points_.push_back(point);

    if (observer_) {
      observer_->OnDataSourceCurrentValueChanged();
      observer_->OnDataSourceHistoryChanged();
    }
  }

  double GetCurrentValue() const override {
    return points_.empty() ? views::kGraphUnknownValue : points_.back().y;
  }

  // The default shows up to six digits, which the axis has no room for.
  QString GetYAxisLabel(double value) const override {
    return QString::number(value, 'f', 1);
  }

  QString GetYAxisTickLabel(double value, double tick_step) const override {
    return QString::number(value, 'f', views::GetTickDecimals(tick_step));
  }

  std::unique_ptr<views::PointEnumerator> EnumPoints(
      double from,
      double to,
      bool include_left_bound,
      bool include_right_bound) override {
    auto first =
        std::ranges::lower_bound(points_, from, {}, &views::GraphPoint::x);
    auto last = std::ranges::upper_bound(first, points_.end(), to, {},
                                         &views::GraphPoint::x);
    // One neighbour beyond each edge, so the line runs to the plot border.
    if (include_left_bound && first != points_.begin())
      --first;
    if (include_right_bound && last != points_.end())
      ++last;
    return std::make_unique<SeriesEnumerator>(
        std::span<const views::GraphPoint>{first, last});
  }

  views::GraphRange GetHorizontalRange() const override {
    if (points_.empty())
      return {};
    return {points_.front().x, points_.back().x, views::GraphRange::TIME};
  }

 private:
  std::vector<views::GraphPoint> points_;
};

// The made-up signal: history and live points must come from the same one.
double SignalAt(double t) {
  return 50 + 10 * std::sin(t / 30.0);
}

int main(int argc, char** argv) {
  QApplication app{argc, argv};

  // Declared before the graph, so it is destroyed after it.
  SeriesSource source;

  const double now = views::ValueFromTime(QDateTime::currentDateTime());
  for (int i = 600; i > 0; --i)
    source.Append(now - i, SignalAt(now - i));

  views::Graph graph;
  // The visible window first: five minutes, with a TIME axis.
  graph.horizontal_axis().SetRange({now - 300, now, views::GraphRange::TIME});
  graph.SetHorizontalScrollBarVisible(true);

  views::GraphPane* pane = graph.AddPane();
  views::GraphLine* line = pane->plot().AddLine(source);
  line->SetColor(QColor{0, 114, 178});
  line->SetLineWeight(2);
  line->set_stepped(false);
  line->set_dots_shown(false);

  // SetRange() switched following off; turn it on after the data is attached.
  graph.horizontal_axis().SetTimeFit(true);

  QTimer timer;
  QObject::connect(&timer, &QTimer::timeout, &graph, [&source] {
    const double t = views::ValueFromTime(QDateTime::currentDateTime());
    source.Append(t, SignalAt(t));
  });
  timer.start(1000);

  graph.resize(900, 500);
  graph.show();
  return QApplication::exec();
}
