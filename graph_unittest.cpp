#include "graph_qt/graph.h"

#include "graph_qt/graph_axis.h"
#include "graph_qt/graph_line.h"
#include "graph_qt/graph_pane.h"
#include "graph_qt/graph_plot.h"
#include "test/test_data_source.h"

#include <gmock/gmock.h>

#include <QApplication>
#include <QContextMenuEvent>
#include <QDateTime>
#include <QFontMetrics>
#include <QHelpEvent>
#include <QImage>
#include <QMouseEvent>
#include <QScrollBar>
#include <QSplitter>
#include <QToolTip>
#include <algorithm>
#include <cmath>
#include <ctime>
#include <initializer_list>
#include <iterator>
#include <limits>
#include <memory>
#include <numeric>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

using namespace ::testing;

namespace views {

class GraphTest : public Test {
 protected:
  // The data source must outlive the graph.
  TestDataSource data_source_;

  Graph graph_;
};

class TestGraphController final : public Graph::Controller {
 public:
  void OnGraphActivated() override { ++activation_count; }

  void OnGraphSelectPane() override { ++selection_count; }

  int activation_count = 0;
  int selection_count = 0;
};

TEST_F(GraphTest, AddPane) {
  auto* pane = graph_.AddPane();
  EXPECT_THAT(graph_.panes(), ElementsAre(pane));
}

TEST_F(GraphTest, AddLine) {
  auto* pane = graph_.AddPane();
  auto* line = pane->plot().AddLine(data_source_);
  EXPECT_THAT(pane->plot().lines(), ElementsAre(line));
}

TEST_F(GraphTest, TimeFit) {
  auto* pane = graph_.AddPane();
  pane->plot().AddLine(data_source_);

  auto data_range = data_source_.GetHorizontalRange();
  // View only 10% of the whole data range.
  GraphRange view_range{data_range.low(),
                        data_range.low() + data_range.delta() / 10};

  graph_.horizontal_axis().SetRange(view_range);
  graph_.horizontal_axis().SetTimeFit(true);

  // Expect that the viewed range was shifted to the high bound.
  EXPECT_EQ(
      graph_.horizontal_axis().range(),
      GraphRange(data_range.high() - view_range.delta(), data_range.high()));
}

TEST_F(GraphTest, AddMultiplePanes) {
  auto* pane1 = graph_.AddPane();
  auto* pane2 = graph_.AddPane();
  auto* pane3 = graph_.AddPane();

  EXPECT_THAT(graph_.panes(), ElementsAre(pane1, pane2, pane3));
}

TEST_F(GraphTest, DeletePane) {
  auto* pane1 = graph_.AddPane();
  auto* pane2 = graph_.AddPane();
  auto* pane3 = graph_.AddPane();

  graph_.DeletePane(*pane2);

  EXPECT_THAT(graph_.panes(), ElementsAre(pane1, pane3));
}

TEST_F(GraphTest, DeleteAllPanes) {
  graph_.AddPane();
  graph_.AddPane();
  graph_.AddPane();

  graph_.DeleteAllPanes();

  EXPECT_TRUE(graph_.panes().empty());
}

TEST_F(GraphTest, GetNextPane) {
  auto* pane1 = graph_.AddPane();
  auto* pane2 = graph_.AddPane();
  auto* pane3 = graph_.AddPane();

  EXPECT_EQ(graph_.GetNextPane(pane1), pane2);
  EXPECT_EQ(graph_.GetNextPane(pane2), pane3);
  EXPECT_EQ(graph_.GetNextPane(pane3), nullptr);
}

TEST_F(GraphTest, GetPrevPane) {
  auto* pane1 = graph_.AddPane();
  auto* pane2 = graph_.AddPane();
  auto* pane3 = graph_.AddPane();

  EXPECT_EQ(graph_.GetPrevPane(pane1), nullptr);
  EXPECT_EQ(graph_.GetPrevPane(pane2), pane1);
  EXPECT_EQ(graph_.GetPrevPane(pane3), pane2);
}

TEST_F(GraphTest, SelectPane) {
  auto* pane1 = graph_.AddPane();
  auto* pane2 = graph_.AddPane();

  EXPECT_EQ(graph_.selected_pane(), nullptr);

  graph_.SelectPane(pane1);
  EXPECT_EQ(graph_.selected_pane(), pane1);

  graph_.SelectPane(pane2);
  EXPECT_EQ(graph_.selected_pane(), pane2);

  graph_.SelectPane(nullptr);
  EXPECT_EQ(graph_.selected_pane(), nullptr);
}

TEST_F(GraphTest, ActivateOnGraphClick) {
  TestGraphController controller;
  graph_.set_controller(&controller);

  QMouseEvent press{QEvent::MouseButtonPress, QPointF{10, 10},
                    QPointF{100, 100},        Qt::LeftButton,
                    Qt::LeftButton,           Qt::NoModifier};
  QApplication::sendEvent(&graph_, &press);

  EXPECT_EQ(controller.activation_count, 1);
}

TEST_F(GraphTest, ActivateOnEmptySplitterClick) {
  TestGraphController controller;
  graph_.set_controller(&controller);
  auto* splitter = graph_.findChild<QSplitter*>();
  ASSERT_THAT(splitter, NotNull());

  QMouseEvent press{QEvent::MouseButtonPress, QPointF{10, 10},
                    QPointF{100, 100},        Qt::LeftButton,
                    Qt::LeftButton,           Qt::NoModifier};
  QApplication::sendEvent(splitter, &press);

  EXPECT_GE(controller.activation_count, 1);
}

TEST_F(GraphTest, ActivateOnPanePlotAndAxisClick) {
  TestGraphController controller;
  graph_.set_controller(&controller);
  auto* pane = graph_.AddPane();

  QMouseEvent pane_press{QEvent::MouseButtonPress, QPointF{10, 10},
                         QPointF{100, 100},        Qt::LeftButton,
                         Qt::LeftButton,           Qt::NoModifier};
  QApplication::sendEvent(pane, &pane_press);
  int activation_count = controller.activation_count;
  EXPECT_GE(activation_count, 1);

  QMouseEvent plot_press{QEvent::MouseButtonPress, QPointF{10, 10},
                         QPointF{100, 100},        Qt::LeftButton,
                         Qt::LeftButton,           Qt::NoModifier};
  QApplication::sendEvent(&pane->plot(), &plot_press);
  EXPECT_GT(controller.activation_count, activation_count);
  activation_count = controller.activation_count;

  QMouseEvent axis_press{QEvent::MouseButtonPress, QPointF{10, 10},
                         QPointF{100, 100},        Qt::LeftButton,
                         Qt::LeftButton,           Qt::NoModifier};
  QApplication::sendEvent(&pane->vertical_axis(), &axis_press);
  EXPECT_GT(controller.activation_count, activation_count);
}

TEST_F(GraphTest, AddMultipleLines) {
  TestDataSource data_source2;
  auto* pane = graph_.AddPane();

  auto* line1 = pane->plot().AddLine(data_source_);
  auto* line2 = pane->plot().AddLine(data_source2);

  EXPECT_THAT(pane->plot().lines(), ElementsAre(line1, line2));
  EXPECT_EQ(pane->plot().primary_line(), line1);

  // Clean up lines before local data_source2 is destroyed.
  pane->plot().DeleteAllLines();
}

TEST_F(GraphTest, DeleteLine) {
  TestDataSource data_source2;
  auto* pane = graph_.AddPane();

  auto* line1 = pane->plot().AddLine(data_source_);
  auto* line2 = pane->plot().AddLine(data_source2);

  pane->plot().DeleteLine(*line1);

  EXPECT_THAT(pane->plot().lines(), ElementsAre(line2));
  EXPECT_EQ(pane->plot().primary_line(), line2);

  // Clean up remaining line before local data_source2 is destroyed.
  pane->plot().DeleteAllLines();
}

TEST_F(GraphTest, DeleteAllLines) {
  TestDataSource data_source2;
  auto* pane = graph_.AddPane();

  pane->plot().AddLine(data_source_);
  pane->plot().AddLine(data_source2);

  pane->plot().DeleteAllLines();

  EXPECT_TRUE(pane->plot().lines().empty());
  EXPECT_EQ(pane->plot().primary_line(), nullptr);
}

TEST_F(GraphTest, LineFlags) {
  auto* pane = graph_.AddPane();
  auto* line = pane->plot().AddLine(data_source_);

  // Default flags: stepped, auto_range, dots_shown are true; smooth is false.
  EXPECT_TRUE(line->stepped());
  EXPECT_TRUE(line->auto_range());
  EXPECT_TRUE(line->dots_shown());
  EXPECT_FALSE(line->smooth());

  line->set_stepped(false);
  EXPECT_FALSE(line->stepped());

  line->set_auto_range(false);
  EXPECT_FALSE(line->auto_range());

  line->set_dots_shown(false);
  EXPECT_FALSE(line->dots_shown());

  line->set_smooth(true);
  EXPECT_TRUE(line->smooth());
}

TEST_F(GraphTest, LineColor) {
  auto* pane = graph_.AddPane();
  auto* line = pane->plot().AddLine(data_source_);

  EXPECT_EQ(line->color(), Qt::black);

  line->SetColor(Qt::red);
  EXPECT_EQ(line->color(), Qt::red);
}

TEST_F(GraphTest, LineDataSource) {
  auto* pane = graph_.AddPane();
  auto* line = pane->plot().AddLine(data_source_);

  EXPECT_EQ(line->data_source(), &data_source_);
}

TEST_F(GraphTest, AddCursor) {
  graph_.AddPane();

  const auto& cursor = graph_.horizontal_axis().AddCursor(500.0);

  EXPECT_EQ(cursor.position_, 500.0);
  EXPECT_EQ(graph_.horizontal_axis().cursors().size(), 1u);
}

TEST_F(GraphTest, SelectCursor) {
  graph_.AddPane();

  const auto& cursor = graph_.horizontal_axis().AddCursor(500.0);

  EXPECT_EQ(graph_.selected_cursor(), nullptr);

  graph_.SelectCursor(&cursor);
  EXPECT_EQ(graph_.selected_cursor(), &cursor);

  graph_.SelectCursor(nullptr);
  EXPECT_EQ(graph_.selected_cursor(), nullptr);
}

TEST_F(GraphTest, MoveCursor) {
  graph_.AddPane();

  const auto& cursor = graph_.horizontal_axis().AddCursor(500.0);
  graph_.MoveCursor(cursor, 750.0);

  EXPECT_EQ(cursor.position_, 750.0);
}

TEST_F(GraphTest, DeleteCursor) {
  graph_.AddPane();

  // Add both cursors first, then get reference to avoid vector reallocation
  // invalidating the reference.
  graph_.horizontal_axis().AddCursor(500.0);
  graph_.horizontal_axis().AddCursor(600.0);

  EXPECT_EQ(graph_.horizontal_axis().cursors().size(), 2u);

  graph_.DeleteCursor(graph_.horizontal_axis().cursors().front());

  EXPECT_EQ(graph_.horizontal_axis().cursors().size(), 1u);
  EXPECT_EQ(graph_.horizontal_axis().cursors().front().position_, 600.0);
}

TEST_F(GraphTest, AxisContextMenuEventPropagatesWithoutSelectedCursor) {
  graph_.AddPane();
  auto& axis = graph_.horizontal_axis();

  QContextMenuEvent event{QContextMenuEvent::Mouse, QPoint{10, 10},
                          QPoint{100, 100}};
  QApplication::sendEvent(&axis, &event);

  EXPECT_FALSE(event.isAccepted());
}

TEST_F(GraphTest, AxisContextMenuEventDeletesSelectedCursor) {
  graph_.AddPane();
  auto& axis = graph_.horizontal_axis();
  const auto& cursor = axis.AddCursor(500.0);
  graph_.SelectCursor(&cursor);

  QContextMenuEvent event{QContextMenuEvent::Mouse, QPoint{10, 10},
                          QPoint{100, 100}};
  QApplication::sendEvent(&axis, &event);

  EXPECT_TRUE(event.isAccepted());
  EXPECT_EQ(graph_.selected_cursor(), nullptr);
  EXPECT_TRUE(axis.cursors().empty());
}

TEST_F(GraphTest, AxisContextMenuSuppressionDoesNotLeakPastDeleteGesture) {
  graph_.AddPane();
  auto& axis = graph_.horizontal_axis();
  const auto& cursor = axis.AddCursor(500.0);
  graph_.SelectCursor(&cursor);

  QMouseEvent press{QEvent::MouseButtonPress, QPointF{10, 10},
                    QPointF{100, 100},        Qt::RightButton,
                    Qt::RightButton,          Qt::NoModifier};
  QApplication::sendEvent(&axis, &press);
  EXPECT_TRUE(press.isAccepted());
  EXPECT_TRUE(axis.cursors().empty());

  QContextMenuEvent suppressed_event{QContextMenuEvent::Mouse, QPoint{10, 10},
                                     QPoint{100, 100}};
  QApplication::sendEvent(&axis, &suppressed_event);
  EXPECT_TRUE(suppressed_event.isAccepted());

  QContextMenuEvent next_event{QContextMenuEvent::Mouse, QPoint{10, 10},
                               QPoint{100, 100}};
  QApplication::sendEvent(&axis, &next_event);
  EXPECT_FALSE(next_event.isAccepted());
}

TEST_F(GraphTest, HorizontalAxisRange) {
  graph_.AddPane();

  GraphRange range{100.0, 200.0};
  graph_.horizontal_axis().SetRange(range);

  EXPECT_EQ(graph_.horizontal_axis().range(), range);
}

TEST_F(GraphTest, TimeFitDisabled) {
  auto* pane = graph_.AddPane();
  pane->plot().AddLine(data_source_);

  auto data_range = data_source_.GetHorizontalRange();
  GraphRange view_range{data_range.low(),
                        data_range.low() + data_range.delta() / 10};

  graph_.horizontal_axis().SetTimeFit(false);
  graph_.horizontal_axis().SetRange(view_range);

  // With time fit disabled, the range should remain as set.
  EXPECT_EQ(graph_.horizontal_axis().range(), view_range);
}

namespace {

// Seconds since the epoch of a local date and time, so the expectations hold
// in whatever zone the test runs.
double LocalSeconds(int year, int month, int day, int hour, int minute) {
  return QDateTime{QDate{year, month, day}, QTime{hour, minute}}
             .toMSecsSinceEpoch() /
         1000.0;
}

constexpr double kHour = 60 * 60;

// Points at given x positions, y equal to x. A search that keeps asking for
// ranges fails the test by throwing instead of hanging the suite.
class RangedDataSource : public GraphDataSource {
 public:
  explicit RangedDataSource(std::vector<double> xs) {
    for (double x : xs) {
      points_.emplace_back(x, x);
    }
  }

