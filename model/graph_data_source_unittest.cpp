#include "graph_qt/model/graph_data_source.h"

#include <gtest/gtest.h>

namespace views {
namespace {

TEST(GetTickDecimalsTest, WholeStepsNeedNone) {
  EXPECT_EQ(GetTickDecimals(1), 0);
  EXPECT_EQ(GetTickDecimals(2), 0);
  EXPECT_EQ(GetTickDecimals(50), 0);
}

TEST(GetTickDecimalsTest, FractionalStepsNeedTheirOwnDigits) {
  EXPECT_EQ(GetTickDecimals(0.5), 1);
  EXPECT_EQ(GetTickDecimals(0.2), 1);
  EXPECT_EQ(GetTickDecimals(0.01), 2);
  // The frequency trend's grid: two decimals printed «50.01, 50.01, 50.00».
  EXPECT_EQ(GetTickDecimals(0.005), 3);
}

TEST(GetTickDecimalsTest, ADegenerateStepNeedsNone) {
  EXPECT_EQ(GetTickDecimals(0), 0);
  EXPECT_EQ(GetTickDecimals(-1), 0);
}

}  // namespace
}  // namespace views
