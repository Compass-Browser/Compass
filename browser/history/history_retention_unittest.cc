// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/history/history_retention.h"

#include "base/time/time.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace compass::history {
namespace {

TEST(HistoryRetentionTest, KeepDaysChoices) {
  EXPECT_TRUE(IsValidKeepDays(90));
  EXPECT_TRUE(IsValidKeepDays(365));
  EXPECT_TRUE(IsValidKeepDays(0));
  EXPECT_FALSE(IsValidKeepDays(30));
  EXPECT_FALSE(IsValidKeepDays(-1));
}

TEST(HistoryRetentionTest, ExpireThresholds) {
  EXPECT_EQ(ExpireThresholdForKeepDays(90), base::Days(90));
  EXPECT_EQ(ExpireThresholdForKeepDays(365), base::Days(365));
  // Forever: older than anything history holds, still a plain date.
  const base::TimeDelta forever = ExpireThresholdForKeepDays(0);
  EXPECT_GT(forever, base::Days(365 * 100));
  EXPECT_FALSE((base::Time::Now() - forever).is_min());
  EXPECT_GT(base::Time::Now() - forever, base::Time());
  // Anything else is upstream's.
  EXPECT_EQ(ExpireThresholdForKeepDays(12), base::Days(90));
}

}  // namespace
}  // namespace compass::history
