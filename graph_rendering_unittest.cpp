// ccache:disable -- __FILE__ below must stay an absolute path.
#include "graph_qt/graph.h"

#include "graph_qt/graph_axis.h"
#include "graph_qt/graph_line.h"
#include "graph_qt/graph_pane.h"
#include "graph_qt/graph_plot.h"
#include "graph_qt/graph_time_helper.h"
#include "scada_qt_golden_image.h"
#include "test/test_data_source.h"

#include <gtest/gtest.h>

#include <QApplication>
#include <QCoreApplication>
#include <QDateTime>
#include <QDeadlineTimer>
#include <QDir>
#include <QFileInfo>
#include <QFont>
#include <QGuiApplication>
#include <QImage>
#include <QPainter>
#include <QStyle>
#include <algorithm>
#include <chrono>
#include <limits>
#include <utility>
#include <vector>

namespace views {
namespace {

// Test data source with time-based x values and linear y values.
class TimeTestDataSource : public GraphDataSource {
 public:
  // Creates a data source with time-based data: y = slope * index + offset.
  TimeTestDataSource(QDateTime base_time,
                     std::chrono::seconds time_step,
                     int count,
                     double slope,
                     double y_offset = 0.0) {
    double time_value = ValueFromTime(base_time);
    double step_seconds = ValueFromDuration(time_step);
    for (int i = 0; i < count; ++i) {
      points_.emplace_back(time_value + i * step_seconds, slope * i + y_offset);
    }
  }

  double GetCurrentValue() const override { return points_.back().y; }

  std::unique_ptr<PointEnumerator> EnumPoints(
      double from,
      double to,
      bool include_left_bound,
      bool include_right_bound) override {
    return std::make_unique<TestPointEnumerator>(points_);
  }

  GraphRange GetHorizontalRange() const override {
    GraphRange range{points_.front().x, points_.back().x};
    range.set_time();
    return range;
  }

 private:
  std::vector<GraphPoint> points_;
};

// Counts paint events delivered to the widget it is installed on.
class PaintCounter : public QObject {
 public:
  int count = 0;

 protected:
  bool eventFilter(QObject* object, QEvent* event) override {
    if (event->type() == QEvent::Paint)
      ++count;
    return QObject::eventFilter(object, event);
  }
};

// Pumps the event loop until `predicate` holds, or the deadline passes.
// Condition-driven rather than a fixed number of passes: a repaint is
// delivered when Qt gets to it, so counting passes makes the test a
// measurement of the machine.
template <typename Predicate>
bool DrainUntil(Predicate&& predicate,
                std::chrono::milliseconds timeout = std::chrono::seconds{5}) {
  QDeadlineTimer deadline{timeout};
  while (!predicate()) {
    if (deadline.hasExpired())
      return predicate();
    QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
  }
  return true;
}

// Returns the directory holding this platform's golden images.
//
// Goldens are per platform because offscreen Qt draws text with the host's
// fonts: the images at the top of testdata/ are Windows renders, and Linux
// differs from them by ~10k pixels with nothing wrong (the client's first
// Linux CI run, scada-client run 36306873339). Linux keeps its own set in
// testdata/linux/, recorded on CI's ubuntu-latest runner. Windows has two:
// the top-level set is the native `windows` platform, and
// testdata/windows-offscreen/ is the offscreen one CI's Windows leg runs on,
// which draws text differently again (~10k pixels against the native set,
// scada-client run 40138625293). macOS compares against the native Windows
// set and skips a mismatch (see ExpectMatchesGolden). Called after the
// QApplication exists, so the platform name is the one actually in use.
QString GetTestDataPath() {
  QDir dir{QFileInfo{QString::fromUtf8(__FILE__)}.absoluteDir()};
#if defined(Q_OS_LINUX)
  return dir.filePath("testdata/linux");
#elif defined(Q_OS_WIN)
  if (QGuiApplication::platformName() == QLatin1String("offscreen"))
    return dir.filePath("testdata/windows-offscreen");
  return dir.filePath("testdata");
#else
  return dir.filePath("testdata");
#endif
}

// Renders a widget to a QImage.
QImage RenderWidget(QWidget& widget) {
  widget.setFixedSize(400, 300);
  widget.show();
  // Process events to ensure layout is complete.
  QCoreApplication::processEvents();
  auto image = widget.grab().toImage();
  if (image.size() != widget.size()) {
    image = image.scaled(widget.size(), Qt::IgnoreAspectRatio,
                         Qt::SmoothTransformation);
  }
  return image;
}

// Compares two images pixel-by-pixel.
// Returns the number of differing pixels.
int CompareImages(const QImage& actual, const QImage& expected) {
  if (actual.size() != expected.size()) {
    return -1;  // Size mismatch
  }

  int diff_count = 0;
  for (int y = 0; y < actual.height(); ++y) {
    for (int x = 0; x < actual.width(); ++x) {
      if (actual.pixel(x, y) != expected.pixel(x, y)) {
        ++diff_count;
      }
    }
  }
  return diff_count;
}

class GraphRenderingTest : public ::testing::Test {
 protected:
  void SetUp() override {
    QApplication::setStyle("Fusion");
    QApplication::setPalette(QApplication::style()->standardPalette());
    // Kerning needs a Qt built with HarfBuzz: this library's own CI has none,
    // a product that consumes it does. With kerning off both draw one image.
    QFont font = QApplication::font();
    font.setKerning(false);
    QApplication::setFont(font);
    testdata_path_ = GetTestDataPath();
  }

