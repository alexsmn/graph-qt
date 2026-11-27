#pragma once

#include "graph_qt/model/graph_range.h"

#include <QString>
#include <memory>

namespace views {

struct GraphPoint;

class PointEnumerator {
 public:
  virtual ~PointEnumerator() = default;

  virtual size_t GetCount() const = 0;

  virtual bool EnumNext(GraphPoint& value) = 0;
};

class GraphDataSource {
 public:
  class Observer {
   public:
    virtual ~Observer() = default;
    virtual void OnDataSourceHistoryChanged() {}
    virtual void OnDataSourceCurrentValueChanged() {}
    virtual void OnDataSourceItemChanged() {}
    virtual void OnDataSourceDeleted() {}
  };

  GraphDataSource();
  virtual ~GraphDataSource();

  void SetObserver(Observer* observer) { observer_ = observer; }

  virtual double GetCurrentValue() const { return kGraphUnknownValue; };

  virtual std::unique_ptr<PointEnumerator> EnumPoints(
      double from,
      double to,
      bool include_left_bound,
      bool include_right_bound) = 0;

  virtual QString GetYAxisLabel(double value) const;

  // The label of a value-axis tick at `value` on a grid of `tick_step`. It
  // must show as many decimals as the step needs, or neighbouring ticks read
  // the same («50.01, 50.01, 50.00» on a 0.005 grid). The default is
  // GetYAxisLabel(), whose shortest round-trip form already does.
  virtual QString GetYAxisTickLabel(double value, double tick_step) const;

  // Must be O(1).
  virtual GraphRange GetHorizontalRange() const { return GraphRange{}; }

  // Must be O(1).
  virtual GraphRange GetVerticalRange() const { return GraphRange{}; }

  GraphRange CalculateAutoRange(double x1, double x2);

  // Limits.
  double limit_lo_ = kGraphUnknownValue;
  double limit_hi_ = kGraphUnknownValue;
  double limit_lolo_ = kGraphUnknownValue;
  double limit_hihi_ = kGraphUnknownValue;

 protected:
  Observer* observer_ = nullptr;

 private:
  double current_value_ = kGraphUnknownValue;
};

// The fewest decimals in which every multiple of `tick_step` is written
// exactly: 0 for 2, 1 for 0.5, 3 for 0.005. At most 9.
int GetTickDecimals(double tick_step);

}  // namespace views