  // Makes EnumPoints() return every point whatever range it is asked for.
  void IgnoreRange() { ignore_range_ = true; }

  void SetSourceVerticalRange(const GraphRange& range) {
    vertical_range_ = range;
  }

  void NotifyHistoryChanged() { observer_->OnDataSourceHistoryChanged(); }

  size_t CountPoints(const GraphRange& range) {
    return EnumPoints(range.low(), range.high(), false, false)->GetCount();
  }

  std::unique_ptr<PointEnumerator> EnumPoints(
      double from,
      double to,
      bool include_left_bound,
      bool include_right_bound) override {
    if (++enum_count_ > 5000) {
      throw std::runtime_error{"EnumPoints() is called endlessly"};
    }
    std::span<const GraphPoint> points{points_};
    if (!ignore_range_) {
      auto first = std::ranges::lower_bound(points_, from, {}, &GraphPoint::x);
      auto last = std::ranges::upper_bound(points_, to, {}, &GraphPoint::x);
      points = first < last ? std::span<const GraphPoint>{first, last}
                            : std::span<const GraphPoint>{};
    }
    return std::make_unique<TestPointEnumerator>(points);
  }

  GraphRange GetVerticalRange() const override { return vertical_range_; }

 private:
  std::vector<GraphPoint> points_;
  GraphRange vertical_range_;
  bool ignore_range_ = false;
  int enum_count_ = 0;
};

// `count` positions: 0, 1, 2, ...
std::vector<double> Sequence(int count) {
  std::vector<double> xs(count);
  std::iota(xs.begin(), xs.end(), 0.0);
  return xs;
}

// The point limit GraphLine::AdjustHorizontalRange() applies.
constexpr size_t kMaxPoints = 10000;

GraphRange AdjustRange(RangedDataSource& data_source, GraphRange range) {
  GraphLine line;
  line.SetDataSource(&data_source);
  line.AdjustHorizontalRange(range);
  return range;
}

TEST(AdjustHorizontalRangeTest, KeepsTheLatestPointsWithinTheLimit) {
  RangedDataSource data_source{Sequence(20000)};
  const GraphRange range = AdjustRange(data_source, {0, 19999});

  EXPECT_EQ(range.high(), 19999);
  EXPECT_LE(data_source.CountPoints(range), kMaxPoints);
  EXPECT_GE(data_source.CountPoints(range), kMaxPoints * 95 / 100);
}

TEST(AdjustHorizontalRangeTest, KeepsTheRangeOfASourceThatIgnoresIt) {
  RangedDataSource data_source{Sequence(20000)};
  data_source.IgnoreRange();

  EXPECT_EQ(AdjustRange(data_source, {0, 19999}), GraphRange(0, 19999));
}

// 2000 points at x = 1000: no low bound leaves between 9500 and 10000 points.
TEST(AdjustHorizontalRangeTest, StartsAfterPointsWithTheSameX) {
  std::vector<double> xs = Sequence(12000);
  std::fill(xs.begin() + 1000, xs.begin() + 3000, 1000.0);
  RangedDataSource data_source{xs};
  const GraphRange range = AdjustRange(data_source, {0, 11999});

  EXPECT_EQ(range.high(), 11999);
  EXPECT_EQ(data_source.CountPoints(range), 9000u);
}

// No low bound shows any points and stays within the limit, so the range must
// not collapse onto its high bound or onto an empty stretch.
TEST(AdjustHorizontalRangeTest, KeepsTheRangeWhenAllPointsShareOneX) {
  for (double x : {5.0, 10.0}) {
    RangedDataSource data_source{std::vector<double>(20000, x)};
    EXPECT_EQ(AdjustRange(data_source, {0, 10}), GraphRange(0, 10));
  }
}

TEST_F(GraphTest, SetRangeWithALineWithoutADataSource) {
  graph_.AddPane()->plot().AddLine();

  const GraphRange range{100.0, 200.0};
  graph_.horizontal_axis().SetRange(range);

  EXPECT_EQ(graph_.horizontal_axis().range(), range);
}

// The point limit is about time; it used to cut the value axis as well.
TEST(GraphAxisTest, ThePointLimitDoesNotApplyToTheVerticalAxis) {
  RangedDataSource data_source{Sequence(20000)};
  Graph graph;
  GraphPane* pane = graph.AddPane();
  pane->plot().AddLine(data_source);

  const GraphRange range{0, 19999};
  graph.horizontal_axis().SetRange(range);
  pane->vertical_axis().SetRange(range);

  EXPECT_EQ(pane->vertical_axis().range(), range);
  EXPECT_GT(graph.horizontal_axis().range().low(), 0);
}

TEST(GraphLineTest, AnExplicitVerticalRangeOutlivesAHistoryChange) {
  RangedDataSource data_source{Sequence(10)};
  data_source.SetSourceVerticalRange({0, 10});
  Graph graph;
  GraphPane* pane = graph.AddPane();
  GraphLine* line = pane->plot().AddLine(data_source);

  line->SetVerticalRange({-5, 5});
  data_source.NotifyHistoryChanged();

  EXPECT_EQ(line->vertical_range(), GraphRange(-5, 5));
  EXPECT_EQ(pane->vertical_axis().range(), GraphRange(-5, 5));
}

TEST(GraphLineTest, AnExplicitVerticalRangeSetBeforeAddLineReachesTheAxis) {
  RangedDataSource data_source{Sequence(10)};
  data_source.SetSourceVerticalRange({0, 10});
  Graph graph;
  GraphPane* pane = graph.AddPane();

  auto* line = new GraphLine;
  line->SetVerticalRange({-5, 5});
  pane->plot().AddLine(*line);
  line->SetDataSource(&data_source);

  EXPECT_EQ(pane->vertical_axis().range(), GraphRange(-5, 5));
}

TEST(GraphLineTest, WithoutAnExplicitRangeTheSourceRangeIsUsed) {
  RangedDataSource data_source{Sequence(10)};
  data_source.SetSourceVerticalRange({0, 10});
  Graph graph;
  GraphLine* line = graph.AddPane()->plot().AddLine(data_source);

  line->set_auto_range(false);
  data_source.NotifyHistoryChanged();
  EXPECT_EQ(line->vertical_range(), GraphRange(0, 10));

  data_source.SetSourceVerticalRange({0, 20});
  data_source.NotifyHistoryChanged();
  EXPECT_EQ(line->vertical_range(), GraphRange(0, 20));
}

TEST(GraphLineTest, AutoRangeReplacesAnExplicitVerticalRange) {
  RangedDataSource data_source{Sequence(10)};
  data_source.SetSourceVerticalRange({0, 10});
  Graph graph;
  GraphLine* line = graph.AddPane()->plot().AddLine(data_source);

  line->SetVerticalRange({-5, 5});
  line->set_auto_range(true);
  data_source.NotifyHistoryChanged();
  EXPECT_NE(line->vertical_range(), GraphRange(-5, 5));

  line->set_auto_range(false);
  data_source.NotifyHistoryChanged();
  EXPECT_EQ(line->vertical_range(), GraphRange(0, 10));
}

TEST_F(GraphTest, DeleteAllPanesClearsTheSelectedPane) {
  graph_.AddPane();
  graph_.SelectPane(graph_.AddPane());

  graph_.DeleteAllPanes();

  EXPECT_EQ(graph_.selected_pane(), nullptr);
}

TEST(GraphDestructionTest, DoesNotCallTheController) {
  TestGraphController controller;
  {
    Graph graph;
    graph.set_controller(&controller);
    graph.SelectPane(graph.AddPane());
    controller.selection_count = 0;
  }
  EXPECT_EQ(controller.selection_count, 0);
}

// Whether `cursor` is one of the cursors `axis` holds now.
bool HoldsCursor(const GraphAxis& axis, const GraphCursor* cursor) {
  return std::ranges::any_of(
      axis.cursors(), [&](const GraphCursor& c) { return &c == cursor; });
}

TEST_F(GraphTest, AddingCursorsKeepsTheSelectedOne) {
  GraphAxis& axis = graph_.horizontal_axis();
  graph_.SelectCursor(&axis.AddCursor(1.0));

  for (int i = 0; i < 100; ++i) {
    axis.AddCursor(100.0 + i);
  }

  ASSERT_TRUE(HoldsCursor(axis, graph_.selected_cursor()));
  EXPECT_EQ(graph_.selected_cursor()->position_, 1.0);
}

TEST_F(GraphTest, DeletingAnEarlierCursorKeepsTheSelectedOne) {
  GraphAxis& axis = graph_.horizontal_axis();
  axis.AddCursor(1.0);
  axis.AddCursor(2.0);
  axis.AddCursor(3.0);
  graph_.SelectCursor(&*std::next(axis.cursors().begin()));

  graph_.DeleteCursor(axis.cursors().front());

  ASSERT_TRUE(HoldsCursor(axis, graph_.selected_cursor()));
  EXPECT_EQ(graph_.selected_cursor()->position_, 2.0);
}

TEST_F(GraphTest, DeletingTheSelectedCursorThroughItsAxisDeselectsIt) {
  GraphAxis& axis = graph_.horizontal_axis();
  graph_.SelectCursor(&axis.AddCursor(1.0));

  axis.DeleteCursor(axis.cursors().front());

  EXPECT_EQ(graph_.selected_cursor(), nullptr);
}

TEST_F(GraphTest, DeletingAPaneDeselectsItsCursor) {
  GraphPane* pane = graph_.AddPane();
  graph_.SelectCursor(&pane->vertical_axis().AddCursor(1.0));
  graph_.DeletePane(*pane);
  EXPECT_EQ(graph_.selected_cursor(), nullptr);

  pane = graph_.AddPane();
  graph_.SelectCursor(&pane->vertical_axis().AddCursor(1.0));
  graph_.DeleteAllPanes();
  EXPECT_EQ(graph_.selected_cursor(), nullptr);
}

// A 0.1-wide frequency range drew its grid at 0.009, not 0.01: log10 of a
// step a hair under 0.01 floored to -3.
TEST(ValueTickStepTest, ADecimalRangeGetsADecimalStep) {
  // 49.95-50.05 over 400 px, ticks at least 30 px apart.
  EXPECT_NEAR(EstimateValueTickStep(/*area_sy=*/400, 50.05 - 49.95,
                                    /*min=*/30),
              0.01, 1e-12);
  EXPECT_NEAR(EstimateValueTickStep(/*area_sy=*/400, 20.0, /*min=*/30), 2.0,
              1e-12);
}

TEST(TimeAxisLabelTest, AnHourTickReadsAsAClockTime) {
  EXPECT_EQ(GetTimeAxisLabel(LocalSeconds(2026, 4, 15, 17, 0), 2 * kHour),
            "17:00");
}

TEST(TimeAxisLabelTest, TheTickThatStartsADayReadsAsTheDate) {
  EXPECT_EQ(GetTimeAxisLabel(LocalSeconds(2026, 4, 16, 0, 0), 2 * kHour),
            "16.04");
}

TEST(TimeAxisLabelTest, ACursorCarriesTheDateAndTheTime) {
  EXPECT_EQ(GetTimeCursorLabel(LocalSeconds(2026, 4, 16, 7, 2), 2 * kHour),
            "16.04 07:02");
}

TEST(TimeAxisLabelTest, HourTicksAlignToLocalHours) {
  const double tick = 2 * kHour;
  const double aligned = AlignTimeTick(LocalSeconds(2026, 4, 15, 17, 40), tick);
  EXPECT_EQ(aligned, LocalSeconds(2026, 4, 15, 16, 0));
  EXPECT_EQ(AlignTimeTick(LocalSeconds(2026, 4, 16, 1, 0), tick),
            LocalSeconds(2026, 4, 16, 0, 0));
}

TEST(ValueTickStepTest, StepsAreOneTwoOrFiveTimesAPowerOfTen) {
  // Each was once the range divided by ten: 7, 9 and 0.3.
  EXPECT_DOUBLE_EQ(EstimateValueTickStep(450, 70, 30), 5);
  EXPECT_DOUBLE_EQ(EstimateValueTickStep(450, 90, 30), 10);
  EXPECT_DOUBLE_EQ(EstimateValueTickStep(450, 3, 30), 0.2);
}

TEST(ValueTickStepTest, ARangeWithoutAStepGetsOne) {
  EXPECT_EQ(EstimateValueTickStep(450, 0, 30), 1);
  EXPECT_EQ(EstimateValueTickStep(0, 10, 30), 1);
}

// Records the values the axes ask labels for, which are their ticks.
class TickRecorder : public Graph {
 public:
  TickRecorder() { resize(900, 500); }