  // Compares `actual` against the golden image `name` in testdata, creating
  // the golden when none exists yet and skipping the test so the next run
  // verifies against it.
  //
  // A golden that exists but does not decode is a failure, never a missing
  // golden: it means the baseline is damaged, and regenerating one there would
  // replace a reviewed image with whatever the current code renders.
  void ExpectMatchesGolden(const QImage& actual, const QString& name) {
    QDir().mkpath(testdata_path_);
    const QString path = testdata_path_ + "/" + name;

    QImage expected;
    switch (scada::qt_test::LoadGoldenImage(path, expected)) {
      case scada::qt_test::GoldenLoadResult::kLoaded:
        break;
      case scada::qt_test::GoldenLoadResult::kAbsent:
        ASSERT_TRUE(scada::qt_test::SaveGoldenImage(actual, path))
            << "Failed to save golden image: " << path.toStdString();
        GTEST_SKIP() << "Golden image created. Re-run test to verify.";
      case scada::qt_test::GoldenLoadResult::kUnreadable:
        FAIL() << "Golden image exists but cannot be decoded: "
               << path.toStdString()
               << ". Restore it from git rather than regenerating it: this "
                  "build may simply be missing the image codec.";
    }

    const int diff_pixels = CompareImages(actual, expected);
    if (diff_pixels == 0) {
      return;
    }

#if defined(Q_OS_MACOS)
    GTEST_SKIP() << "Golden rendering is platform-specific on macOS.";
#else
    // Debug output only, and deliberately not a golden path: a failed write
    // here costs nothing but a missing artifact.
    const QString actual_path = testdata_path_ + "/actual_" + name;
    actual.save(actual_path);
    FAIL() << "Rendering differs from golden image by " << diff_pixels
           << " pixels. Actual saved to: " << actual_path.toStdString();
#endif
  }

