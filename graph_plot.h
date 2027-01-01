#pragma once

#include "graph_qt/model/graph_range.h"
#include "graph_qt/model/graph_types.h"

#include <QWidget>
#include <list>
#include <vector>

namespace views {

class Graph;
class GraphAxis;
class GraphCursor;
class GraphDataSource;
class GraphLine;
class GraphPane;
class GraphWidget;

class GraphPlot : public QWidget {
 public:
  GraphPlot();
  ~GraphPlot() override;

  void Init(Graph* graph,
            GraphPane* pane,
            GraphAxis* horizontal_axis,
            GraphAxis* vertical_axis);

  Graph& graph() const {
    assert(graph_);
    return *graph_;
  }
  GraphPane& pane() const {
    assert(pane_);
    return *pane_;
  }

  // Axises.
  GraphAxis& horizontal_axis() {
    assert(horizontal_axis_);
    return *horizontal_axis_;
  }

  GraphAxis& vertical_axis() {
    assert(vertical_axis_);
    return *vertical_axis_;
  }

  // Lines.
  using Lines = std::list<GraphLine*>;
  const Lines& lines() const { return lines_; }
  GraphLine* primary_line() const {
    return lines_.empty() ? nullptr : lines_.front();
  }
  GraphLine* AddLine();
  GraphLine* AddLine(GraphDataSource& data_source);
  void AddLine(GraphLine& line);
  // Fits the scale to the lines that are left, if it was fitted to the lines
  // before.
  void DeleteLine(GraphLine& line);
  void DeleteAllLines();

  // Zooming.
  bool zooming() const { return zooming_; }
  void set_zooming(bool zooming) { zooming_ = zooming; }

  // Cursors.
  using Cursors = std::list<GraphCursor>;
  void InvalidateCursor(const GraphCursor& cursor);

  // Focusing.
  void SetFocusPoint(const GraphPoint& point, GraphLine* line);
  void InvalidateFocusPoint();

  // Widgets.
  using Widgets = std::list<GraphWidget*>;
  const Widgets& widgets() const { return widgets_; }
  void AddWidget(GraphWidget& widget);
  void RemoveWidget(GraphWidget& widget);

  // View
  void paintEvent(QPaintEvent* e) override;
  void mousePressEvent(QMouseEvent* e) override;
  void mouseReleaseEvent(QMouseEvent* e) override;
  void mouseMoveEvent(QMouseEvent* e) override;
  void leaveEvent(QEvent* e) override;
  /*virtual bool IsFocusable() const override { return true; }
  virtual bool GetTooltipText(const gfx::Point& point,
                              std::u16string* tooltip) const override;*/

 protected:
  // QWidget
  bool event(QEvent* event) override;

 private:
  enum State { STATE_MOUSE_DOWN, STATE_IDLE, STATE_PANNING, STATE_ZOOMING };

  // Deletes `line` and leaves the scale as it is.
  void RemoveLine(GraphLine& line);

  void PaintHorizontalGrid(QPainter& painter);
  void PaintVerticalGrid(QPainter& painter);
  void PaintZoomRect(QPainter& painter);
  void PaintCursor(QPainter& painter, const GraphCursor& cursor);

  Graph* graph_;
  GraphPane* pane_;
  GraphAxis* horizontal_axis_;
  GraphAxis* vertical_axis_;

  Lines lines_;

  Widgets widgets_;

  State state_;
  QPoint down_point_;  // point on button down
  QPoint last_point_;  // point on mouse move

  bool zooming_;

  GraphLine* focus_line_;
  GraphPoint focus_point_;
  QString focus_tooltip_;
};

}  // namespace views
