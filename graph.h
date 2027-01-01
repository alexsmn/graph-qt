#pragma once

#include "graph_qt/model/graph_range.h"

#include <QFrame>
#include <QPen>
#include <cmath>
#include <deque>
#include <list>
#include <memory>
#include <string>

class QScrollBar;
class QSplitter;
class QVBoxLayout;

namespace views {

class GraphAxis;
class GraphCursor;
class GraphLine;
class GraphPane;
class HorizontalScrollBarController;

class Graph : public QFrame {
 public:
  using Panes = std::list<GraphPane*>;

  class Controller {
   public:
    virtual ~Controller() = default;
    virtual void OnGraphModified() {}
    virtual void OnGraphSelectPane() {}
    virtual void OnGraphPannedHorizontally() {}
    virtual void OnLineItemChanged(GraphLine& line) {}
    virtual void OnSelectedCursorChanged() {}
    virtual void OnGraphActivated() {}
  };

  explicit Graph(QWidget* parent = nullptr);
  ~Graph() override;

  Controller* controller() const { return controller_; }
  void set_controller(Controller* controller) { controller_ = controller; }

  const Panes& panes() const { return panes_; }

  GraphPane* selected_pane() const { return selected_pane_; }
  void SelectPane(GraphPane* pane);

  GraphAxis& horizontal_axis() { return *horizontal_axis_; }
  const GraphAxis& horizontal_axis() const { return *horizontal_axis_; }

  bool horizontal_scroll_bar_visible() const;
  void SetHorizontalScrollBarVisible(bool visible);

  void Zoom(GraphPane& pane,
            const GraphRange& horizontal_range,
            const GraphRange& vertical_range);

  // Panes.
  GraphPane* AddPane();
  void AddPane(GraphPane& pane);
  void DeletePane(GraphPane& pane);
  void DeleteAllPanes();
  GraphPane* GetNextPane(GraphPane* pane) const;
  GraphPane* GetPrevPane(GraphPane* pane) const;

  // Cursors.
  GraphCursor* selected_cursor() const { return selected_cursor_; }
  void MoveCursor(const GraphCursor& cursor, double position);
  void SelectCursor(const GraphCursor* cursor);
  void DeleteCursor(const GraphCursor& cursor);

  virtual QString GetCursorLabel(const GraphCursor& cursor) const;

  // Get horizontal label string. Shall be called only in scope of DrawYAxis().
  virtual QString GetXAxisLabel(double value) const;

  QColor background_color() const;
  QColor text_color() const;
  QPen grid_pen() const;
  QColor cursor_color() const;
  QColor selected_cursor_color() const;
  QColor cursor_label_text_color(const QColor& background) const;

  // The fill of the badge on the vertical axis that reads out `line`'s current
  // value. The default is the line's own colour, a solid badge per series. A
  // host whose series colours must not compete with alarm colour returns a
  // neutral fill instead; the axis then keeps the series' identity with a
  // narrow strip of the line colour at the badge's leading edge, and picks the
  // label colour for the fill.
  virtual QColor GetCurrentValueFill(const GraphLine& line) const;

  static QColor ContrastTextColor(const QColor& background);

  // View
  /*virtual bool IsFocusable() const { return true; }
  virtual void RequestFocus();*/

  // The least width of a cursor's label on the horizontal axis. A longer label
  // is as wide as its text.
  int vertical_cursor_label_width_ = 70;

  // The least width of the vertical axes. All are wider when a label needs it.
  static const int kVerticalAxisWidth = 50;
  static const int kHorizontalAxisHeight = 22;
  static const int kHorizontalScrollBarHeight = 20;

  // Offsets from graph area.
  static const int kDrawingRectOffsetX = 10;
  static const int kDrawingRectOffsetY = 7;

 protected:
  void AdjustTimeRange(GraphRange& range) const;

  // QWidget
  bool eventFilter(QObject* object, QEvent* event) override;
  void mousePressEvent(QMouseEvent* e) override;

 private:
  struct ZoomingHistoryItem {
    GraphRange horizontal_range_;
    // If |pane_| is NULL then this pane was removed. Only horizontal range
    // needs to be restored.
    GraphPane* pane_ = nullptr;
    bool pane_auto_range_ = false;
    GraphRange pane_range_;
  };

  using ZoomingHistory = std::deque<ZoomingHistoryItem>;

  void InvalidateCursor(const GraphCursor& cursor);
  // Tells the controller about a press of a mouse button, once for each.
  void NotifyActivated(const QMouseEvent& event);
  void InstallActivationFilter(QWidget& widget);

  void OnHorizontalAxisRangeChanged();
  GraphRange GetTotalHorizontalRange() const;

  void UpdateVerticalAutoRanges();

  // Makes the vertical axes, which have one width, wide enough for their
  // labels.
  void UpdateVerticalAxisWidth();

  // FocusChangeListener
  // virtual void OnFocusChanged(View* focused_before, View* focused_now);

  QSplitter* splitter_ = nullptr;
  // Holds the horizontal axis and the scroll bar.
  QVBoxLayout* bottom_layout_ = nullptr;

  int vertical_axis_width_ = kVerticalAxisWidth;

  Panes panes_;

  GraphCursor* selected_cursor_ = nullptr;
  GraphPane* selected_pane_ = nullptr;

  ZoomingHistory zooming_history_;

  Controller* controller_ = nullptr;

  GraphAxis* horizontal_axis_ = nullptr;

  std::unique_ptr<HorizontalScrollBarController>
      horizontal_scroll_bar_controller_;

  // The time of the last press reported to the controller.
  quint64 last_activation_timestamp_ = 0;

  // TODO: Remove friends.
  friend class GraphAxis;
  friend class GraphLine;
  friend class GraphPane;
  friend class GraphPlot;
};

}  // namespace views