  QString GetXAxisLabel(double value) const override {
    ticks_.push_back(value);
    return Graph::GetXAxisLabel(value);
  }

  // The ticks of the horizontal axis when it shows `range`.
  std::vector<double> GetTicks(const GraphRange& range) {
    horizontal_axis().SetRange(range);
    ticks_.clear();
    grab();
    return ticks_;
  }

  // The labels of those ticks.
  std::vector<QString> GetLabels(const GraphRange& range) {
    std::vector<QString> labels;
    for (const double tick : GetTicks(range)) {
      labels.push_back(Graph::GetXAxisLabel(tick));
    }
    return labels;
  }

 private:
  mutable std::vector<double> ticks_;
};

// The smallest distance in pixels between two of `ticks`.
double GetMinDistance(const GraphAxis& axis, std::span<const double> ticks) {
  double distance = axis.width();
  for (size_t i = 1; i < ticks.size(); ++i) {
    distance = std::min(distance, axis.ConvertValueToScreenF(ticks[i]) -
                                      axis.ConvertValueToScreenF(ticks[i - 1]));
  }
  return distance;
}

TEST(TickTest, LongPeriodsHaveMonthsAndYears) {
  TickRecorder graph;
  const double begin = LocalSeconds(2026, 1, 1, 0, 0);

  const std::vector<double> months = graph.GetTicks(
      {begin, LocalSeconds(2026, 12, 31, 0, 0), GraphRange::TIME});
  EXPECT_THAT(months, IsSupersetOf({LocalSeconds(2026, 2, 1, 0, 0),
                                    LocalSeconds(2026, 3, 1, 0, 0),
                                    LocalSeconds(2026, 12, 1, 0, 0)}));
  EXPECT_LE(months.size(), 14u);

  EXPECT_THAT(
      graph.GetLabels(
          {begin, LocalSeconds(2035, 12, 31, 0, 0), GraphRange::TIME}),
      IsSupersetOf({QString{"2027"}, QString{"2028"}, QString{"2035"}}));
}

TEST(TickTest, WeeksStartOnMonday) {
  TickRecorder graph;
  const std::vector<double> ticks =
      graph.GetTicks({LocalSeconds(2026, 1, 1, 0, 0),
                      LocalSeconds(2026, 3, 1, 0, 0), GraphRange::TIME});
  // Monday.
  EXPECT_THAT(ticks, Contains(LocalSeconds(2026, 1, 5, 0, 0)));
  EXPECT_THAT(ticks, Contains(LocalSeconds(2026, 1, 12, 0, 0)));
  EXPECT_THAT(ticks, Not(Contains(LocalSeconds(2026, 1, 6, 0, 0))));
}

TEST(TickTest, TimeLabelsDoNotOverlap) {
  TickRecorder graph;
  const double begin = LocalSeconds(2026, 1, 10, 9, 0);
  const QFontMetrics metrics = graph.horizontal_axis().fontMetrics();
  // From a tenth of a second to a thousand years.
  for (double length = 0.1; length < 3e10; length *= 1.3) {
    const GraphRange range{begin, begin + length, GraphRange::TIME};
    const std::vector<double> ticks = graph.GetTicks(range);
    int width = 0;
    for (const QString& label : graph.GetLabels(range)) {
      width = std::max(width, metrics.horizontalAdvance(label));
    }
    EXPECT_GT(ticks.size(), 2u) << length;
    EXPECT_GE(GetMinDistance(graph.horizontal_axis(), ticks), width) << length;
  }
}

TEST(TickTest, ALinearHorizontalAxisHasDecimalSteps) {
  TickRecorder graph;
  graph.GetTicks({0, 1e6});
  EXPECT_DOUBLE_EQ(graph.horizontal_axis().tick_step(), 1e5);
  graph.GetTicks({0, 100});
  EXPECT_DOUBLE_EQ(graph.horizontal_axis().tick_step(), 10);
}

TEST(TickTest, FractionsOfASecondAreRoundValues) {
  TickRecorder graph;
  const std::vector<QString> labels =
      graph.GetLabels({1.7e9, 1.7e9 + 1, GraphRange::TIME});
  ASSERT_GT(labels.size(), 5u);
  for (const QString& label : labels) {
    EXPECT_TRUE(label.endsWith("00")) << label.toStdString();
  }
}

TEST(TickTest, TheFirstTickIsAtOrBeforeTheEdge) {
  TickRecorder graph;
  for (const GraphRange& range :
       {GraphRange{-95, 5}, GraphRange{5, 105},
        GraphRange{-1e9 - 7, -1e9, GraphRange::TIME}}) {
    // First: it sets the range that the next line asks about.
    const std::vector<double> ticks = graph.GetTicks(range);
    EXPECT_LE(ticks.front(), graph.horizontal_axis().ConvertScreenToValue(0));
  }
}

// The step was less than the distance between two neighbouring doubles, so the
// painter never got to the next tick.
TEST(TickTest, LargeValuesAreDrawn) {
  RangedDataSource data_source{{0, 1, 2}};
  Graph graph;
  graph.resize(900, 500);
  GraphPane* pane = graph.AddPane();
  graph.horizontal_axis().SetRange({1e16, 1e16 + 4});
  pane->plot().AddLine(data_source)->SetVerticalRange({1e16, 1e16 + 4});
  EXPECT_FALSE(graph.grab().isNull());

  graph.horizontal_axis().SetRange({1e16, 1e16 + 4, GraphRange::TIME});
  EXPECT_FALSE(graph.grab().isNull());
}

#if !defined(Q_OS_WIN)
// Makes `zone` the local time zone while it exists.
class ScopedTimeZone {
 public:
  explicit ScopedTimeZone(const char* zone)
      : old_{qgetenv("TZ")}, was_set_{qEnvironmentVariableIsSet("TZ")} {
    qputenv("TZ", zone);
    tzset();
  }

