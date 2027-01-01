#include "graph_qt/graph_axis.h"

#include "graph_qt/graph.h"
#include "graph_qt/graph_line.h"
#include "graph_qt/graph_pane.h"
#include "graph_qt/graph_plot.h"
#include "graph_qt/model/graph_data_source.h"

#include <QContextMenuEvent>
#include <QDateTime>
#include <QFontMetrics>
#include <QMouseEvent>
#include <QPainter>
#include <QScopedValueRollback>
#include <algorithm>
#include <cmath>
#include <limits>

namespace views {

namespace {

static const int kLabelHeight = 20;
// Where the label of a value starts on the vertical axis.
static const int kValueLabelIndent = 5;
// The space on both sides of a cursor's label, together.
static const int kCursorLabelMargin = 8;
// Width of the series-colour strip on a neutral current-value badge; the label
// starts 5 px in, so the strip stays clear of it.
static const int kCurrentValueStripWidth = 3;

void Inset(QRect& rect, int left, int top, int right, int bottom) {
  int new_left = rect.left() + left;
  int new_top = rect.top() + top;
  int new_right = rect.right() - right;
  int new_bottom = rect.bottom() - bottom;
  rect.setRect(new_left, new_top, std::max(0, new_right - new_left),
               std::max(0, new_bottom - new_top));
}

}  // namespace

namespace {

constexpr double kSecondStep = 1.0;
constexpr double kMinuteStep = 60 * kSecondStep;
constexpr double kHourStep = 60 * kMinuteStep;
constexpr double kDayStep = 24 * kHourStep;
constexpr double kWeekStep = 7 * kDayStep;
// Months and years differ in length. These stand for them in a tick step; the
// ticks themselves are on the first day of each.
constexpr double kMonthStep = 30 * kDayStep;
constexpr double kYearStep = 365 * kDayStep;

// Rounds `distance` down. A point far outside a deeply zoomed range is further
// away than an int can hold, and is moved nearer.
int ToPixels(double distance) {
  constexpr double kMaxDistance = 1e7;
  return std::isnan(distance) ? 0
                              : static_cast<int>(std::floor(std::clamp(
                                    distance, -kMaxDistance, kMaxDistance)));
}

// The fewest pixels between two ticks.
constexpr int kMinVerticalTickDistance = 30;
constexpr int kMinHorizontalTickDistance = 50;
// The space between the labels of two neighbouring time ticks.
constexpr int kTimeLabelSpacing = 8;

// More ticks than any screen has room for. Stops a loop over ticks whatever
// the range is.
constexpr int kMaxTicks = 10000;

// Times further from the epoch have no date, and ticks are not drawn there.
constexpr double kMaxTime = 1e11;

QDateTime ToLocalDateTime(double val) {
  return QDateTime::fromMSecsSinceEpoch(std::llround(val * 1000));
}

// The start of `date`, or of the next day if the time zone left `date` out, as
// it may when it moves to the other side of the date line.
double StartOfDay(const QDate& date) {
  QDateTime start = date.startOfDay();
  if (!start.isValid()) {
    start = date.addDays(1).startOfDay();
  }
  return static_cast<double>(start.toMSecsSinceEpoch()) / 1000;
}

// The distance from the multiple of `step` at or below `value` to `value`.
double GetRemainder(double value, double step) {
  const double remainder = std::fmod(value, step);
  return remainder < 0 ? remainder + step : remainder;
}

// The smallest of 1, 2 and 5 times a power of ten that is at least `value`.
double RoundUpStep(double value) {
  const double power = std::pow(10.0, std::floor(std::log10(value)));
  // The epsilon absorbs binary rounding, as in 0.05 / 0.01.
  const double digit = value / power * (1 - 1e-9);
  return (digit <= 1 ? 1 : digit <= 2 ? 2 : digit <= 5 ? 5 : 10) * power;
}

// A step that changes a value as large as the bounds of `range`. A smaller one
// is lost in rounding.
double MinValueTickStep(const GraphRange& range) {
  const double value = std::max(std::abs(range.low()), std::abs(range.high()));
  const double next =
      std::nextafter(value, std::numeric_limits<double>::infinity());
  return RoundUpStep(next - value);
}

// `low`, or the highest low bound that one step of a drag may give `range`. At
// least a tenth of the range stays, and never so little that its bounds are
// the same number.
double LimitLowBound(const GraphRange& range, double low) {
  const double min_delta = std::max(
      range.delta() / 10, std::max(1.0, std::abs(range.high())) * 1e-12);
  return std::min(low, range.high() - std::min(range.delta(), min_delta));
}

// `range`, or if it holds a single value, a range with the value in the middle:
// an empty one has no scale.
GraphRange WidenRange(const GraphRange& range) {
  if (!range.empty() || range.low() == kGraphUnknownValue) {
    return range;
  }
  // GraphRange takes a range narrower than about 1e-16 for an empty one.
  const double tenth = std::abs(range.low()) / 10;
  const double margin = tenth > 1e-12 ? tenth : 1.0;
  return {range.low() - margin, range.high() + margin, range.kind()};
}

int ToMonths(double tick_step) {
  return static_cast<int>(std::lround(tick_step / kMonthStep));
}

int ToYears(double tick_step) {
  return static_cast<int>(std::lround(tick_step / kYearStep));
}

// The day that starts the period of `tick_step`, a day or longer, with `date`.
QDate AlignDate(const QDate& date, double tick_step) {
  if (tick_step >= kYearStep) {
    const int years = ToYears(tick_step);
    return {std::max(1, date.year() - date.year() % years), 1, 1};
  }
  if (tick_step >= kMonthStep) {
    return {date.year(),
            date.month() - (date.month() - 1) % ToMonths(tick_step), 1};
  }
  if (tick_step >= kWeekStep) {
    return date.addDays(1 - date.dayOfWeek());
  }
  return date;
}

// The day that starts the next period. `date` starts one.
QDate NextDate(const QDate& date, double tick_step) {
  if (tick_step >= kYearStep) {
    const int years = ToYears(tick_step);
    return {date.year() - date.year() % years + years, 1, 1};
  }
  if (tick_step >= kMonthStep) {
    return date.addMonths(ToMonths(tick_step));
  }
  return date.addDays(tick_step >= kWeekStep ? 7 : 1);
}

// The tick after `tick`, or a value that is not greater if there is none.
double NextTimeTick(double tick, double tick_step) {
  if (tick_step >= kDayStep) {
    return StartOfDay(NextDate(ToLocalDateTime(tick).date(), tick_step));
  }
  const double next = tick + tick_step;
  if (tick_step < kMinuteStep || AlignTimeTick(next, tick_step) == next) {
    return next;
  }
  // When the clock is put forward or back, the next round hour is nearer or
  // further than the step.
  const double shift = ToLocalDateTime(next).offsetFromUtc() -
                       ToLocalDateTime(tick).offsetFromUtc();
  const double moved = next - shift;
  return moved > tick && AlignTimeTick(moved, tick_step) == moved
             ? moved
             : AlignTimeTick(next + tick_step, tick_step);
}

// A label as wide as those of ticks `tick_step` apart.
QString GetSampleTimeLabel(double tick_step) {
  return GetTimeAxisLabel(StartOfDay({2000, 12, 20}) + 10 * kHourStep,
                          tick_step);
}

// The time tick step for an axis that has `scale` pixels for a second.
double EstimateTimeTickStep(double scale, const QFontMetrics& metrics) {
  static constexpr double kSteps[] = {
      0.001,
      0.005,
      0.01,
      0.05,
      0.1,
      0.5,
      kSecondStep,
      5 * kSecondStep,
      10 * kSecondStep,
      15 * kSecondStep,
      30 * kSecondStep,
      kMinuteStep,
      5 * kMinuteStep,
      10 * kMinuteStep,
      15 * kMinuteStep,
      30 * kMinuteStep,
      kHourStep,
      2 * kHourStep,
      3 * kHourStep,
      4 * kHourStep,
      6 * kHourStep,
      12 * kHourStep,
      kDayStep,
      kWeekStep,
      kMonthStep,
      3 * kMonthStep,
      6 * kMonthStep,
      kYearStep,
  };
  if (!(scale > 0)) {
    return kDayStep;
  }
  for (const double step : kSteps) {
    const int distance =
        std::max(kMinHorizontalTickDistance,
                 metrics.horizontalAdvance(GetSampleTimeLabel(step)) +
                     kTimeLabelSpacing);
    if (step * scale >= distance) {
      return step;
    }
  }
  // Limited to what an int holds.
  return RoundUpStep(
             std::min(kMinHorizontalTickDistance / scale / kYearStep, 1e6)) *
         kYearStep;
}

}  // namespace

double EstimateValueTickStep(int area_sy, double delta, int min) {
  const double step = delta * min / area_sy;
  return area_sy > 0 && step > 0 && std::isfinite(step) ? RoundUpStep(step)
                                                        : 1.0;
}

QString GetTimeAxisLabel(double val, double tick_step) {
  const QDateTime date_time = ToLocalDateTime(val);

  // A tick is a moment, so it reads as a clock time. The date takes the place
  // of the tick that starts a day: «15-17:00» (day 15, 17:00) read like the
  // range 15:00-17:00. Fixed day.month order, not QDateTime's C-locale «16
  // Apr».
  const bool starts_day = date_time.time() == QTime{0, 0};
  if (tick_step >= kYearStep) {
    return date_time.toString("yyyy");
  } else if (tick_step >= kMonthStep) {
    return date_time.toString("MM.yyyy");
  } else if (tick_step >= kDayStep) {
    return date_time.toString("dd.MM");
  } else if (tick_step >= kMinuteStep) {
    return starts_day ? date_time.toString("dd.MM")
                      : date_time.toString("hh:mm");
  } else if (tick_step >= kSecondStep) {
    return starts_day ? date_time.toString("dd.MM")
                      : date_time.toString("hh:mm:ss");
  } else {
    return date_time.toString("m:ss.zzz");
  }
}

QString GetTimeCursorLabel(double val, double tick_step) {
  // A cursor names one moment, alone on the axis, so it carries the date too.
  const QDateTime date_time = ToLocalDateTime(val);
  if (tick_step >= kMonthStep) {
    return date_time.toString("dd.MM.yyyy");
  } else if (tick_step >= kMinuteStep) {
    return date_time.toString("dd.MM hh:mm");
  } else if (tick_step >= kSecondStep) {
    return date_time.toString("dd.MM hh:mm:ss");
  } else {
    return date_time.toString("hh:mm:ss.zzz");
  }
}

double AlignTimeTick(double val, double tick_step) {
  // Steps of a minute and up are aligned in local time, so hour ticks fall on
  // the hours an operator counts from — and on local midnight, where the date
  // label goes. Aligning in UTC put a two-hour grid on odd local hours east of
  // Greenwich, and no tick ever landed on midnight.
  if (tick_step < kMinuteStep) {
    return val - GetRemainder(val, tick_step);
  }
  const QDateTime date_time = ToLocalDateTime(val);
  if (tick_step >= kDayStep) {
    return StartOfDay(AlignDate(date_time.date(), tick_step));
  }
  const double offset = date_time.offsetFromUtc();
  const double tick = val - GetRemainder(val + offset, tick_step);
  const double tick_offset = ToLocalDateTime(tick).offsetFromUtc();
  if (tick_offset == offset) {
    return tick;
  }
  // The clock was changed between the tick and `val`.
  const double moved_tick = tick + offset - tick_offset;
  return ToLocalDateTime(moved_tick).offsetFromUtc() == tick_offset
             ? moved_tick
             // The change left that time out.
             : AlignTimeTick(tick, tick_step);
}

// GraphAxis

GraphAxis::GraphAxis(QWidget* parent) : QWidget{parent} {
  setMouseTracking(true);
  CalcDrawRect();
}

GraphAxis::~GraphAxis() = default;

void GraphAxis::Init(Graph* graph, GraphPlot* plot, bool is_vertical) {
  // The `plot` is null for the horizontal axis.
  assert(graph);

  graph_ = graph;
  plot_ = plot;
  is_vertical_ = is_vertical;
}

int GraphAxis::GetSize() const {
  return is_vertical_ ? draw_rc.height() : draw_rc.width();
}

void GraphAxis::GetTickValues(double& first_value, double& last_value) const {
  int first_pos = is_vertical_ ? height() : 0;
  int last_pos = is_vertical_ ? 0 : width();

  first_value = ConvertScreenToValue(first_pos);
  first_value = range_.kind() == GraphRange::TIME
                    ? AlignTimeTick(first_value, tick_step_)
                    : first_value - GetRemainder(first_value, tick_step_);

  last_value = ConvertScreenToValue(last_pos);
}

std::vector<double> GraphAxis::GetTicks() const {
  std::vector<double> ticks;
  const bool is_time = range_.kind() == GraphRange::TIME;
  if (range_.empty() || !std::isfinite(range_.delta()) || !(tick_step_ > 0) ||
      (is_time &&
       std::max(std::abs(range_.low()), std::abs(range_.high())) > kMaxTime)) {
    return ticks;
  }

  double first_value = 0.0;
  double last_value = 0.0;
  GetTickValues(first_value, last_value);

  // Counted rather than added up, so that rounding errors do not add up too.
  const double first_index = std::round(first_value / tick_step_);
  double tick = first_value;
  while (tick <= last_value && ticks.size() < kMaxTicks) {
    ticks.push_back(tick);
    const double next =
        is_time
            ? NextTimeTick(tick, tick_step_)
            : (first_index + static_cast<double>(ticks.size())) * tick_step_;
    if (!(next > tick)) {
      break;
    }
    tick = next;
  }
  return ticks;
}

void GraphAxis::paintEvent(QPaintEvent* e) {
  assert(graph_);

  if (range_.empty()) {
    return;
  }

  QPainter painter(this);
  painter.setPen(graph_->text_color());

  // Draw axis line.
  /*if (is_vertical_)
    painter.drawLine(0, 0, 0, height());
  else
    painter.drawLine(0, 0, width(), 0);*/

  // TODO: Draw values inside clip rect only.
  for (const double v : GetTicks()) {
    int p = ConvertValueToScreen(v);

    PaintTick(painter, p);

    auto label = GetLabelForValue(v);
    PaintLabel(painter, p, label);
  }

  if (is_vertical_) {
    for (const auto* line : plot_->lines()) {
      PaintCurrentValue(painter, *line);
    }
  }

  for (const auto& cursor : cursors_) {
    PaintCursorLabel(painter, cursor);
  }
}

void GraphAxis::PaintTick(QPainter& painter, int pos) const {
  if (is_vertical_) {
    painter.drawLine(0, pos, 3, pos);
  } else {
    painter.drawLine(pos, 0, pos, 4);
  }
}

void GraphAxis::PaintLabel(QPainter& painter,
                           int pos,
                           const QString& label) const {
  if (is_vertical_) {
    QRect bounds(kValueLabelIndent, pos, 0, 0);
    painter.drawText(
        bounds, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextDontClip, label);

  } else {
    QRect bounds(pos, 3, 0, 0);
    painter.drawText(bounds, Qt::AlignHCenter | Qt::AlignTop | Qt::TextDontClip,
                     label);
  }
}

void GraphAxis::PaintCurrentValue(QPainter& painter, const GraphLine& line) {
  if (!line.data_source()) {
    return;
  }

  double value = line.current_value();
  if (value == kGraphUnknownValue) {
    return;
  }

  auto rect = GetCurrentValueRect(value);

  const QColor fill = graph_->GetCurrentValueFill(line);
  painter.fillRect(rect, fill);
  if (fill != line.color()) {
    // A neutral badge still has to say whose value it is.
    painter.fillRect(
        QRect{rect.left(), rect.top(), kCurrentValueStripWidth, rect.height()},
        line.color());
  }

  rect.adjust(kValueLabelIndent, 0, 0, 0);

  auto label = line.data_source()->GetYAxisLabel(value);
  painter.setPen(Graph::ContrastTextColor(fill));
  painter.drawText(rect, Qt::AlignLeft | Qt::AlignVCenter, label);
}

const GraphCursor& GraphAxis::AddCursor(double position) {
  cursors_.push_back(GraphCursor(position, this));
  GraphCursor& cursor = cursors_.back();
  graph_->InvalidateCursor(cursor);
  if (is_vertical_) {
    graph_->UpdateVerticalAxisWidth();
  }
  return cursor;
}

void GraphAxis::DeleteCursor(const GraphCursor& cursor) {
  for (Cursors::iterator i = cursors_.begin(); i != cursors_.end(); ++i) {
    if (&*i == &cursor) {
      if (graph_->selected_cursor_ == &cursor) {
        graph_->SelectCursor(nullptr);
      }
      cursors_.erase(i);
      if (is_vertical_) {
        graph_->UpdateVerticalAxisWidth();
      }
      return;
    }
  }
  assert(false);
}

QRect GraphAxis::GetCursorLabelRect(const GraphCursor& cursor) const {
  assert(cursor.axis_ == this);
  assert(graph_);

  if (is_vertical_) {
    int y = ConvertValueToScreen(cursor.position_);
    return QRect(0, y - kLabelHeight / 2, width(), kLabelHeight);

  } else {
    const int x = ConvertValueToScreen(cursor.position_);
    const int label_width = std::max(
        graph_->vertical_cursor_label_width_,
        fontMetrics().horizontalAdvance(graph_->GetCursorLabel(cursor)) +
            kCursorLabelMargin);
    int left = x - label_width / 2 - 1;
    // The whole label of a cursor that is in sight is in sight too.
    if (x >= 0 && x < width() && label_width <= width()) {
      left = std::clamp(left, 0, width() - label_width);
    }
    return QRect(left, 0, label_width, height());
  }
}

int GraphAxis::GetLabelWidth() const {
  assert(is_vertical_);

  const QFontMetrics metrics = fontMetrics();
  int text_width = 0;
  const auto add_label = [&](const QString& label) {
    text_width = std::max(text_width, metrics.horizontalAdvance(label));
  };

  for (const double tick : GetTicks()) {
    add_label(GetLabelForValue(tick));
  }
  for (const GraphLine* line : plot_->lines()) {
    if (line->data_source() && line->current_value() != kGraphUnknownValue) {
      add_label(line->data_source()->GetYAxisLabel(line->current_value()));
    }
  }
  for (const GraphCursor& cursor : cursors_) {
    add_label(graph_->GetCursorLabel(cursor));
  }

  // A pixel stays free on the right.
  return kValueLabelIndent + text_width + 1;
}

double GraphAxis::ConvertScreenToValue(int pos) const {
  if (is_vertical_) {
    if (draw_rc.height() == 0) {
      return range_.low();
    }
    return range_.low() +
           (draw_rc.bottom() - pos) * range_.delta() / draw_rc.height();
  } else {
    if (width() == 0) {
      return range_.low();
    }
    return range_.low() +
           (pos - draw_rc.x()) * range_.delta() / draw_rc.width();
  }
}

int GraphAxis::ConvertValueToScreen(double value) const {
  if (is_vertical_) {
    if (range_.empty()) {
      return draw_rc.bottom();
    }
    return draw_rc.bottom() -
           ToPixels((value - range_.low()) * draw_rc.height() / range_.delta());
  } else {
    if (range_.empty()) {
      return draw_rc.x();
    }
    return draw_rc.x() +
           ToPixels((value - range_.low()) * draw_rc.width() / range_.delta());
  }
}

double GraphAxis::ConvertValueToScreenF(double value) const {
  if (range_.empty()) {
    // The middle of the pixel ConvertValueToScreen() returns.
    return ConvertValueToScreen(value) + 0.5;
  }
  // The edge the low bound is at: the bottom one, or the left one.
  const double origin =
      is_vertical_ ? draw_rc.y() + draw_rc.height() : draw_rc.x();
  const double size = is_vertical_ ? -draw_rc.height() : draw_rc.width();
  return origin + (value - range_.low()) * size / range_.delta();
}

QString GraphAxis::GetLabelForValue(double value) const {
  assert(graph_);

  if (is_vertical_) {
    GraphLine* line = plot_->primary_line();
    return line && line->data_source()
               ? line->data_source()->GetYAxisTickLabel(value, tick_step_)
               : QString();

  } else {
    return graph_->GetXAxisLabel(value);
  }
}

void GraphAxis::CalcDrawRect() {
  draw_rc = QRect(0, 0, width(), height());

  // Calculate step of axis and grid.
  double range = range_.delta();
  if (is_vertical_) {
    Inset(draw_rc, 0, Graph::kDrawingRectOffsetY, 0,
          Graph::kDrawingRectOffsetY);

    if (range_.kind() == GraphRange::LOGICAL) {
      tick_step_ = range;
    } else {
      tick_step_ = EstimateValueTickStep(draw_rc.height(), range,
                                         kMinVerticalTickDistance);
    }

  } else {
    Inset(draw_rc, Graph::kDrawingRectOffsetX + 1, 0,
          Graph::kDrawingRectOffsetX + 1, 0);

    if (range_.kind() == GraphRange::TIME) {
      const double scale = range > 0 ? draw_rc.width() / range : 0.0;
      tick_step_ = EstimateTimeTickStep(scale, fontMetrics());
    } else {
      tick_step_ = EstimateValueTickStep(draw_rc.width(), range,
                                         kMinHorizontalTickDistance);
    }
  }

  if (range_.kind() == GraphRange::LINEAR && !range_.empty() &&
      std::isfinite(range)) {
    tick_step_ = std::max(tick_step_, MinValueTickStep(range_));
  }
}

void GraphAxis::resizeEvent(QResizeEvent* e) {
  assert(graph_);

  CalcDrawRect();
  if (is_vertical_) {
    graph_->UpdateVerticalAxisWidth();
  }
  update();
}

void GraphAxis::changeEvent(QEvent* event) {
  QWidget::changeEvent(event);

  if (event->type() == QEvent::FontChange && graph_) {
    CalcDrawRect();
    if (is_vertical_) {
      graph_->UpdateVerticalAxisWidth();
    }
  }
}

void GraphAxis::mousePressEvent(QMouseEvent* event) {
  if (event->button() == Qt::RightButton) {
    suppress_next_context_menu_ = false;
    if (graph_->selected_cursor()) {
      graph_->DeleteCursor(*graph_->selected_cursor());
      suppress_next_context_menu_ = true;
      event->accept();
    } else {
      event->ignore();
    }
    return;
  }

  last_point_ = event->pos();
  // Set when the release of the button must not add a cursor.
  moved_ = true;

  if (graph_->selected_cursor_) {
    graph_->SelectCursor(nullptr);
    return;
  }

  const GraphCursor* cursor = GetCursorLabelAt(event->pos());
  if (cursor) {
    graph_->SelectCursor(cursor);
    return;
  }

  moved_ = false;
}

void GraphAxis::mouseMoveEvent(QMouseEvent* event) {
  assert(graph_);

  if (event->buttons() & Qt::LeftButton) {
    if (!is_vertical_) {
      moved_ = true;

      int dx = event->x() - last_point_.x();
      double dt = dx * range_.delta() / width();
      GraphRange range{LimitLowBound(range_, range_.low() - dt), range_.high(),
                       range_.kind()};
      graph_->AdjustTimeRange(range);
      SetRange(range);

      if (graph_->controller()) {
        graph_->controller()->OnGraphModified();
      }
    }

    last_point_ = event->pos();

  } else {
    if (graph_->selected_cursor_ && graph_->selected_cursor_->axis_ == this) {
      double position =
          ConvertScreenToValue(is_vertical_ ? event->y() : event->x());
      graph_->MoveCursor(*graph_->selected_cursor_, position);
      moved_ = true;
    }
  }
}

void GraphAxis::mouseReleaseEvent(QMouseEvent* event) {
  assert(graph_);

  if (event->button() != Qt::LeftButton) {
    return;
  }

  if (!moved_) {
    double position =
        ConvertScreenToValue(is_vertical_ ? event->y() : event->x());
    const GraphCursor& cursor = AddCursor(position);
    graph_->SelectCursor(&cursor);
  }
}

void GraphAxis::contextMenuEvent(QContextMenuEvent* event) {
  assert(graph_);

  if (event->reason() == QContextMenuEvent::Mouse &&
      graph_->selected_cursor()) {
    graph_->DeleteCursor(*graph_->selected_cursor());
    suppress_next_context_menu_ = false;
    event->accept();
    return;
  }

  if (suppress_next_context_menu_) {
    suppress_next_context_menu_ = false;
    event->accept();
    return;
  }

  QWidget::contextMenuEvent(event);
}

const GraphCursor* GraphAxis::GetCursorLabelAt(QPoint point) const {
  for (auto i = cursors_.begin(); i != cursors_.end(); ++i) {
    const GraphCursor& cursor = *i;
    auto rect = GetCursorLabelRect(cursor);
    if (rect.contains(point)) {
      return &cursor;
    }
  }

  return nullptr;
}

void GraphAxis::PaintCursorLabel(QPainter& painter, const GraphCursor& cursor) {
  auto color = &cursor == graph_->selected_cursor_
                   ? graph_->selected_cursor_color()
                   : graph_->cursor_color();

  auto rect = GetCursorLabelRect(cursor);
  painter.fillRect(rect, color);

  auto label = graph_->GetCursorLabel(cursor);
  painter.setPen(graph_->cursor_label_text_color(color));
  painter.drawText(rect, Qt::AlignHCenter | Qt::AlignVCenter, label);
}

QRect GraphAxis::GetCurrentValueRect(double value) const {
  assert(is_vertical_);
  assert(graph_);
  assert(value != kGraphUnknownValue);

  int y = ConvertValueToScreen(value);
  return QRect(0, y - kLabelHeight / 2, width(), kLabelHeight);
}

void GraphAxis::InvalidateCurrentValue(double value) {
  update(GetCurrentValueRect(value));
}

void GraphAxis::UpdateRange() {
  SetRange(GetRangeOfLines());
}

GraphRange GraphAxis::GetRangeOfLines() const {
  const GraphPlot::Lines& lines = plot_->lines();
  if (lines.empty()) {
    return range_;
  }

  double low = kGraphUnknownValue;
  double high = kGraphUnknownValue;
  bool logical = false;

  auto i = lines.begin();
  const GraphLine& line = **i;
  low = line.vertical_range().low();
  high = line.vertical_range().high();
  logical = line.vertical_range().kind() == GraphRange::LOGICAL;

  ++i;
  for (; i != lines.end(); ++i) {
    const GraphLine& line = **i;
    const GraphRange& line_range = line.vertical_range();

    logical &= line_range.kind() == GraphRange::LOGICAL;

    if (line_range.low() != kGraphUnknownValue) {
      if (low == kGraphUnknownValue || line_range.low() < low) {
        low = line_range.low();
      }
    }

    if (line_range.high() != kGraphUnknownValue) {
      if (high == kGraphUnknownValue || line_range.high() > high) {
        high = line_range.high();
      }
    }
  }

  // No line has a range yet.
  logical &= low != kGraphUnknownValue || high != kGraphUnknownValue;

  return logical ? GraphRange::Logical() : WidenRange(GraphRange(low, high));
}

void GraphAxis::SetRange(const GraphRange& range) {
  if (range_ == range) {
    return;
  }

  auto adjusted_range = range;
  if (!is_vertical_) {
    graph_->AdjustTimeRange(adjusted_range);
  }

  if (range_ == adjusted_range) {
    return;
  }

  range_ = adjusted_range;

  // Update tick step.
  CalcDrawRect();

  if (is_vertical_) {
    // TODO: Don't use pane.
    plot_->update();
    update();
    graph_->UpdateVerticalAxisWidth();
  }

  if (!time_fit_updating_) {
    time_fit_ = false;
  }

  emit rangeChanged(adjusted_range);
}

void GraphAxis::InvalidateCursor(const GraphCursor& cursor) {
  update(GetCursorLabelRect(cursor));
}

void GraphAxis::Fit() {
  if (!graph_) {
    return;
  }

  auto range = this->range();
  if (range.empty()) {
    return;
  }

  if (time_fit_ && !scroll_range_.empty()) {
    range = scroll_range_.high_subrange(range.delta());
  }

  QScopedValueRollback<bool> updating(time_fit_updating_, true);
  SetRange(range);
}

void GraphAxis::SetTimeFit(bool time_fit) {
  if (time_fit_ == time_fit) {
    return;
  }

  time_fit_ = time_fit;

  if (time_fit_) {
    Fit();
  }
}

void GraphAxis::SetScrollRange(const GraphRange& range) {
  if (range == scroll_range_) {
    return;
  }

  scroll_range_ = range;

  if (time_fit_) {
    Fit();
  }

  emit scrollRangeChanged(range);
}

}  // namespace views
