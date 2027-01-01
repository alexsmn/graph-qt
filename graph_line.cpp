#include "graph_qt/graph_line.h"

#include "graph_qt/graph.h"
#include "graph_qt/graph_axis.h"
#include "graph_qt/graph_plot.h"
#include "graph_qt/model/graph_data_source.h"

#include <QFontMetrics>
#include <QPaintDevice>
#include <QPainter>
#include <QTransform>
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

// Segments are cut at this distance from the plot's corner. A neighbour outside
// a deeply zoomed range can be further away than the painter can count.
const double kMaxCoordinate = 1e7;

// Stands for a coordinate that is no number, or too large to calculate with.
const double kFarCoordinate = 1e15;

// One segment stands for all the points in a column of pixels when they span
// this many pixels and the line goes over that span this many times. Drawing
// back and forth is what a noisy history costs most.
const double kTallColumn = 4;
const double kBackAndForth = 1.5;

// How far in pixels a point may be from the segment drawn past it.
const double kStraightTolerance = 0.1;

// The most points one segment is checked against before it is drawn.
const size_t kMaxPendingPoints = 32;

// A point of a line that is drawn from point to point.
struct ScreenPoint {
  QPointF position;
  bool good = false;
  bool gap = false;
};

double LimitCoordinate(double value) {
  return std::isnan(value) ? kFarCoordinate
                           : std::clamp(value, -kFarCoordinate, kFarCoordinate);
}

// Cuts off what is further than `kMaxCoordinate`. The rest stays where it was,
// which it would not if the ends were just moved closer. Returns nothing if no
// part of `line` is near enough.
std::optional<QLineF> CutLine(const QLineF& line) {
  double begin = 0;
  double end = 1;
  auto cut = [&](double from, double delta) {
    if (delta == 0) {
      return std::abs(from) <= kMaxCoordinate;
    }
    const double a = (-kMaxCoordinate - from) / delta;
    const double b = (kMaxCoordinate - from) / delta;
    begin = std::max(begin, std::min(a, b));
    end = std::min(end, std::max(a, b));
    return begin <= end;
  };
  if (!cut(line.x1(), line.dx()) || !cut(line.y1(), line.dy())) {
    return std::nullopt;
  }
  // The ends that need no cutting are kept exactly.
  return QLineF{begin > 0 ? line.pointAt(begin) : line.p1(),
                end < 1 ? line.pointAt(end) : line.p2()};
}

// Places horizontal and vertical strokes so that their edges are on the edges
// of device pixels. Antialiasing blurs any other.
class StrokeAligner {
 public:
  StrokeAligner(const QPainter& painter, double width)
      : transform_{painter.deviceTransform()},
        scale_{painter.device()->devicePixelRatioF()},
        device_width_{std::max(1L, std::lround(width * scale_))} {}

  // The width asked for, rounded to whole device pixels.
  double width() const { return device_width_ / scale_; }

  double AlignX(double x) const {
    const double device_x = x * transform_.m11() + transform_.dx();
    const double aligned =
        is_odd() ? std::floor(device_x) + 0.5 : std::round(device_x);
    return (aligned - transform_.dx()) / transform_.m11();
  }

  // The vertical axis counts from the bottom, so a value on the edge between
  // two pixels belongs to the upper one, as in
  // GraphAxis::ConvertValueToScreen().
  double AlignY(double y) const {
    const double device_y = y * transform_.m22() + transform_.dy();
    const double aligned =
        is_odd() ? std::ceil(device_y) - 0.5 : std::round(device_y);
    return (aligned - transform_.dy()) / transform_.m22();
  }

 private:
  bool is_odd() const { return device_width_ % 2 != 0; }

  const QTransform transform_;
  const double scale_;
  const long device_width_;
};

