// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/sidebar/pin_toggle.h"

#include <string>

#include "base/strings/utf_string_conversions.h"
#include "compass/browser/sidebar/sidebar_node.h"
#include "compass/browser/sidebar/space_model.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace compass {
namespace {

SidebarNode* Tab(SpaceModel& model, SidebarNode* parent, const char* title) {
  return model.AddTab(parent, parent->children().size(),
                      GURL(std::string("https://") + title + ".test/"),
                      base::UTF8ToUTF16(title));
}

// Pins to the end of Pinned, unpins to the top of Today.
TEST(PinToggleTest, PinsAndUnpins) {
  SpaceModel model;
  Tab(model, model.pinned_root(), "mail");
  Tab(model, model.today_root(), "news");
  SidebarNode* docs = Tab(model, model.today_root(), "docs");

  EXPECT_TRUE(TogglePinned(model, docs));
  EXPECT_EQ(model.pinned_root()->children().back().get(), docs);
  EXPECT_EQ(model.today_root()->children().size(), 1u);

  EXPECT_TRUE(TogglePinned(model, docs));
  EXPECT_EQ(model.today_root()->children().front().get(), docs);
  EXPECT_EQ(model.pinned_root()->children().size(), 1u);
}

// A pane pins its split, which unpins whole too.
TEST(PinToggleTest, APanePinsItsSplit) {
  SpaceModel model;
  SidebarNode* left = Tab(model, model.today_root(), "left");
  SidebarNode* split = model.Split(left, Tab(model, model.today_root(), "right"));
  ASSERT_EQ(left->parent(), split);

  EXPECT_TRUE(TogglePinned(model, left));
  EXPECT_EQ(split->parent(), model.pinned_root());
  EXPECT_EQ(left->parent(), split);

  EXPECT_TRUE(TogglePinned(model, left));
  EXPECT_EQ(split->parent(), model.today_root());
}

// An entry in a pinned folder unpins to Today.
TEST(PinToggleTest, UnpinsFromAFolder) {
  SpaceModel model;
  SidebarNode* work = model.AddFolder(model.pinned_root(), 0, u"Work");
  SidebarNode* spec = Tab(model, work, "spec");
  EXPECT_TRUE(TogglePinned(model, spec));
  EXPECT_EQ(spec->parent(), model.today_root());
  EXPECT_TRUE(work->children().empty());
}

// Favorites stay; a space without Pinned (incognito) doesn't pin.
TEST(PinToggleTest, FavoritesAndIncognitoStay) {
  SpaceModel favorites(SpaceModel::Kind::kFavorites);
  SidebarNode* tile = Tab(favorites, favorites.pinned_root(), "tile");
  EXPECT_FALSE(TogglePinned(favorites, tile));
  EXPECT_EQ(tile->parent(), favorites.pinned_root());

  SpaceModel incognito;
  SidebarNode* tab = Tab(incognito, incognito.today_root(), "tab");
  incognito.RemovePinnedSection();
  EXPECT_FALSE(TogglePinned(incognito, tab));
  EXPECT_EQ(tab->parent(), incognito.today_root());

  // Not one of the model's own.
  SpaceModel other;
  EXPECT_FALSE(TogglePinned(other, tab));
  EXPECT_FALSE(TogglePinned(other, nullptr));
}

}  // namespace
}  // namespace compass
