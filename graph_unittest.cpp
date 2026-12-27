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
#include <QMouseEvent>
#include <QSplitter>
#include <algorithm>
#include <iterator>
#include <memory>
#include <numeric>
#include <span>
#include <stdexcept>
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

}  // namespace

}  // namespace views