// Moves the horizontal and vertical segments between `points` onto whole device
// pixels, by less than a pixel, so that a constant value stays sharp.
void AlignStraightSegments(std::span<QPointF> points,
                           const StrokeAligner& aligner) {
  // The previous point before it was moved.
  QPointF last;
  for (size_t i = 0; i < points.size(); ++i) {
    const QPointF current = points[i];
    const bool has_last = i > 0;
    const bool has_next = i + 1 < points.size();
    // Exact comparison: these come from equal values.
    if ((has_last && last.y() == current.y()) ||
        (has_next && points[i + 1].y() == current.y())) {
      points[i].setY(aligner.AlignY(current.y()));
    }
    if ((has_last && last.x() == current.x()) ||
        (has_next && points[i + 1].x() == current.x())) {
      points[i].setX(aligner.AlignX(current.x()));
    }
    last = current;
  }
}

// Collects the segments that join a sequence of points. Points that are on the
// way to the next one are left out: segments are blended one by one, so many
// short ones would paint the edge of the line several times and thicken it.
class SegmentBuilder {
 public:
  void JoinTo(const QPointF& point) {
    if (!start_) {
      start_ = point;
      return;
    }
    if (!pending_.empty() &&
        (pending_.size() >= kMaxPendingPoints || !IsStraightTo(point))) {
      const QPointF corner = pending_.back();
      Finish();
      start_ = corner;
    }
    pending_.push_back(point);
  }

  // Adds a segment of its own and goes on from `next`.
  void AddSeparate(const QLineF& segment, const QPointF& next) {
    Finish();
    Add(segment);
    start_ = next;
  }

  // Ends the sequence.
  void Finish() {
    if (start_ && !pending_.empty()) {
      Add({*start_, pending_.back()});
    }
    start_.reset();
    pending_.clear();
  }

  const std::vector<QLineF>& segments() const { return segments_; }

 private:
  void Add(const QLineF& segment) {
    if (const std::optional<QLineF> cut = CutLine(segment)) {
      segments_.push_back(*cut);
    }
  }

  // Whether the segment from `start_` to `end` passes all points between them.
  bool IsStraightTo(const QPointF& end) const {
    const QPointF direction = end - *start_;
    const double length_squared = QPointF::dotProduct(direction, direction);
    return std::ranges::all_of(pending_, [&](const QPointF& point) {
      const QPointF offset = point - *start_;
      const double position =
          length_squared > 0
              ? std::clamp(
                    QPointF::dotProduct(offset, direction) / length_squared,
                    0.0, 1.0)
              : 0.0;
      const QPointF distance = offset - direction * position;
      return QPointF::dotProduct(distance, distance) <=
             kStraightTolerance * kStraightTolerance;
    });
  }

  std::vector<QLineF> segments_;
  std::optional<QPointF> start_;
  // The points after `start_` that no segment reaches yet.
  std::vector<QPointF> pending_;
};

// Returns the segments that join `points`. Of the points that fall in one
// column of pixels only the first, the lowest, the highest and the last are
// joined: a line is at least a pixel wide, so the others would not show, and a
// long history has many of them.
std::vector<QLineF> MakeSegments(std::span<const QPointF> points,
                                 const StrokeAligner& aligner) {
  SegmentBuilder builder;
  for (size_t begin = 0; begin < points.size();) {
    const double column = std::floor(points[begin].x());
    size_t low = begin;
    size_t high = begin;
    double travel = 0;
    size_t end = begin + 1;
    for (; end < points.size() && std::floor(points[end].x()) == column;
         ++end) {
      travel += std::abs(points[end].y() - points[end - 1].y());
      if (points[end].y() < points[low].y()) {
        low = end;
      }
      if (points[end].y() > points[high].y()) {
        high = end;
      }
    }

    const double span = points[high].y() - points[low].y();
    builder.JoinTo(points[begin]);
    if (span > kTallColumn && travel > span * kBackAndForth) {
      // The first and the last point are on this segment, to within a pixel.
      const double x = aligner.AlignX(column + 0.5);
      builder.AddSeparate({x, points[low].y(), x, points[high].y()},
                          points[end - 1]);
    } else {
      builder.JoinTo(points[std::min(low, high)]);
      builder.JoinTo(points[std::max(low, high)]);
      builder.JoinTo(points[end - 1]);
    }
    begin = end;
  }
  builder.Finish();
  return builder.segments();
}