  QString testdata_path_;
  TestDataSource data_source_;
};

TEST_F(GraphRenderingTest, BasicGraph) {
  Graph graph;
  graph.setFixedSize(400, 300);

  auto* pane = graph.AddPane();
  auto* line = pane->plot().AddLine(data_source_);
  line->SetColor(Qt::blue);

  // Set a fixed range for reproducible rendering.
  auto data_range = data_source_.GetHorizontalRange();
  graph.horizontal_axis().SetTimeFit(false);
  graph.horizontal_axis().SetRange(data_range);

  QImage actual = RenderWidget(graph);

  ExpectMatchesGolden(actual, "basic_graph.png");
}

TEST_F(GraphRenderingTest, DarkBackgroundUsesLightGraphChrome) {
  Graph graph;

  QPalette palette = graph.palette();
  palette.setColor(graph.backgroundRole(), QColor{20, 20, 20});
  graph.setPalette(palette);

  EXPECT_GT(graph.text_color().red(), 200);
  EXPECT_GT(graph.cursor_color().green(), 200);
  EXPECT_GT(graph.grid_pen().color().blue(), 60);
  EXPECT_LT(graph.grid_pen().color().blue(), graph.text_color().blue());
  EXPECT_EQ(Graph::ContrastTextColor(QColor{0, 0, 160}), QColor(245, 245, 245));
}

TEST_F(GraphRenderingTest, LightBackgroundUsesDarkGraphChrome) {
  Graph graph;

  QPalette palette = graph.palette();
  palette.setColor(graph.backgroundRole(), QColor{240, 240, 240});
  graph.setPalette(palette);

  EXPECT_LT(graph.text_color().red(), 80);
  EXPECT_LT(graph.cursor_color().green(), 80);
  EXPECT_LT(graph.grid_pen().color().blue(), 240);
  EXPECT_EQ(Graph::ContrastTextColor(QColor{240, 240, 240}),
            QColor(25, 25, 25));
}

// A Graph whose current-value badge is a fixed neutral grey, as a host that
// keeps series colours away from alarm colour draws it.
class NeutralBadgeGraph : public Graph {
 public:
  static constexpr QRgb kFill = qRgb(0x60, 0x60, 0x60);

  QColor GetCurrentValueFill(const GraphLine&) const override {
    return QColor::fromRgb(kFill);
  }
};

// Counts the pixels of `image` exactly equal to `rgb`, in columns [x0, x1).
int CountPixels(const QImage& image, QRgb rgb, int x0, int x1) {
  int count = 0;
  for (int y = 0; y < image.height(); ++y) {
    for (int x = x0; x < std::min(x1, image.width()); ++x) {
      if ((image.pixel(x, y) & 0xFFFFFF) == (rgb & 0xFFFFFF))
        ++count;
    }
  }
  return count;
}

// Grabs `graph`'s first pane's vertical axis after laying the graph out.
QImage GrabVerticalAxis(Graph& graph) {
  RenderWidget(graph);
  return graph.panes().front()->vertical_axis().grab().toImage();
}

TEST_F(GraphRenderingTest, CurrentValueBadgeDefaultsToTheLineColour) {
  Graph graph;
  auto* line = graph.AddPane()->plot().AddLine(data_source_);
  line->SetColor(QColor{0, 0, 255});

  const QImage axis = GrabVerticalAxis(graph);

  // The badge spans the axis width (kLabelHeight = 20 rows), so a solid badge
  // in the line colour is well over a hundred pixels of it.
  EXPECT_GT(CountPixels(axis, qRgb(0, 0, 255), 0, axis.width()), 100);
  graph.DeleteAllPanes();
}

TEST_F(GraphRenderingTest, NeutralCurrentValueBadgeKeepsAStripOfLineColour) {
  NeutralBadgeGraph graph;
  auto* line = graph.AddPane()->plot().AddLine(data_source_);
  line->SetColor(QColor{0, 0, 255});

  const QImage axis = GrabVerticalAxis(graph);

  // The badge is the neutral fill...
  EXPECT_GT(CountPixels(axis, NeutralBadgeGraph::kFill, 3, axis.width()), 100);
  // ...and the line colour survives only as the 3 px leading strip. (Not an
  // exact count: the last value sits at the top of the range, so the axis
  // clips part of the badge.)
  EXPECT_GT(CountPixels(axis, qRgb(0, 0, 255), 0, 3), 0);
  EXPECT_EQ(CountPixels(axis, qRgb(0, 0, 255), 3, axis.width()), 0);
  graph.DeleteAllPanes();
}

// Three points at one height; the test sets what follows each.
class FlatDataSource : public TestDataSource {
 public:
  FlatDataSource() {
    points_ = {{0, 5}, {50, 5}, {100, 5}};
    for (GraphPoint& point : points_)
      point.good = true;
  }

