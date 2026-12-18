// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/picture_in_picture/pip_placement.h"

#include "testing/gtest/include/gtest/gtest.h"

namespace compass {
namespace {

// Bottom right as upstream, or bottom left, the same margin from the edges.
TEST(PipPlacementTest, BottomCornerAwayFromTheSidebar) {
  const gfx::Rect work_area(0, 25, 1000, 800);
  const gfx::Size size(200, 100);
  // Room 800 by 700: a margin of 15.
  EXPECT_EQ(PipDefaultOrigin(work_area, size, /*on_left=*/false),
            gfx::Point(785, 710));
  EXPECT_EQ(PipDefaultOrigin(work_area, size, /*on_left=*/true),
            gfx::Point(15, 710));
}

// A second display to the left of the main one: the corner of its own work
// area.
TEST(PipPlacementTest, DisplayAwayFromTheOrigin) {
  const gfx::Rect work_area(-1000, 0, 1000, 800);
  const gfx::Size size(200, 100);
  EXPECT_EQ(PipDefaultOrigin(work_area, size, /*on_left=*/true),
            gfx::Point(-985, 685));
  EXPECT_EQ(PipDefaultOrigin(work_area, size, /*on_left=*/false),
            gfx::Point(-215, 685));
}

TEST(PipPlacementTest, NoOpenerStartsOnTheRight) {
  EXPECT_FALSE(PipStartsOnLeft(nullptr));
}

}  // namespace
}  // namespace compass
