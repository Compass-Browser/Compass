// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/sidebar/split_layout.h"

#include "compass/browser/sidebar/space_model.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace compass {
namespace {

using Layout = SidebarNode::SplitLayout;
using ::testing::DoubleNear;
using ::testing::ElementsAre;
using ::testing::IsEmpty;

class SplitLayoutTest : public testing::Test {
 protected:
  SidebarNode* Tab(const char* host) {
    return model_.AddTab(model_.today_root(),
                         model_.today_root()->children().size(),
                         GURL(std::string("https://") + host + ".test/"),
                         u"tab");
  }

  // A split of |panes| tabs.
  SidebarNode* Split(size_t panes) {
    SidebarNode* split = model_.Split(Tab("a"), Tab("b"));
    while (split->children().size() < panes) {
      model_.Split(split, Tab("c"));
    }
    return split;
  }

  SpaceModel model_;
};

TEST_F(SplitLayoutTest, NewSplitsAreSideBySideAndEven) {
  SidebarNode* split = Split(3);
  EXPECT_EQ(split->split_layout(), Layout::kSideBySide);
  EXPECT_THAT(split->split_shares(), IsEmpty());
  EXPECT_THAT(GetSplitFractions(*split),
              ElementsAre(DoubleNear(1.0 / 3, 1e-9), DoubleNear(1.0 / 3, 1e-9),
                          DoubleNear(1.0 / 3, 1e-9)));
}

TEST_F(SplitLayoutTest, SharesFollowTheLayout) {
  SidebarNode* split = Split(2);
  model_.SetSplitLayout(split, Layout::kStacked, {70, 30});
  EXPECT_EQ(GetSplitLayout(*split), Layout::kStacked);
  EXPECT_THAT(GetSplitFractions(*split),
              ElementsAre(DoubleNear(0.7, 1e-9), DoubleNear(0.3, 1e-9)));

  // Scaled to add up to 100.
  model_.SetSplitLayout(split, Layout::kSideBySide, {1, 3});
  EXPECT_THAT(split->split_shares(), ElementsAre(25, 75));
}

TEST_F(SplitLayoutTest, BadSharesMeanEqualSizes) {
  SidebarNode* split = Split(2);
  model_.SetSplitLayout(split, Layout::kSideBySide, {95, 5});
  EXPECT_THAT(split->split_shares(), IsEmpty());
  model_.SetSplitLayout(split, Layout::kSideBySide, {50, -50});
  EXPECT_THAT(split->split_shares(), IsEmpty());
  model_.SetSplitLayout(split, Layout::kSideBySide, {100});
  EXPECT_THAT(split->split_shares(), IsEmpty());
  model_.SetSplitLayout(split, Layout::kGrid, {50, 50, 50});
  EXPECT_THAT(split->split_shares(), IsEmpty());
}

TEST_F(SplitLayoutTest, SharesThatDontFitThePanesAreIgnoredNotLost) {
  SidebarNode* split = Split(2);
  model_.SetSplitLayout(split, Layout::kSideBySide, {60, 40});

  SidebarNode* third = Tab("c");
  model_.Split(split, third);
  EXPECT_THAT(split->split_shares(), ElementsAre(60, 40));
  EXPECT_THAT(GetSplitFractions(*split),
              ElementsAre(DoubleNear(1.0 / 3, 1e-9), DoubleNear(1.0 / 3, 1e-9),
                          DoubleNear(1.0 / 3, 1e-9)));

  model_.Remove(third);
  EXPECT_THAT(GetSplitFractions(*split),
              ElementsAre(DoubleNear(0.6, 1e-9), DoubleNear(0.4, 1e-9)));
}

TEST_F(SplitLayoutTest, GridsHaveAColumnAndARow) {
  SidebarNode* split = Split(4);
  model_.SetSplitLayout(split, Layout::kGrid, {40, 65});
  EXPECT_EQ(GetSplitLayout(*split), Layout::kGrid);
  EXPECT_THAT(GetSplitFractions(*split),
              ElementsAre(DoubleNear(0.4, 1e-9), DoubleNear(0.65, 1e-9)));
  // Three panes: still a grid, the third across the bottom.
  model_.Remove(split->children()[3].get());
  EXPECT_EQ(GetSplitLayout(*split), Layout::kGrid);
}

TEST_F(SplitLayoutTest, AGridOfTwoShowsSideBySide) {
  SidebarNode* split = Split(3);
  model_.SetSplitLayout(split, Layout::kGrid, {40, 65});
  model_.Remove(split->children()[2].get());
  EXPECT_EQ(split->split_layout(), Layout::kGrid);
  EXPECT_EQ(GetSplitLayout(*split), Layout::kSideBySide);
  EXPECT_THAT(GetSplitFractions(*split),
              ElementsAre(DoubleNear(0.5, 1e-9), DoubleNear(0.5, 1e-9)));
}

TEST_F(SplitLayoutTest, ReorderingPanesKeepsTheSizes) {
  SidebarNode* split = Split(2);
  model_.SetSplitLayout(split, Layout::kStacked, {70, 30});
  model_.Move(split->children()[1].get(), split, 0);
  EXPECT_EQ(split->split_layout(), Layout::kStacked);
  EXPECT_THAT(split->split_shares(), ElementsAre(70, 30));
}

TEST_F(SplitLayoutTest, SharesFromFractionsAreRoundedToATenth) {
  EXPECT_THAT(SplitSharesFromFractions({1.0 / 3, 2.0 / 3}),
              ElementsAre(33.3, 66.7));
}

}  // namespace
}  // namespace compass