  ~ScopedTimeZone() {
    if (was_set_) {
      qputenv("TZ", old_);
    } else {
      qunsetenv("TZ");
    }
    tzset();
  }

 private:
  const QByteArray old_;
  const bool was_set_;
};

TEST(TickTest, HourTicksStayOnEvenHoursWhenTheClockChanges) {
  const ScopedTimeZone zone{"Europe/Berlin"};
  TickRecorder graph;
  // Forward on 29 March, back on 25 October.
  for (const QDate day : {QDate{2026, 3, 28}, QDate{2026, 10, 24}}) {
    const double begin =
        LocalSeconds(day.year(), day.month(), day.day(), 12, 0);
    const std::vector<double> ticks =
        graph.GetTicks({begin, begin + 24 * kHour, GraphRange::TIME});
    EXPECT_GT(ticks.size(), 8u);
    EXPECT_DOUBLE_EQ(graph.horizontal_axis().tick_step(), 2 * kHour);
    for (const double tick : ticks) {
      const QTime time =
          QDateTime::fromSecsSinceEpoch(static_cast<qint64>(tick)).time();
      EXPECT_EQ(time.hour() % 2, 0) << time.toString().toStdString();
      EXPECT_EQ(time.minute(), 0) << time.toString().toStdString();
    }
  }
}

// The local times of the ticks when the axis starts soon after the change, so
// that the first tick is before it.
TEST(TickTest, NoTickIsLostAfterTheClockChanges) {
  const auto get_times = [](const char* zone_name, const QDateTime& utc_begin,
                            double hours, double step) {
    const ScopedTimeZone zone{zone_name};
    TickRecorder graph;
    const double begin = static_cast<double>(utc_begin.toSecsSinceEpoch());
    std::vector<std::string> times;
    for (const double tick :
         graph.GetTicks({begin, begin + hours * kHour, GraphRange::TIME})) {
      times.push_back(GetTimeCursorLabel(tick, kHour).toStdString());
    }
    EXPECT_DOUBLE_EQ(graph.horizontal_axis().tick_step(), step * kHour);
    times.resize(std::min<size_t>(times.size(), 5));
    return times;
  };
  const auto utc = [](const char* time) {
    return QDateTime::fromString(QString::fromLatin1(time), Qt::ISODate);
  };

  EXPECT_THAT(get_times("Europe/Berlin", utc("2026-03-29T02:30:00Z"), 72, 6),
              ElementsAre("29.03 00:00", "29.03 06:00", "29.03 12:00",
                          "29.03 18:00", "30.03 00:00"));
  EXPECT_THAT(get_times("Europe/Berlin", utc("2026-10-25T03:30:00Z"), 72, 6),
              ElementsAre("25.10 00:00", "25.10 06:00", "25.10 12:00",
                          "25.10 18:00", "26.10 00:00"));
  // Half an hour forward, from 02:00 to 02:30.
  EXPECT_THAT(
      get_times("Australia/Lord_Howe", utc("2026-10-03T14:00:00Z"), 11, 1),
      ElementsAre("04.10 00:00", "04.10 01:00", "04.10 03:00", "04.10 04:00",
                  "04.10 05:00"));
  // A quarter of an hour forward at midnight.
  EXPECT_THAT(get_times("Asia/Kathmandu", utc("1985-12-31T17:30:00Z"), 6, 0.5),
              ElementsAre("31.12 22:30", "31.12 23:00", "31.12 23:30",
                          "01.01 00:30", "01.01 01:00"));
  // Samoa had no 30 December 2011.
  EXPECT_THAT(get_times("Pacific/Apia", utc("2011-12-28T10:00:00Z"), 240, 24),
              ElementsAre("27.12 00:00", "28.12 00:00", "29.12 00:00",
                          "31.12 00:00", "01.01 00:00"));
}

TEST(TickTest, DayTicksStayOnMidnightWhenTheClockChanges) {
  const ScopedTimeZone zone{"Europe/Berlin"};
  TickRecorder graph;
  const std::vector<double> ticks =
      graph.GetTicks({LocalSeconds(2026, 3, 25, 0, 0),
                      LocalSeconds(2026, 4, 3, 0, 0), GraphRange::TIME});
  EXPECT_THAT(ticks, IsSupersetOf({LocalSeconds(2026, 3, 29, 0, 0),
                                   LocalSeconds(2026, 3, 30, 0, 0),
                                   LocalSeconds(2026, 4, 2, 0, 0)}));
}
#endif

// A history of `ys` a second apart, from x = 0.
class SeriesDataSource : public GraphDataSource {
 public:
  explicit SeriesDataSource(std::vector<double> ys) {
    for (const double y : ys) {
      Append(y);
    }
  }