  GraphPoint& point(int index) { return points_[index]; }
};

// Pixels of the line's colour in the left and right halves of the plot.
std::pair<int, int> CountLinePixels(FlatDataSource& data_source,
                                    bool stepped = true) {
  Graph graph;
  auto* pane = graph.AddPane();
  auto* line = pane->plot().AddLine(data_source);
  line->SetColor(QColor{0, 0, 255});
  line->set_stepped(stepped);
  graph.horizontal_axis().SetTimeFit(false);
  graph.horizontal_axis().SetRange({0, 100});
  pane->vertical_axis().SetRange({0, 10});
  RenderWidget(graph);
  const QImage plot = pane->plot().grab().toImage();
  const int middle = plot.width() / 2;
  const std::pair result{
      CountPixels(plot, qRgb(0, 0, 255), 0, middle),
      CountPixels(plot, qRgb(0, 0, 255), middle + 10, plot.width())};
  graph.DeleteAllPanes();
  return result;
}

TEST_F(GraphRenderingTest, NoLineIsDrawnAcrossAGap) {
  FlatDataSource unchanged;
  const auto [solid_left, solid_right] = CountLinePixels(unchanged);
  ASSERT_GT(solid_left, 50);
  ASSERT_GT(solid_right, 50);

  FlatDataSource outage;
  outage.point(1).gap = true;
  const auto [left, right] = CountLinePixels(outage);
  EXPECT_GE(left, solid_left);
  // Only what the last point itself may leave at the edge.
  EXPECT_LT(right, solid_right / 4);
}

TEST_F(GraphRenderingTest, NoLineIsDrawnPastAPointWithoutAValue) {
  for (const bool stepped : {true, false}) {
    FlatDataSource unchanged;
    const auto [solid_left, solid_right] = CountLinePixels(unchanged, stepped);
    ASSERT_GT(solid_left, 50);

    FlatDataSource unknown;
    unknown.point(1).y = std::numeric_limits<double>::quiet_NaN();
    const auto [left, right] = CountLinePixels(unknown, stepped);
    EXPECT_LT(left, solid_left / 4);
    EXPECT_LT(right, solid_right / 4);
  }
}

TEST_F(GraphRenderingTest, AnUncertainStretchIsNotSolid) {
  FlatDataSource unchanged;
  const auto [solid_left, solid_right] = CountLinePixels(unchanged);

  FlatDataSource stale;
  stale.point(1).good = false;
  const auto [left, right] = CountLinePixels(stale);
  EXPECT_EQ(left, solid_left);
  EXPECT_LT(right, solid_right);
  EXPECT_GT(right, solid_right / 4);
}

// A point of good quality.
GraphPoint GoodPoint(double x, double y) {
  GraphPoint point{x, y};
  point.good = true;
  return point;
}

// Shows `points`, on axes from 0 to 100, as a blue line without dots, and
// returns the picture of the plot.
QImage GrabLine(std::vector<GraphPoint> points,
                bool stepped,
                int line_weight = 2) {
  class Source : public TestDataSource {
   public:
    explicit Source(std::vector<GraphPoint> points) {
      points_ = std::move(points);
    }
  };
  Source source{std::move(points)};

  Graph graph;
  auto* pane = graph.AddPane();
  auto* line = pane->plot().AddLine(source);
  line->SetColor(QColor{0, 0, 255});
  line->SetLineWeight(line_weight);
  line->set_stepped(stepped);
  line->set_dots_shown(false);
  graph.horizontal_axis().SetTimeFit(false);
  graph.horizontal_axis().SetRange({0, 100});
  pane->vertical_axis().SetRange({0, 100});
  RenderWidget(graph);
  const QImage image = pane->plot().grab().toImage();
  graph.DeleteAllPanes();
  return image;
}

// The middle of the line in column `x`: the mean row, weighted by how blue each
// pixel is. Negative if the line is not there.
double GetLineCentre(const QImage& image, int x) {
  double sum = 0;
  double weight_sum = 0;
  // The last row is the plot's frame.
  for (int y = 0; y < image.height() - 1; ++y) {
    const QRgb pixel = image.pixel(x, y);
    // Zero for the greys of the background and the grid.
    const double weight = qBlue(pixel) - qRed(pixel);
    sum += weight * y;
    weight_sum += weight;
  }
  return weight_sum > 0 ? sum / weight_sum : -1;
}

// Pixels that are partly covered by the line. One that is all but covered, or
// all but free, does not count: at some display scales the edge of a stroke is
// a rounding error away from the edge of the pixel.
int CountBlendedPixels(const QImage& image) {
  constexpr int kTolerance = 8;
  int count = 0;
  for (int y = 0; y < image.height(); ++y) {
    for (int x = 0; x < image.width(); ++x) {
      const QRgb pixel = image.pixel(x, y);
      if (qBlue(pixel) - qRed(pixel) > kTolerance && qRed(pixel) > kTolerance)
        ++count;
    }
  }
  return count;
}

// The highest and the lowest row the line reaches.
std::pair<int, int> GetLineRows(const QImage& image) {
  int top = image.height();
  int bottom = -1;
  for (int y = 0; y < image.height(); ++y) {
    for (int x = 0; x < image.width(); ++x) {
      if (qBlue(image.pixel(x, y)) != qRed(image.pixel(x, y))) {
        top = std::min(top, y);
        bottom = y;
      }
    }
  }
  return {top, bottom};
}

TEST_F(GraphRenderingTest, ASlopeOfManyPointsIsStraight) {
  std::vector<GraphPoint> points;
  for (int i = 0; i <= 150; ++i)
    points.push_back(GoodPoint(i / 1.5, 40 + i / 15.0));
  const QImage image = GrabLine(std::move(points), /*stepped=*/false);

  // Points rounded to whole pixels leave the line by up to half a pixel, and
  // the line between them is a staircase on top of that.
  const int left = image.width() / 10;
  const int right = image.width() * 9 / 10;
  const double left_centre = GetLineCentre(image, left);
  const double right_centre = GetLineCentre(image, right);
  ASSERT_GT(left_centre, right_centre + 10);
  for (int x = left; x <= right; ++x) {
    const double expected = left_centre + (right_centre - left_centre) *
                                              (x - left) / (right - left);
    EXPECT_NEAR(GetLineCentre(image, x), expected, 0.25) << "x = " << x;
  }
}

// A point on the way changes neither the shape nor the weight of a line,
// however many there are in one column of pixels.
TEST_F(GraphRenderingTest, PointsOnAStraightLineDoNotShow) {
  struct Slope {
    double x1, y1, x2, y2;
  };
  for (const Slope& slope :
       {Slope{10, 40, 90, 50}, Slope{45, 10, 52, 90}, Slope{10, 90, 90, 10}}) {
    std::vector<GraphPoint> points;
    const int count = 300;
    for (int i = 0; i <= count; ++i) {
      points.push_back(GoodPoint(slope.x1 + (slope.x2 - slope.x1) * i / count,
                                 slope.y1 + (slope.y2 - slope.y1) * i / count));
    }
    const QImage two = GrabLine({points.front(), points.back()}, false);
    const QImage many = GrabLine(std::move(points), false);

    // How much blue there is in all: a tenth more is a visibly heavier line.
    double two_weight = 0;
    double many_weight = 0;
    int far_off = 0;
    for (int y = 0; y < two.height(); ++y) {
      for (int x = 0; x < two.width(); ++x) {
        const QRgb a = two.pixel(x, y);
        const QRgb b = many.pixel(x, y);
        two_weight += qBlue(a) - qRed(a);
        many_weight += qBlue(b) - qRed(b);
        if (std::abs(qRed(a) - qRed(b)) > 128)
          ++far_off;
      }
    }
    EXPECT_NEAR(many_weight / two_weight, 1, 0.1) << slope.x2;
    EXPECT_EQ(far_off, 0) << slope.x2;
  }
}

TEST_F(GraphRenderingTest, SteppedLinesAreNotBlurred) {
  const QImage image = GrabLine({GoodPoint(0, 20.3), GoodPoint(33.3, 51.7),
                                 GoodPoint(66.6, 35.1), GoodPoint(100, 80)},
                                /*stepped=*/true);
  EXPECT_GT(CountPixels(image, qRgb(0, 0, 255), 0, image.width()), 300);
  EXPECT_EQ(CountBlendedPixels(image), 0);
}

TEST_F(GraphRenderingTest, AConstantValueIsNotBlurred) {
  for (int line_weight : {1, 2}) {
    for (double value : {20.3, 51.7, 35.1}) {
      const QImage image = GrabLine(
          {GoodPoint(-10, value), GoodPoint(50, value), GoodPoint(110, value)},
          /*stepped=*/false, line_weight);
      EXPECT_GT(CountPixels(image, qRgb(0, 0, 255), 0, image.width()), 300);
      EXPECT_EQ(CountBlendedPixels(image), 0) << value << ", " << line_weight;
    }
  }
}

// A window much narrower than the distance between two points shows the part of
// the line between them that belongs there.
TEST_F(GraphRenderingTest, ALineBetweenFarPointsKeepsItsPlace) {
  // The line passes 50 in the middle of the plot.
  const QImage near = GrabLine({GoodPoint(-50, 50), GoodPoint(150, 50)}, false);
  const QImage far =
      GrabLine({GoodPoint(50 - 3e7, 20), GoodPoint(50 + 1e7, 60)}, false);
  const int middle = far.width() / 2;
  ASSERT_GT(GetLineCentre(near, middle), 0);
  EXPECT_NEAR(GetLineCentre(far, middle), GetLineCentre(near, middle), 1);
}

// The stretch after the change has a thinner pen, whose place among the pixels
// is another one.
TEST_F(GraphRenderingTest, AConstantValueIsNotBlurredWhereItsQualityChanges) {
  const QImage image = GrabLine(
      {GoodPoint(-10, 20.3), GraphPoint{50, 20.3}, GraphPoint{110, 20.3}},
      /*stepped=*/false);
  const QImage good_part =
      image.copy(0, 0, image.width() * 4 / 10, image.height());
  EXPECT_GT(CountPixels(good_part, qRgb(0, 0, 255), 0, good_part.width()), 100);
  EXPECT_EQ(CountBlendedPixels(good_part), 0);
}

// Only some of the points in one column of pixels are drawn, and the extremes
// have to be among them.
TEST_F(GraphRenderingTest, ALongHistoryKeepsItsPeaks) {
  std::vector<GraphPoint> points;
  for (int i = 0; i < 10000; ++i)
    points.push_back(GoodPoint(i / 100.0, 50));
  points[5005].y = 90;
  points[5008].y = 10;
  const QImage image = GrabLine(std::move(points), /*stepped=*/false);

  const auto [top, bottom] = GetLineRows(image);
  const QImage high =
      GrabLine({GoodPoint(-10, 90), GoodPoint(110, 90)}, /*stepped=*/false);
  const QImage low =
      GrabLine({GoodPoint(-10, 10), GoodPoint(110, 10)}, /*stepped=*/false);
  EXPECT_NEAR(top, GetLineRows(high).first, 1);
  EXPECT_NEAR(bottom, GetLineRows(low).second, 1);
}

// The canvas used to be hardwired to Qt::white in the constructor, which left a
// white plot in a dark window on any dark-appearance desktop. It is a data
// surface, so it takes QPalette::Base and follows the palette instead.
TEST_F(GraphRenderingTest, CanvasFollowsBaseRole) {
  Graph graph;

  EXPECT_EQ(graph.backgroundRole(), QPalette::Base);

  QPalette dark_palette = graph.palette();
  dark_palette.setColor(QPalette::Base, QColor{18, 18, 18});
  graph.setPalette(dark_palette);

  EXPECT_EQ(graph.background_color(), QColor(18, 18, 18));
  EXPECT_GT(graph.text_color().red(), 200);
}

// The panes, plots and axes paint from the Graph's colours rather than from
// their own palettes, so a palette change has to reach them or an OS
// light/dark switch leaves the chart chrome drawn for the previous appearance.
// Qt gives this for free today — children inherit the palette, so propagation
// repaints them — but only for as long as no child sets a palette of its own.
// This test is the guard on that.
TEST_F(GraphRenderingTest, PaletteChangeRepaintsChildren) {
  Graph graph;
  graph.setFixedSize(400, 300);
  auto* pane = graph.AddPane();
  pane->plot().AddLine(data_source_);

  PaintCounter counter;
  pane->plot().installEventFilter(&counter);

  graph.show();
  // Wait for the FIRST paint rather than assuming show() plus one pass
  // delivered it: Qt does not repaint a widget that is not yet exposed, so a
  // palette change applied before that point schedules nothing and the
  // assertion below reads a counter that was never going to move.
  ASSERT_TRUE(DrainUntil([&] { return counter.count > 0; }))
      << "the plot never painted after show()";
  counter.count = 0;

  QPalette dark_palette = graph.palette();
  dark_palette.setColor(QPalette::Base, QColor{18, 18, 18});
  graph.setPalette(dark_palette);

  // A palette change schedules a deferred repaint; how many event-loop passes
  // it takes to arrive is not something the test controls. One
  // processEvents() call happened to be enough most of the time and not all of
  // it -- measured at 4 failures in 10 serial runs on an idle machine, every
  // one of them `counter.count > 0` reading 0 -- which read as -j contention
  // and was not.
  EXPECT_TRUE(DrainUntil([&] { return counter.count > 0; }))
      << "the palette change did not repaint the plot";
}

// No setter needs the host to ask for a repaint.
TEST_F(GraphRenderingTest, AChangeOfALineRepaints) {
  Graph graph;
  GraphPane* pane = graph.AddPane();
  GraphLine* line = pane->plot().AddLine(data_source_);
  RenderWidget(graph);
  PaintCounter plot;
  PaintCounter axis;
  pane->plot().installEventFilter(&plot);
  pane->vertical_axis().installEventFilter(&axis);

  const auto expect_repaint = [](PaintCounter& counter, const char* change) {
    EXPECT_TRUE(DrainUntil([&] { return counter.count > 0; })) << change;
  };
  // Paints that are due before the change do not count.
  const auto reset = [&] {
    QCoreApplication::processEvents();
    plot.count = axis.count = 0;
  };

  reset();
  line->set_stepped(!line->stepped());
  expect_repaint(plot, "set_stepped");
  reset();
  line->set_dots_shown(!line->dots_shown());
  expect_repaint(plot, "set_dots_shown");
  reset();
  line->set_dashed(!line->dashed());
  expect_repaint(plot, "set_dashed");
  reset();
  line->SetColor(QColor{1, 2, 3});
  expect_repaint(plot, "SetColor");
  expect_repaint(axis, "SetColor, the badge");
  graph.DeleteAllPanes();
}

TEST_F(GraphRenderingTest, MultipleLines) {
  // Use different slopes to make lines visually distinct.
  TestDataSource data_source2(0.5, 20.0);  // slope=0.5, y_offset=20
  Graph graph;
  graph.setFixedSize(400, 300);

  auto* pane = graph.AddPane();
  auto* line1 = pane->plot().AddLine(data_source_);  // slope=1.0 (default)
  line1->SetColor(Qt::blue);
  auto* line2 = pane->plot().AddLine(data_source2);
  line2->SetColor(Qt::red);

  auto data_range = data_source_.GetHorizontalRange();
  graph.horizontal_axis().SetTimeFit(false);
  graph.horizontal_axis().SetRange(data_range);

  QImage actual = RenderWidget(graph);

  ExpectMatchesGolden(actual, "multiple_lines.png");

  // Clean up before data_source2 is destroyed.
  pane->plot().DeleteAllLines();
}

TEST_F(GraphRenderingTest, MultiplePanes) {
  // Use time-based data sources with increasing and decreasing trends.
  // Fixed base time for reproducible rendering.
  const auto base_time =
      QDateTime::fromMSecsSinceEpoch(1700000000000LL);  // 2023-11-14
  const int count = 100;

  // Pane 1: increasing trend (slope = 1.0)
  TimeTestDataSource data_source1{base_time, std::chrono::hours(1), count, 1.0,
                                  0.0};

  // Pane 2: decreasing trend (slope = -0.8, offset to keep values positive)
  TimeTestDataSource data_source2{base_time, std::chrono::hours(1), count, -0.8,
                                  100.0};

  Graph graph;
  graph.setFixedSize(400, 300);

  auto* pane1 = graph.AddPane();
  auto* line1 = pane1->plot().AddLine(data_source1);
  line1->SetColor(Qt::blue);

  auto* pane2 = graph.AddPane();
  auto* line2 = pane2->plot().AddLine(data_source2);
  line2->SetColor(Qt::green);

  auto data_range = data_source1.GetHorizontalRange();
  graph.horizontal_axis().SetTimeFit(false);
  graph.horizontal_axis().SetRange(data_range);

  QImage actual = RenderWidget(graph);

  ExpectMatchesGolden(actual, "multiple_panes.png");

  // Clean up before data sources are destroyed.
  graph.DeleteAllPanes();
}

}  // namespace
}  // namespace views