// Whether `point` has a place on the plot.
bool IsFinite(const GraphPoint& point) {
  return std::isfinite(point.x) && std::isfinite(point.y);
}

// Gets the next point that has a place on the plot. Returns false if there is
// none.
bool EnumNextFinite(PointEnumerator& points, GraphPoint& point) {
  while (points.EnumNext(point)) {
    if (IsFinite(point)) {
      return true;
    }
  }
  return false;
}

// Draws the line through `points`: with `good_pen` from a good point to the
// next one, with `bad_pen` from a bad one, and not at all from a gap.
void DrawJoinedPoints(QPainter& painter,
                      std::span<const ScreenPoint> points,
                      const QPen& good_pen,
                      const QPen& bad_pen) {
  painter.save();
  painter.setRenderHint(QPainter::Antialiasing);
  std::vector<QPointF> positions;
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

    QPen pen = points[begin].good ? good_pen : bad_pen;
    const StrokeAligner aligner{painter, pen.widthF()};
    pen.setWidthF(aligner.width());
    painter.setPen(pen);

    positions.clear();
    for (const ScreenPoint& point : points.subspan(begin, end - begin + 1)) {
      positions.push_back(point.position);
    }
    AlignStraightSegments(positions, aligner);
    const std::vector<QLineF> segments = MakeSegments(positions, aligner);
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

void GraphLine::set_auto_range(bool auto_range) {
  set_flag(AUTO_RANGE, auto_range);
  if (auto_range) {
    explicit_vertical_range_ = false;
    UpdateVerticalRange();
  }
}

void GraphLine::set_flag(unsigned flag, bool set) {
  const unsigned flags = set ? flags_ | flag : flags_ & ~flag;
  if (flags_ == flags) {
    return;
  }

  flags_ = flags;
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
  if (point_enum && EnumNextFinite(*point_enum, value)) {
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

    // No line is drawn from the last point, because of a gap or of a point
    // that has no place on the plot.
    bool last_break = last_gap;

    while (point_enum->EnumNext(value)) {
      if (!IsFinite(value)) {
        last_break = true;
        if (!joined_points.empty()) {
          joined_points.back().gap = true;
        }
        continue;
      }

      // current point
      QPoint point(ValueToX(value.x), ValueToY(value.y));
      /*if (smooth()) {
        PolyBezierTo(canvas->native_canvas(), &pt, 1);
      } else*/
      if (!stepped()) {
        joined_points.push_back({PointToScreen(value), value.good, value.gap});
      } else if (!last_break) {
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
      last_break = value.gap;
    }

    // Draw last dot.
    if (dots_shown()) {
      QRect dot_rect(last_point.x() - line_weight_,
                     last_point.y() - line_weight_, line_weight_ * 2 + 1,
                     line_weight_ * 2 + 1);
      painter.fillRect(dot_rect, color_);
    }

    if (!joined_points.empty()) {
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
    plot_->graph().UpdateVerticalAxisWidth();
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
  if (!EnumNextFinite(*point_enum, point)) {
    return false;
  }

  QPoint p(ValueToX(point.x), ValueToY(point.y));
  int min_distance = CalcPointDistance(p, screen_point);
  data_point = point;

  while (EnumNextFinite(*point_enum, point)) {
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

  // The labels may be written in another way now.
  if (plot_) {
    plot_->graph().UpdateVerticalAxisWidth();
    plot_->vertical_axis().update();
  }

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
    // The badge of the current value has the colour too.
    plot_->vertical_axis().update();
  }
}

GraphRange GraphLine::GetHorizontalRange() const {
  return data_source_ ? data_source_->GetHorizontalRange() : GraphRange{};
}

}  // namespace views
