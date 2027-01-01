#pragma once

#include "graph_qt/graph_cursor.h"
#include "graph_qt/model/graph_range.h"

#include <QWidget>

#include <limits>
#include <list>
#include <vector>

namespace views {

class Graph;
class GraphLine;
class GraphPlot;

class GraphAxis : public QWidget {
  Q_OBJECT

 public:
  explicit GraphAxis(QWidget* parent = nullptr);
  ~GraphAxis() override;

  void Init(Graph* graph, GraphPlot* plot, bool is_vertical);

  // The plot is null for horizontal axis.
  GraphPlot* plot() const { return plot_; }

  bool is_vertical() const { return is_vertical_; }

  // Ranges.
  const GraphRange& range() const { return range_; }
  void SetRange(const GraphRange& range);
  // Takes the range of the lines. Around a single value it is a tenth of the
  // value wider on each side.
  void UpdateRange();

  // Time fit.
  bool time_fit() const { return time_fit_; }
  void SetTimeFit(bool time_fit);
  void Fit();

  const GraphRange& scroll_range() const { return scroll_range_; }
  void SetScrollRange(const GraphRange& range);

  // Conversion.
  double ConvertScreenToValue(int pos) const;
  // The pixel that shows `value`.
  int ConvertValueToScreen(double value) const;
  // Where `value` is exactly, for antialiased drawing. The pixel p covers the
  // coordinates from p to p + 1.
  double ConvertValueToScreenF(double value) const;

  double tick_step() const { return tick_step_; }
  void GetTickValues(double& first_value, double& last_value) const;

  // A list, because Graph::selected_cursor() and callers of AddCursor() keep
  // pointers to the elements while other cursors come and go.
  using Cursors = std::list<GraphCursor>;
  const Cursors& cursors() const { return cursors_; }
  const GraphCursor& AddCursor(double position);
  void DeleteCursor(const GraphCursor& cursor);
  void InvalidateCursor(const GraphCursor& cursor);

  // View
  void mousePressEvent(QMouseEvent* event) override;
  void mouseMoveEvent(QMouseEvent* event) override;
  void mouseReleaseEvent(QMouseEvent* event) override;
  void paintEvent(QPaintEvent* e) override;
  void resizeEvent(QResizeEvent* e) override;
  void contextMenuEvent(QContextMenuEvent* event) override;

 protected:
  // QWidget
  void changeEvent(QEvent* event) override;

 signals:
  void rangeChanged(const GraphRange& range);
  void scrollRangeChanged(const GraphRange& range);

 private:
  friend class Graph;
  friend class GraphLine;
  friend class GraphPlot;

  int GetSize() const;

  // The values of the ticks, in ascending order. The first can be before the
  // visible part of the axis.
  std::vector<double> GetTicks() const;

  QString GetLabelForValue(double value) const;

  // The range UpdateRange() sets. The present one if there are no lines.
  GraphRange GetRangeOfLines() const;

  // The width that the labels of a vertical axis need.
  int GetLabelWidth() const;

  void PaintTick(QPainter& painter, int pos) const;
  void PaintLabel(QPainter& painter, int pos, const QString& label) const;

  QRect GetCursorLabelRect(const GraphCursor& cursor) const;
  const GraphCursor* GetCursorLabelAt(QPoint point) const;
  void PaintCursorLabel(QPainter& painter, const GraphCursor& cursor);

  QRect GetCurrentValueRect(double value) const;
  void InvalidateCurrentValue(double value);
  void PaintCurrentValue(QPainter& painter, const GraphLine& line);

  void CalcDrawRect();

  Graph* graph_ = nullptr;
  // The `plot` is null for the horizontal axis.
  GraphPlot* plot_ = nullptr;
  bool is_vertical_ = false;

  GraphRange range_;
  GraphRange scroll_range_;

  double tick_step_ = 0.0;

  Cursors cursors_;

  bool moved_ = false;
  QPoint down_point_;  // point on button down
  QPoint last_point_;  // point on mouse move

  QRect draw_rc;

  double panning_range_max_ = std::numeric_limits<double>::max();

  bool suppress_next_context_menu_ = false;

  bool time_fit_ = true;
  bool time_fit_updating_ = false;
};

// The value-axis grid step for a range `delta` wide drawn over `area_sy`
// pixels: the smallest of 1, 2 and 5 times a power of ten whose ticks are at
// least `min` pixels apart.
double EstimateValueTickStep(int area_sy, double delta, int min);

// The label of a time-axis tick at `val` (seconds since the epoch) on a grid
// of `tick_step` seconds: a local clock time, or the date for a tick that
// starts a day. On a grid of months or years, the month or the year.
QString GetTimeAxisLabel(double val, double tick_step);

// The label of a time cursor at `val`: the date and the clock time, at the
// precision `tick_step` calls for.
QString GetTimeCursorLabel(double val, double tick_step);

// The first tick at or before `val` on a grid of `tick_step` seconds. Steps of
// a minute and longer are aligned to local time. Steps of 7 days, of a multiple
// of 30 days and of a multiple of 365 days stand for weeks, which start on
// Monday, and for calendar months and years.
double AlignTimeTick(double val, double tick_step);

}  // namespace views