  void Append(double y) {
    GraphPoint point{static_cast<double>(points_.size()), y};
    point.good = true;
    points_.push_back(point);
    if (observer_) {
      observer_->OnDataSourceCurrentValueChanged();
      observer_->OnDataSourceHistoryChanged();
    }
  }

  double GetCurrentValue() const override {
    return points_.empty() ? kGraphUnknownValue : points_.back().y;
  }

  std::unique_ptr<PointEnumerator> EnumPoints(
      double from,
      double to,
      bool include_left_bound,
      bool include_right_bound) override {
    const auto first =
        std::ranges::lower_bound(points_, from, {}, &GraphPoint::x);
    const auto last =
        std::ranges::upper_bound(first, points_.end(), to, {}, &GraphPoint::x);
    return std::make_unique<TestPointEnumerator>(
        std::span<const GraphPoint>{first, last});
  }

  GraphRange GetHorizontalRange() const override {
    return points_.empty() ? GraphRange{}
                           : GraphRange{points_.front().x, points_.back().x};
  }

 private:
  std::vector<GraphPoint> points_;
};

constexpr double kNan = std::numeric_limits<double>::quiet_NaN();
constexpr double kInfinity = std::numeric_limits<double>::infinity();

// Sends `widget` a mouse event at `position`.
void SendMouse(QWidget& widget,
               QEvent::Type type,
               const QPointF& position,
               Qt::MouseButton button,
               Qt::MouseButtons buttons) {
  QMouseEvent event{type,   position, widget.mapToGlobal(position),
                    button, buttons,  Qt::NoModifier};
  QApplication::sendEvent(&widget, &event);
}

void Click(QWidget& widget, const QPointF& position) {
  SendMouse(widget, QEvent::MouseButtonPress, position, Qt::LeftButton,
            Qt::LeftButton);
  SendMouse(widget, QEvent::MouseButtonRelease, position, Qt::LeftButton,
            Qt::NoButton);
}

// Presses the left button at the first of `positions`, moves the mouse over
// the others and releases the button at the last one.
void Drag(QWidget& widget, std::span<const QPointF> positions) {
  SendMouse(widget, QEvent::MouseButtonPress, positions.front(), Qt::LeftButton,
            Qt::LeftButton);
  for (const QPointF& position : positions.subspan(1)) {
    SendMouse(widget, QEvent::MouseMove, position, Qt::NoButton,
              Qt::LeftButton);
  }
  SendMouse(widget, QEvent::MouseButtonRelease, positions.back(),
            Qt::LeftButton, Qt::NoButton);
}

// A shown graph with one pane, so that its widgets have their sizes.
class GraphMouseTest : public Test {
 protected:
  GraphMouseTest() {
    graph_.resize(900, 500);
    graph_.show();
    QCoreApplication::processEvents();
    axis_.SetRange({0, 100});
  }

