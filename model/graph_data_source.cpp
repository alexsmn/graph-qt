#include "graph_qt/model/graph_data_source.h"

#include "graph_qt/model/graph_types.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace views {

GraphDataSource::GraphDataSource() = default;

GraphDataSource::~GraphDataSource() {
  assert(!observer_);
}

GraphRange GraphDataSource::CalculateAutoRange(double x1, double x2) {
  auto point_enum = EnumPoints(x1, x2, true, false);
  if (!point_enum) {
    return GraphRange();
  }

  double low = std::numeric_limits<double>::infinity();
  double high = -low;

  GraphPoint point;
  while (point_enum->EnumNext(point)) {
    // A point without a value has no place on the axis.
    if (std::isfinite(point.y)) {
      low = std::min(low, point.y);
      high = std::max(high, point.y);
    }
  }

  return low <= high ? GraphRange(low, high) : GraphRange();
}

QString GraphDataSource::GetYAxisLabel(double value) const {
  return QString::number(value);
}

QString GraphDataSource::GetYAxisTickLabel(double value,
                                           double /*tick_step*/) const {
  return GetYAxisLabel(value);
}

int GetTickDecimals(double tick_step) {
  // The fewest decimals in which every multiple of `tick_step` is exact.
  if (!(tick_step > 0)) {
    return 0;
  }
  constexpr int kMaxDecimals = 9;
  double scaled = tick_step;
  for (int decimals = 0; decimals < kMaxDecimals; ++decimals) {
    if (std::abs(scaled - std::round(scaled)) <= 1e-6 * scaled) {
      return decimals;
    }
    scaled *= 10.0;
  }
  return kMaxDecimals;
}

}  // namespace views
