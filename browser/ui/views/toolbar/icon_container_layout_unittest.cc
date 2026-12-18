// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/views/toolbar/icon_container_layout.h"

#include <array>
#include <memory>

#include "testing/gtest/include/gtest/gtest.h"
#include "ui/views/test/test_views.h"
#include "ui/views/view.h"
#include "ui/views/view_class_properties.h"

namespace compass {
namespace {

// Five 20x20 icons, 4 apart, as a container's FlexLayout gives them.
class IconContainerLayoutTest : public testing::Test {
 protected:
  void SetUp() override {
    host_ = std::make_unique<views::View>();
    layout_ = host_->SetLayoutManager(std::make_unique<IconContainerLayout>());
    // As upstream's toolbar containers: margins that collapse, not at the
    // ends.
    layout_->SetCollapseMargins(true)
        .SetIgnoreDefaultMainAxisMargins(true)
        .SetDefault(views::kMarginsKey, gfx::Insets::VH(0, 4));
    for (int i = 0; i < 5; ++i) {
      icons_[i] = host_->AddChildView(
          std::make_unique<views::StaticSizedView>(gfx::Size(20, 20)));
    }
  }

  void LayOut(int width) {
    host_->SetSize(host_->GetPreferredSize(views::SizeBounds(width, {})));
    host_->DeprecatedLayoutImmediately();
  }

  std::unique_ptr<views::View> host_;
  raw_ptr<IconContainerLayout> layout_ = nullptr;
  std::array<raw_ptr<views::View>, 5> icons_ = {};
};

// One line: 5 * 20 + 4 * 4 = 116 wide.
TEST_F(IconContainerLayoutTest, FitsOnOneLine) {
  host_->SetProperty(kWrapsIconsKey, true);
  LayOut(116);
  EXPECT_EQ(host_->size(), gfx::Size(116, 20));
  EXPECT_EQ(icons_[0]->bounds(), gfx::Rect(0, 0, 20, 20));
  EXPECT_EQ(icons_[4]->bounds(), gfx::Rect(96, 0, 20, 20));
}

// Narrower, three icons a line (68 wide): the second line holds the last
// two, at the trailing edge, 4 below.
TEST_F(IconContainerLayoutTest, WrapsWhatDoesNotFit) {
  host_->SetProperty(kWrapsIconsKey, true);
  LayOut(90);
  EXPECT_EQ(host_->size(), gfx::Size(68, 44));
  EXPECT_EQ(icons_[0]->bounds(), gfx::Rect(0, 0, 20, 20));
  EXPECT_EQ(icons_[2]->bounds(), gfx::Rect(48, 0, 20, 20));
  EXPECT_EQ(icons_[3]->bounds(), gfx::Rect(24, 24, 20, 20));
  EXPECT_EQ(icons_[4]->bounds(), gfx::Rect(48, 24, 20, 20));
  for (views::View* icon : icons_) {
    EXPECT_TRUE(icon->GetVisible());
  }
}

// An icon taken out of the layout (hidden) leaves no hole.
TEST_F(IconContainerLayoutTest, SkipsHiddenIcons) {
  host_->SetProperty(kWrapsIconsKey, true);
  icons_[1]->SetVisible(false);
  LayOut(68);
  EXPECT_EQ(icons_[2]->bounds(), gfx::Rect(24, 0, 20, 20));
  EXPECT_EQ(icons_[3]->bounds(), gfx::Rect(48, 0, 20, 20));
  EXPECT_EQ(icons_[4]->bounds(), gfx::Rect(48, 24, 20, 20));
}

// Without the property it's upstream's FlexLayout: one line.
TEST_F(IconContainerLayoutTest, OneLineWithoutTheProperty) {
  LayOut(90);
  EXPECT_EQ(host_->height(), 20);
}

}  // namespace
}  // namespace compass