  Graph graph_;
  GraphPane* const pane_ = graph_.AddPane();
  GraphAxis& axis_ = graph_.horizontal_axis();
};

TEST_F(GraphMouseTest, DraggingThePlotMovesTheRange) {
  QWidget& plot = pane_->plot();
  const QPointF positions[] = {{400, 100}, {300, 100}, {200, 100}};
  Drag(plot, positions);
  EXPECT_NEAR(axis_.range().low(), 100 * 200.0 / plot.width(), 1e-9);
  EXPECT_NEAR(axis_.range().delta(), 100, 1e-9);
}

TEST_F(GraphMouseTest, DraggingThePlotStopsAtTheNewestData) {
  SeriesDataSource data_source{std::vector<double>(111)};
  pane_->plot().AddLine(data_source);
  axis_.SetRange({0, 100});
  const QPointF forward[] = {{800, 100}, {400, 100}, {100, 100}};
  Drag(pane_->plot(), forward);
  EXPECT_NEAR(axis_.range().high(), 110, 1e-9);

  // A range that is already past the data goes back without a jump.
  axis_.SetRange({100, 200});
  const QPointF back[] = {{400, 100}, {401, 100}};
  Drag(pane_->plot(), back);
  EXPECT_NEAR(axis_.range().high(), 200, 1);
  pane_->plot().DeleteAllLines();
}

TEST_F(GraphMouseTest, DraggingTheTimeAxisStretchesTheRange) {
  const QPointF positions[] = {{400, 5}, {500, 5}};
  Drag(axis_, positions);
  EXPECT_LT(axis_.range().low(), -5);
  EXPECT_EQ(axis_.range().high(), 100);
}

// The low bound came out above the high one.
TEST_F(GraphMouseTest, DraggingTheTimeAxisFarKeepsARange) {
  const QPointF positions[] = {{800, 5}, {-5000, 5}};
  for (int i = 0; i < 100; ++i) {
    Drag(axis_, positions);
    ASSERT_LT(axis_.range().low(), axis_.range().high());
    ASSERT_FALSE(axis_.range().empty());
  }
  EXPECT_EQ(axis_.range().high(), 100);

  // The way back is open.
  const double delta = axis_.range().delta();
  const QPointF back[] = {{100, 5}, {800, 5}};
  Drag(axis_, back);
  EXPECT_GT(axis_.range().delta(), delta);
}

TEST_F(GraphMouseTest, PointsWithoutAValueDoNotAffectTheScale) {
  SeriesDataSource data_source{{kNan, 3, kInfinity, 7, -kInfinity, kNan}};
  pane_->plot().AddLine(data_source);
  EXPECT_EQ(pane_->vertical_axis().range(), GraphRange(3, 7));
  EXPECT_FALSE(graph_.grab().isNull());

  GraphPoint nearest;
  EXPECT_TRUE(pane_->plot().primary_line()->GetNearestPoint(
      QPoint{0, 0}, nearest, /*max_distance=*/10000));
  EXPECT_TRUE(std::isfinite(nearest.y));
  pane_->plot().DeleteAllLines();
}

TEST_F(GraphMouseTest, AClickOnAnAxisAddsACursor) {
  for (GraphAxis* axis : {&axis_, &pane_->vertical_axis()}) {
    axis->SetRange({0, 100});
    Click(*axis, {10, 10});
    ASSERT_EQ(axis->cursors().size(), 1u);
    EXPECT_EQ(graph_.selected_cursor(), &axis->cursors().front());
    graph_.SelectCursor(nullptr);
  }
}

TEST_F(GraphMouseTest, ASecondClickLetsTheCursorGo) {
  Click(axis_, {300, 10});
  Click(axis_, {300, 10});
  EXPECT_EQ(axis_.cursors().size(), 1u);
  EXPECT_EQ(graph_.selected_cursor(), nullptr);

  Click(axis_, {600, 10});
  EXPECT_EQ(axis_.cursors().size(), 2u);
}

TEST_F(GraphMouseTest, AClickOnACursorLabelSelectsIt) {
  const GraphCursor& cursor = axis_.AddCursor(axis_.ConvertScreenToValue(300));
  Click(axis_, {305, 10});
  EXPECT_EQ(graph_.selected_cursor(), &cursor);
  EXPECT_EQ(axis_.cursors().size(), 1u);
}

TEST_F(GraphMouseTest, TheSelectedCursorFollowsTheMouse) {
  Click(axis_, {300, 10});
  SendMouse(axis_, QEvent::MouseMove, {500, 10}, Qt::NoButton, Qt::NoButton);
  EXPECT_EQ(axis_.cursors().front().position_, axis_.ConvertScreenToValue(500));
}

// A drag that began by letting a cursor go was measured from the place of an
// earlier one.
TEST_F(GraphMouseTest, ADragAfterACursorIsLetGoStartsWhereItWasPressed) {
  Click(axis_, {300, 10});
  const QPointF positions[] = {{700, 10}, {701, 10}};
  Drag(axis_, positions);
  EXPECT_NEAR(axis_.range().low(), 0, 0.2);
  EXPECT_EQ(axis_.cursors().size(), 1u);
}

TEST_F(GraphMouseTest, APressIsReportedToTheControllerOnce) {
  TestGraphController controller;
  graph_.set_controller(&controller);
  for (const quint64 timestamp : {1000, 2000, 3000}) {
    QMouseEvent press{QEvent::MouseButtonPress,
                      QPointF{100, 100},
                      pane_->plot().mapToGlobal(QPointF{100, 100}),
                      Qt::LeftButton,
                      Qt::LeftButton,
                      Qt::NoModifier};
    press.setTimestamp(timestamp);
    QApplication::sendEvent(&pane_->plot(), &press);
  }
  EXPECT_EQ(controller.activation_count, 3);
  EXPECT_EQ(controller.selection_count, 1);
  graph_.set_controller(nullptr);
}

// The scroll bar has ten steps for the visible range.
TEST_F(GraphMouseTest, TheScrollBarFollowsTheVisibleRange) {
  graph_.SetHorizontalScrollBarVisible(true);
  const auto* scroll_bar = graph_.findChild<QScrollBar*>();
  ASSERT_THAT(scroll_bar, NotNull());
  SeriesDataSource data_source{std::vector<double>(1001)};
  pane_->plot().AddLine(data_source);

  // Set after the data, which once left nothing to scroll.
  axis_.SetRange({900, 1000});
  EXPECT_EQ(scroll_bar->maximum(), 90);
  EXPECT_EQ(scroll_bar->value(), 90);

  axis_.SetRange({0, 10});
  EXPECT_EQ(scroll_bar->maximum(), 990);
  EXPECT_EQ(scroll_bar->value(), 0);

  axis_.SetRange({0, 1000});
  EXPECT_EQ(scroll_bar->maximum(), 0);

  axis_.SetRange({0, 1e-9});
  EXPECT_GT(scroll_bar->maximum(), 1000000);
  pane_->plot().DeleteAllLines();
}

TEST_F(GraphMouseTest, TheScrollBarMovesTheRange) {
  auto* scroll_bar = graph_.findChild<QScrollBar*>();
  SeriesDataSource data_source{std::vector<double>(1001)};
  pane_->plot().AddLine(data_source);
  axis_.SetRange({0, 100});

  scroll_bar->setValue(45);
  EXPECT_NEAR(axis_.range().low(), 450, 1e-9);
  EXPECT_NEAR(axis_.range().delta(), 100, 1e-9);

  scroll_bar->setValue(scroll_bar->maximum());
  EXPECT_NEAR(axis_.range().high(), 1000, 1e-9);
  EXPECT_EQ(scroll_bar->value(), scroll_bar->maximum());
  pane_->plot().DeleteAllLines();
}

constexpr int kAxisWidth = Graph::kVerticalAxisWidth;

// The widest label of `data_source` among `values`, in pixels.
int GetWidestLabel(const GraphAxis& axis,
                   const GraphDataSource& data_source,
                   std::initializer_list<double> values) {
  int width = 0;
  for (const double value : values) {
    width = std::max(width, axis.fontMetrics().horizontalAdvance(
                                data_source.GetYAxisLabel(value)));
  }
  return width;
}

TEST_F(GraphMouseTest, TheVerticalAxesAreWideEnoughForLongLabels) {
  GraphPane* other_pane = graph_.AddPane();
  const GraphAxis& axis = pane_->vertical_axis();
  ASSERT_EQ(axis.width(), kAxisWidth);

  // The default label has six digits at most, and an exponent.
  SeriesDataSource data_source{{-1.23456e-10, -1.23457e-10}};
  pane_->plot().AddLine(data_source);
  const int label_width =
      GetWidestLabel(axis, data_source, {-1.23456e-10, -1.23457e-10});
  ASSERT_GT(label_width, kAxisWidth);
  EXPECT_GT(axis.width(), label_width);

  // The plots stay one under the other, with the time axis below them.
  EXPECT_EQ(other_pane->vertical_axis().width(), axis.width());
  EXPECT_EQ(pane_->plot().width(), axis_.width());
  EXPECT_EQ(other_pane->plot().width(), axis_.width());

  graph_.DeletePane(*pane_);
  EXPECT_EQ(other_pane->vertical_axis().width(), kAxisWidth);
  EXPECT_EQ(other_pane->plot().width(), axis_.width());
}

TEST_F(GraphMouseTest, TheVerticalAxisIsWideEnoughForACursor) {
  SeriesDataSource data_source{{0, 1}};
  pane_->plot().AddLine(data_source);
  GraphAxis& axis = pane_->vertical_axis();
  const GraphCursor& cursor = axis.AddCursor(0.5);
  ASSERT_EQ(axis.width(), kAxisWidth);
  graph_.MoveCursor(cursor, 1.23456e-10);
  EXPECT_GT(axis.width(), GetWidestLabel(axis, data_source, {1.23456e-10}));
  pane_->plot().DeleteAllLines();
}

// The background of a cursor's label ends where the text does, or later.
TEST_F(GraphMouseTest, ATimeCursorLabelIsNotCutOff) {
  // Whatever the font is, the text is wider.
  graph_.vertical_cursor_label_width_ = 10;
  const double time = LocalSeconds(2026, 12, 20, 20, 48);
  axis_.SetRange({time, time + 300, GraphRange::TIME});
  const int text_width = axis_.fontMetrics().horizontalAdvance(
      GetTimeCursorLabel(time, axis_.tick_step()));
  ASSERT_GT(text_width, graph_.vertical_cursor_label_width_);

  // In the middle, and at the edge, where the label moves into sight.
  for (const double position : {time + 150, time}) {
    const GraphCursor& cursor = axis_.AddCursor(position);
    const QImage image = axis_.grab().toImage();
    int colored = 0;
    for (int x = 0; x < image.width(); ++x) {
      colored +=
          image.pixelColor(x, image.height() - 1) == graph_.cursor_color();
    }
    EXPECT_GE(colored, text_width * image.devicePixelRatio());
    graph_.DeleteCursor(cursor);
  }
}

TEST_F(GraphMouseTest, TheScaleFitsTheLinesThatAreLeft) {
  SeriesDataSource low{{0, 1, 2}};
  SeriesDataSource high{{1000, 1001, 1002}};
  pane_->plot().AddLine(low);
  GraphLine* line = pane_->plot().AddLine(high);
  const GraphAxis& axis = pane_->vertical_axis();
  ASSERT_EQ(axis.range(), GraphRange(0, 1002));
  pane_->plot().DeleteLine(*line);
  EXPECT_EQ(axis.range(), GraphRange(0, 2));
  pane_->plot().DeleteAllLines();
}

TEST_F(GraphMouseTest, ARangeOfTheHostOutlivesALine) {
  SeriesDataSource data_source{{0, 1, 2}};
  SeriesDataSource other{{5, 6, 7}};
  pane_->plot().AddLine(data_source);
  GraphLine* line = pane_->plot().AddLine(other);
  pane_->vertical_axis().SetRange({-50, 50});
  pane_->plot().DeleteLine(*line);
  EXPECT_EQ(pane_->vertical_axis().range(), GraphRange(-50, 50));
  pane_->plot().DeleteAllLines();
}

TEST_F(GraphMouseTest, ALineWithoutDataDoesNotHoldALogicalScale) {
  SeriesDataSource data_source{{0, 1, 1}};
  SeriesDataSource no_data{{}};
  GraphLine* line = pane_->plot().AddLine(data_source);
  line->SetVerticalRange(GraphRange::Logical());
  ASSERT_EQ(pane_->vertical_axis().range().kind(), GraphRange::LOGICAL);
  pane_->plot().AddLine(no_data);
  EXPECT_EQ(pane_->vertical_axis().range().kind(), GraphRange::LOGICAL);
  pane_->plot().DeleteLine(*line);
  EXPECT_NE(pane_->vertical_axis().range().kind(), GraphRange::LOGICAL);
  pane_->plot().DeleteAllLines();
}

TEST_F(GraphMouseTest, AutoRangeTakesEffectAtOnce) {
  SeriesDataSource data_source{{0, 1, 2}};
  GraphLine* line = pane_->plot().AddLine(data_source);
  line->SetVerticalRange({0, 100});
  ASSERT_EQ(pane_->vertical_axis().range(), GraphRange(0, 100));
  line->set_auto_range(true);
  EXPECT_EQ(pane_->vertical_axis().range(), GraphRange(0, 2));
  pane_->plot().DeleteAllLines();
}

TEST_F(GraphMouseTest, ThePointUnderTheMouseIsDescribed) {
  SeriesDataSource data_source{{10, 20, 30, 40, 50}};
  GraphPlot& plot = pane_->plot();
  plot.AddLine(data_source);
  axis_.SetRange({0, 4});

  const auto get_tooltip = [&](const QPoint& point) {
    SendMouse(plot, QEvent::MouseMove, point, Qt::NoButton, Qt::NoButton);
    QHelpEvent event{QEvent::ToolTip, point, plot.mapToGlobal(point)};
    QCoreApplication::sendEvent(&plot, &event);
    return QToolTip::isVisible() ? QToolTip::text() : QString{};
  };
  const QPoint point{axis_.ConvertValueToScreen(2),
                     pane_->vertical_axis().ConvertValueToScreen(30)};
  EXPECT_THAT(get_tooltip(point).toStdString(), HasSubstr("30"));
  QToolTip::hideText();
  plot.DeleteAllLines();
}

TEST_F(GraphMouseTest, AConstantValueIsInTheMiddleOfAScale) {
  for (const double value : {50.0, -3.0, 0.0, 1e-20}) {
    SeriesDataSource data_source{{value, value, value}};
    pane_->plot().AddLine(data_source);
    const GraphAxis& axis = pane_->vertical_axis();
    EXPECT_FALSE(axis.range().empty()) << value;
    EXPECT_NEAR(axis.ConvertValueToScreen(value), axis.height() / 2, 2)
        << value;
    pane_->plot().DeleteAllLines();
  }
}

TEST_F(GraphMouseTest, AHistoryWithoutValuesHasNoScale) {
  SeriesDataSource data_source{{kNan, kNan}};
  pane_->plot().AddLine(data_source);
  EXPECT_TRUE(pane_->vertical_axis().range().empty());
  EXPECT_FALSE(graph_.grab().isNull());
  pane_->plot().DeleteAllLines();
}

}  // namespace

}  // namespace views
