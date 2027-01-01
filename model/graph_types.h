#pragma once

#include <limits>

namespace views {

using GraphValue = double;

const GraphValue kGraphUnknownValue = std::numeric_limits<GraphValue>::min();

// A point whose `x` or `y` is not a finite number is not drawn, and the line is
// broken there.
struct GraphPoint {
  GraphPoint() = default;
  GraphPoint(GraphValue x, GraphValue y) : x(x), y(y) {}

  bool operator==(const GraphPoint& other) const = default;

  GraphValue x = 0.0;
  GraphValue y = 0.0;
  // The line from this point to the next one is solid; dotted if not good.
  bool good = false;
  // Nothing is known from this point to the next one: no line is drawn, and a
  // hollow dot marks where the known part ends.
  bool gap = false;
};

}  // namespace views
