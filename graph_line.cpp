#include "graph_qt/graph_line.h"

#include "graph_qt/graph.h"
#include "graph_qt/graph_axis.h"
#include "graph_qt/graph_plot.h"
#include "graph_qt/model/graph_data_source.h"

#include <QFontMetrics>
#include <QPaintDevice>
#include <QPainter>
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <numeric>
#include <optional>
#include <span>
#include <vector>

namespace views {

namespace {
// Correlates to the screen resolution.
const size_t kMaxPoints = 10000;

// Halvings after which the search for a low bound gives up. Double precision
// runs out sooner for any realistic range; this bounds a range around zero.
const int kMaxSearchSteps = 100;

// Coordinates are kept within this distance of the plot's corner. A neighbour
// outside a deeply zoomed range can be further away than the painter can count.
const double kMaxCoordinate = 1e7;

// The height in pixels from which one segment stands for all the points in a
// column of pixels. Drawing back and forth over it is what a noisy history
// costs most.
const double kTallColumn = 4;

// A point of a line that is drawn from point to point.
struct ScreenPoint {
  QPointF position;
  bool good = false;
  bool gap = false;
};

double LimitCoordinate(double value) {
  return std::isnan(value) ? kMaxCoordinate
                           : std::clamp(value, -kMaxCoordinate, kMaxCoordinate);
}

// Whether a stroke `width` wide covers an odd number of device pixels, so that
// its centre has to be in the middle of one for its edges to be sharp.
bool IsCentredInPixel(double width, double pixel_ratio) {
  return std::lround(width * pixel_ratio) % 2 != 0;
}

double AlignX(double x, double width, double pixel_ratio) {
  const double device_x = x * pixel_ratio;
  return (IsCentredInPixel(width, pixel_ratio) ? std::floor(device_x) + 0.5
                                               : std::round(device_x)) /
         pixel_ratio;
}

// The vertical axis counts from the bottom, so a value on the edge between two
// pixels belongs to the upper one, as in GraphAxis::ConvertValueToScreen().
double AlignY(double y, double width, double pixel_ratio) {
  const double device_y = y * pixel_ratio;
  return (IsCentredInPixel(width, pixel_ratio) ? std::ceil(device_y) - 0.5
                                               : std::round(device_y)) /
         pixel_ratio;
}

// Antialiasing spreads a horizontal or vertical segment over two rows or
// columns of pixels unless it happens to fall between them, so a constant value
// would look faint and thick. Moves such segments by less than a pixel.
void AlignStraightSegments(std::span<ScreenPoint> points,
                           int line_weight,
                           double pixel_ratio) {
  // The previous point before it was moved.
  QPointF last;
  for (size_t i = 0; i < points.size(); ++i) {
    const QPointF current = points[i].position;
    const double width = points[i].good ? line_weight : 1;
    const bool has_next = i + 1 < points.size() && !points[i].gap;
    const bool has_last = i > 0 && !points[i - 1].gap;
    const QPointF next = has_next ? points[i + 1].position : QPointF{};
    // Exact comparison: these come from equal values.
    if ((has_last && last.y() == current.y()) ||
        (has_next && next.y() == current.y())) {
      points[i].position.setY(AlignY(current.y(), width, pixel_ratio));
    }
    if ((has_last && last.x() == current.x()) ||
        (has_next && next.x() == current.x())) {
      points[i].position.setX(AlignX(current.x(), width, pixel_ratio));
    }
    last = current;
  }
}

// Appends the segments that join `points`. Of the points that fall in one
// column of pixels only the first, the lowest, the highest and the last are
// joined: a line is at least a pixel wide, so the others would not show, and a
// long history has many of them.
void AppendSegments(std::span<const ScreenPoint> points,
                    double width,
                    double pixel_ratio,
                    std::vector<QLineF>& segments) {
  std::optional<QPointF> last;
  auto join = [&](const QPointF& point) {
    if (last && *last != point) {
      segments.emplace_back(*last, point);
    }
    last = point;
  };

  for (size_t begin = 0; begin < points.size();) {
    const double column = std::floor(points[begin].position.x());
    size_t low = begin;
    size_t high = begin;
    size_t end = begin + 1;
    for (;
         end < points.size() && std::floor(points[end].position.x()) == column;
         ++end) {
      const double y = points[end].position.y();
      if (y < points[low].position.y()) {
        low = end;
      }
      if (y > points[high].position.y()) {
        high = end;
      }
    }
    join(points[begin].position);
    if (points[high].position.y() - points[low].position.y() > kTallColumn) {
      // The first and the last point are on this segment, to within a pixel.
      const double x = AlignX(column + 0.5, width, pixel_ratio);
      segments.emplace_back(QPointF{x, points[low].position.y()},
                            QPointF{x, points[high].position.y()});
      last = points[end - 1].position;
    } else {
      join(points[std::min(low, high)].position);
      join(points[std::max(low, high)].position);
      join(points[end - 1].position);
    }
    begin = end;
  }
}

// Draws the line through `points`: with `good_pen` from a good point to the
// next one, with `bad_pen` from a bad one, and not at all from a gap.
void DrawJoinedPoints(QPainter& painter,
                      std::span<const ScreenPoint> points,
                      const QPen& good_pen,
                      const QPen& bad_pen) {
  painter.save();
  painter.setRenderHint(QPainter::Antialiasing);
  std::vector<QLineF> segments;
  for (size_t begin = 0; begin < points.size();) {
    // The segments from `begin` to `end` have one pen.
    size_t end = begin;
    while (end + 1 < points.size() && !points[end].gap &&
           points[end].good == points[begin].good) {
      ++end;
    }
    if (end == begin) {
      ++begin;
      continue;
    }
    segments.clear();
    const QPen& pen = points[begin].good ? good_pen : bad_pen;
    AppendSegments(points.subspan(begin, end - begin + 1), pen.widthF(),
                   painter.device()->devicePixelRatioF(), segments);
    painter.setPen(pen);
    painter.drawLines(segments.data(), static_cast<int>(segments.size()));
    begin = end;
  }
  painter.restore();
}
}  // namespace

template <typename T>
inline T sqr(T x) {
  return x * x;
}

inline int CalcPointDistance(const QPoint& a, const QPoint& b) {
  return static_cast<int>(
      sqrt(static_cast<double>(sqr(a.x() - b.x()) + sqr(a.y() - b.y()))));
}

GraphLine::GraphLine() = default;

GraphLine::~GraphLine() {
  if (data_source_) {
    data_source_->SetObserver(nullptr);
  }
}

void GraphLine::SetDataSource(GraphDataSource* data_source) {
  if (data_source_ == data_source) {
    return;
  }

  if (data_source_) {
    data_source_->SetObserver(nullptr);
  }

  data_source_ = data_source;

  if (data_source_) {
    data_source_->SetObserver(this);
  }

  SetCurrentValue(data_source_ ? data_source_->GetCurrentValue()
                               : kGraphUnknownValue);

  UpdateHorizontalRange();
  UpdateVerticalRange();

  // Values changed, need to invalidate.
  if (plot_) {
    plot_->update();
  }
}

void GraphLine::SetLineWeight(int line_weight) {
  line_weight = std::clamp(line_weight, 1, 10);
  if (line_weight_ == line_weight) {
    return;
  }

  line_weight_ = line_weight;
  if (plot_) {
    plot_->update();
  }
}

void GraphLine::SetLimitStyle(LimitBand band, const LimitStyle& style) {
  limit_styles_[static_cast<int>(band)] = style;
  if (plot_) {
    plot_->update();
  }
}

void GraphLine::ClearLimitStyles() {
  for (LimitStyle& style : limit_styles_) {
    style = LimitStyle{};
  }
  if (plot_) {
    plot_->update();
  }
}

void GraphLine::DrawLimit(QPainter& painter,
                          const QRect& rect,
                          double limit,
                          const LimitStyle& style) const {
  if (limit == kGraphUnknownValue) {
    return;
  }
  const int y = ValueToY(limit);
  const QColor color = style.color.isValid() ? style.color : color_;
  painter.save();
  painter.setPen(QPen(QBrush(color), 1, Qt::DashLine));
  painter.drawLine(rect.x(), y, rect.right(), y);
  if (!style.label.isEmpty()) {
    // Solid caption sitting just above the line at the right edge.
    painter.setPen(color);
    const QFontMetrics metrics(painter.font());
    const int text_width = metrics.horizontalAdvance(style.label);
    painter.drawText(rect.right() - text_width - 4, y - 3, style.label);
  }
  painter.restore();
}

void GraphLine::Draw(QPainter& painter, const QRect& rect) {
  if (!data_source_) {
    return;
  }

  // get range from screen
  double x1 = XToValue(rect.x());
  double x2 = XToValue(rect.right());

  QBrush brush(color_);

  GraphPoint value;
  auto point_enum = data_source_->EnumPoints(x1, x2, true, true);
  if (point_enum && point_enum->EnumNext(value)) {
    // select pen
    QPen solid_pen(brush, line_weight_,
                   dashed() ? Qt::DashLine : Qt::SolidLine);
    QPen dash_pen(brush, 1, Qt::DotLine);

    // Draw points.

    QPoint last_point(ValueToX(value.x), ValueToY(value.y));
    bool last_gap = value.gap;
    // Filled only for a line that is not stepped. The segments of a stepped one
    // are all horizontal or vertical, and are drawn on whole pixels.
    std::vector<ScreenPoint> joined_points;
    if (!stepped()) {
      joined_points.push_back({PointToScreen(value), value.good, value.gap});
    }
    std::vector<QPoint> gap_points;
    if (last_gap) {
      gap_points.push_back(last_point);
    }
    painter.setPen(value.good ? solid_pen : dash_pen);

    while (point_enum->EnumNext(value)) {
      // current point
      QPoint point(ValueToX(value.x), ValueToY(value.y));
      /*if (smooth()) {
        PolyBezierTo(canvas->native_canvas(), &pt, 1);
      } else*/
      if (!stepped()) {
        joined_points.push_back({PointToScreen(value), value.good, value.gap});
      } else if (!last_gap) {
        QPoint corner_point(point.x(), last_point.y());
        painter.drawLine(last_point, corner_point);
        painter.drawLine(corner_point, point);
      }

      // Draw dot on previous point (current draw on current as it will overlap
      // line).
      if (dots_shown()) {
        QRect dot_rect(last_point.x() - line_weight_,
                       last_point.y() - line_weight_, line_weight_ * 2 + 1,
                       line_weight_ * 2 + 1);
        painter.fillRect(dot_rect, color_);
      }

      painter.setPen(value.good ? solid_pen : dash_pen);
      last_point = point;
      // One mark for a gap, however many points it consists of.
      if (value.gap && !last_gap) {
        gap_points.push_back(point);
      }
      last_gap = value.gap;
    }

    // Draw last dot.
    if (dots_shown()) {
      QRect dot_rect(last_point.x() - line_weight_,
                     last_point.y() - line_weight_, line_weight_ * 2 + 1,
                     line_weight_ * 2 + 1);
      painter.fillRect(dot_rect, color_);
    }

    if (!joined_points.empty()) {
      AlignStraightSegments(joined_points, line_weight_,
                            painter.device()->devicePixelRatioF());
      DrawJoinedPoints(painter, joined_points, solid_pen, dash_pen);
    }

    if (!gap_points.empty()) {
      painter.save();
      painter.setPen(QPen(brush, 1));
      painter.setBrush(Qt::NoBrush);
      const int radius = line_weight_ + 2;
      for (const QPoint& gap_point : gap_points) {
        painter.drawEllipse(gap_point, radius, radius);
      }
      painter.restore();
    }
  }

  // Limit bands: DrawLimit skips unset bands and falls back to the series
  // colour when a band has no explicit style, so this reproduces the historical
  // series-coloured dashed limits until a caller sets per-band styles.
  DrawLimit(painter, rect, data_source_->limit_lolo_,
            limit_styles_[static_cast<int>(LimitBand::kLoLo)]);
  DrawLimit(painter, rect, data_source_->limit_lo_,
            limit_styles_[static_cast<int>(LimitBand::kLo)]);
  DrawLimit(painter, rect, data_source_->limit_hi_,
            limit_styles_[static_cast<int>(LimitBand::kHi)]);
  DrawLimit(painter, rect, data_source_->limit_hihi_,
            limit_styles_[static_cast<int>(LimitBand::kHiHi)]);
}

void GraphLine::SetCurrentValue(double value) {
  if (current_value_ == value) {
    return;
  }

  if (plot_ && current_value_ != kGraphUnknownValue) {
    plot_->vertical_axis().InvalidateCurrentValue(current_value_);
  }

  current_value_ = value;

  if (plot_ && current_value_ != kGraphUnknownValue) {
    plot_->vertical_axis().InvalidateCurrentValue(current_value_);
  }
}

double GraphLine::XToValue(int x) const {
  return plot().horizontal_axis().ConvertScreenToValue(x);
}

double GraphLine::YToValue(int y) const {
  return plot().vertical_axis().ConvertScreenToValue(y);
}

int GraphLine::ValueToX(double value) const {
  return plot().horizontal_axis().ConvertValueToScreen(value);
}

int GraphLine::ValueToY(double value) const {
  return plot().vertical_axis().ConvertValueToScreen(value);
}

QPointF GraphLine::PointToScreen(const GraphPoint& point) const {
  return {
      LimitCoordinate(plot().horizontal_axis().ConvertValueToScreenF(point.x)),
      LimitCoordinate(plot().vertical_axis().ConvertValueToScreenF(point.y))};
}

GraphRange GraphLine::CalculateVerticalAutoRange() {
  assert(auto_range());

  if (!plot_ || !data_source_) {
    return GraphRange();
  }

  // Get range from screen.
  double x1 = XToValue(0);
  double x2 = XToValue(plot().width());

  return data_source_->CalculateAutoRange(x1, x2);
}

bool GraphLine::GetNearestPoint(const QPoint& screen_point,
                                GraphPoint& data_point,
                                int max_distance) {
  if (!data_source_) {
    return false;
  }

  // get range from screen
  double x1 = XToValue(0);
  double x2 = XToValue(plot().width());

  auto point_enum = data_source_->EnumPoints(x1, x2, true, false);
  if (!point_enum) {
    return false;
  }

  GraphPoint point;
  if (!point_enum->EnumNext(point)) {
    return false;
  }

  QPoint p(ValueToX(point.x), ValueToY(point.y));
  int min_distance = CalcPointDistance(p, screen_point);
  data_point = point;

  while (point_enum->EnumNext(point)) {
    QPoint p(ValueToX(point.x), ValueToY(point.y));
    int distance = CalcPointDistance(p, screen_point);
    if (distance < min_distance) {
      data_point = point;
      min_distance = distance;
    }
  }

  return min_distance <= max_distance;
}

void GraphLine::SetVerticalRange(const GraphRange& range) {
  set_auto_range(false);
  explicit_vertical_range_ = true;
  SetVerticalRangeHelper(range);
}

void GraphLine::AdjustHorizontalRange(GraphRange& range) const {
  if (!data_source_) {
    return;
  }

  auto count_points_from = [&](double low) -> size_t {
    auto points = data_source_->EnumPoints(low, range.high_, false, false);
    return points ? points->GetCount() : 0;
  };

  if (count_points_from(range.low_) <= kMaxPoints) {
    return;
  }

  // Binary search for the lowest bound that keeps at most kMaxPoints points.
  // The count need not come close to the limit: it jumps where many points
  // share one x, and never changes for a source that ignores the range. So the
  // search also ends when there is nothing left to halve.

  double min = range.low_;
  double max = range.high_;
  std::optional<double> best_low;

  for (int step = 0; step < kMaxSearchSteps; ++step) {
    const double value = std::midpoint(min, max);
    if (!(value > min && value < max)) {
      break;
    }

    const size_t count = count_points_from(value);
    if (count > kMaxPoints) {
      min = value;
      continue;
    }

    max = value;
    if (count > 0) {
      best_low = value;
    }

    // Allow 5% error.
    if (kMaxPoints - count <= kMaxPoints / 20) {
      break;
    }
  }

  // Without a bound that shows any points within the limit, too many points
  // are better than none.
  if (best_low) {
    range.low_ = *best_low;
  }
}

void GraphLine::SetVerticalRangeHelper(const GraphRange& range) {
  if (vertical_range_ == range) {
    return;
  }

  vertical_range_ = range;

  if (plot_) {
    plot_->vertical_axis().UpdateRange();
  }
}

void GraphLine::OnDataSourceItemChanged() {
  UpdateHorizontalRange();
  UpdateVerticalRange();

  // Values changed, need to invalidate.
  if (plot_) {
    plot_->update();
  }
}

void GraphLine::OnDataSourceHistoryChanged() {
  UpdateHorizontalRange();
  UpdateVerticalRange();

  // Values changed, need to invalidate.
  if (plot_) {
    plot_->update();
  }
}

void GraphLine::OnDataSourceCurrentValueChanged() {
  SetCurrentValue(data_source_->GetCurrentValue());
}

void GraphLine::UpdateHorizontalRange() {
  if (!plot_ || !data_source_) {
    return;
  }

  auto range = data_source_->GetHorizontalRange();
  plot_->graph().horizontal_axis().SetScrollRange(
      plot_->graph().horizontal_axis().scroll_range().combine(range));
}

void GraphLine::UpdateVerticalRange() {
  if (explicit_vertical_range_) {
    return;
  }

  SetVerticalRangeHelper(auto_range()   ? CalculateVerticalAutoRange()
                         : data_source_ ? data_source_->GetVerticalRange()
                                        : GraphRange{});
}

void GraphLine::SetColor(const QColor& color) {
  if (color_ == color) {
    return;
  }

  color_ = color;

  if (plot_) {
    plot_->update();
  }
}

GraphRange GraphLine::GetHorizontalRange() const {
  return data_source_ ? data_source_->GetHorizontalRange() : GraphRange{};
}

}  // namespace views
