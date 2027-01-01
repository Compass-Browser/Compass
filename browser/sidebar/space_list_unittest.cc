// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/sidebar/space_list.h"

#include <string>
#include <vector>

#include "base/strings/utf_string_conversions.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace compass {
namespace {

using ::testing::ElementsAre;

class Recorder : public SpaceList::Observer {
 public:
  void OnSpaceAdded(SpaceModel& space) override {
    events.push_back("added " + base::UTF16ToUTF8(space.name()));
  }
  void OnActiveSpaceChanged() override { events.push_back("active"); }
  void OnSpaceUpdated(const SpaceModel& space) override {
    events.push_back("updated " + base::UTF16ToUTF8(space.name()));
  }
  void OnSpaceWillBeRemoved(SpaceModel& space) override {
    events.push_back("removed " + base::UTF16ToUTF8(space.name()));
  }
  void OnSpaceMoved(const SpaceModel& space) override {
    events.push_back("moved " + base::UTF16ToUTF8(space.name()));
  }
  void OnFavoritesPerSpaceChanged() override {
    events.push_back("favorites per space");
  }

  std::vector<std::string> events;
};

TEST(SpaceListTest, StartsWithOneActiveSpace) {
  SpaceList list;

  ASSERT_EQ(list.spaces().size(), 1u);
  EXPECT_EQ(&list.active_space(), list.spaces()[0].get());
  EXPECT_EQ(list.active_space().name(), u"Home");
}

// A blank window's space (docs/design/spaces.md, "Blank windows") is found by
// its ID and entries, but listed and told about nowhere.
TEST(SpaceListTest, WindowSpacesAreBesideTheList) {
  SpaceList list;
  Recorder recorder;
  list.AddObserver(&recorder);

  SpaceModel* blank = list.AddWindowSpace();
  const base::Uuid id = blank->id();
  const SidebarNode* tab =
      blank->AddTab(blank->today_root(), 0, GURL("https://a.test/"), u"A");
  SidebarNode* favorite =
      list.favorites().AddTab(list.favorites().pinned_root(), 0,
                              GURL("https://b.test/"), u"B");

  EXPECT_TRUE(list.IsWindowSpace(*blank));
  EXPECT_FALSE(list.IsWindowSpace(list.active_space()));
  EXPECT_EQ(list.spaces().size(), 1u);
  EXPECT_EQ(list.FindSpace(id), blank);
  EXPECT_EQ(list.FindSpaceOf(tab), blank);
  EXPECT_FALSE(blank->has_pinned());
  EXPECT_TRUE(list.StaysOnThisDevice(*tab));
  EXPECT_FALSE(list.ShowsFavorite(*blank, *favorite));
  EXPECT_TRUE(list.ShowsFavorite(list.active_space(), *favorite));

  list.RemoveWindowSpace(*blank);
  EXPECT_FALSE(list.FindSpace(id));
  EXPECT_THAT(recorder.events, ElementsAre());
  list.RemoveObserver(&recorder);
}

TEST(SpaceListTest, AddsSpacesAndSwitchesTheActiveOne) {
  SpaceList list;
  Recorder recorder;
  list.AddObserver(&recorder);

  SpaceModel* work = list.AddSpace(0, u"Work");
  list.SetActiveSpace(*work);
  list.SetActiveSpace(*work);

  EXPECT_EQ(list.spaces()[0].get(), work);
  EXPECT_EQ(&list.active_space(), work);
  EXPECT_EQ(list.FindSpace(work->id()), work);
  EXPECT_THAT(recorder.events, ElementsAre("added Work", "active"));
  list.RemoveObserver(&recorder);
}

// docs/design/sidebar.md, "Favorites per space".
TEST(SpaceListTest, FavoritesPerSpace) {
  SpaceList list;
  SpaceModel* home = &list.active_space();
  SpaceModel* work = list.AddSpace(1, u"Work");
  SpaceModel& favorites = list.favorites();
  SidebarNode* everywhere = favorites.AddTab(favorites.pinned_root(), 0,
                                             GURL("https://a.test/"), u"A");
  SidebarNode* of_work = favorites.AddTab(favorites.pinned_root(), 1,
                                          GURL("https://b.test/"), u"B");
  favorites.SetFavoriteSpace(of_work, work->id());

  // Off: every space shows them all, and new ones get no space.
  EXPECT_TRUE(list.ShowsFavorite(*home, *of_work));
  EXPECT_FALSE(list.GetFavoriteSpace(*of_work));
  EXPECT_FALSE(list.GetNewFavoriteSpace(*work).is_valid());

  Recorder recorder;
  list.AddObserver(&recorder);
  list.SetFavoritesPerSpace(true);
  list.SetFavoritesPerSpace(true);
  EXPECT_THAT(recorder.events, ElementsAre("favorites per space"));
  list.RemoveObserver(&recorder);

  EXPECT_TRUE(list.ShowsFavorite(*home, *everywhere));
  EXPECT_TRUE(list.ShowsFavorite(*work, *everywhere));
  EXPECT_FALSE(list.ShowsFavorite(*home, *of_work));
  EXPECT_TRUE(list.ShowsFavorite(*work, *of_work));
  EXPECT_EQ(list.GetFavoriteSpace(*of_work), work);
  EXPECT_FALSE(list.FindOnlySpaceShowing(*everywhere));
  EXPECT_EQ(list.FindOnlySpaceShowing(*of_work), work);
  EXPECT_EQ(list.FindOnlySpaceShowing(*home->today_root()), home);
  EXPECT_EQ(list.GetNewFavoriteSpace(*work), work->id());

  // Its space gone, every space shows it.
  list.RemoveSpace(*work);
  EXPECT_TRUE(list.ShowsFavorite(*home, *of_work));
}

// Whose open tabs stay out of session sync (docs/design/sync.md, "Spaces that
// don't sync").
TEST(SpaceListTest, StaysOnThisDevice) {
  SpaceList list;
  SpaceModel* work = list.AddSpace(1, u"Work");
  SidebarNode* tab =
      work->AddTab(work->today_root(), 0, GURL("https://a.test/"), u"A");
  SpaceModel& favorites = list.favorites();
  SidebarNode* everywhere = favorites.AddTab(favorites.pinned_root(), 0,
                                             GURL("https://b.test/"), u"B");
  SidebarNode* of_work = favorites.AddTab(favorites.pinned_root(), 1,
                                          GURL("https://c.test/"), u"C");
  favorites.SetFavoriteSpace(of_work, work->id());
  EXPECT_FALSE(list.StaysOnThisDevice(*tab));
  EXPECT_FALSE(list.StaysOnThisDevice(*of_work));

  work->SetSynced(false);
  EXPECT_TRUE(list.StaysOnThisDevice(*tab));
  // Also with the setting off, when every space shows it.
  EXPECT_FALSE(list.favorites_per_space());
  EXPECT_TRUE(list.StaysOnThisDevice(*of_work));
  EXPECT_FALSE(list.StaysOnThisDevice(*everywhere));

  // Its space is gone, and didn't sync.
  list.ReleaseFavoritesOf(*work);
  list.RemoveSpace(*work);
  EXPECT_TRUE(list.StaysOnThisDevice(*of_work));
}

TEST(SpaceListTest, FindsTheSpaceOfANode) {
  SpaceList list;
  SpaceModel* work = list.AddSpace(1, u"Work");
  SidebarNode* tab =
      work->AddTab(work->today_root(), 0, GURL("https://a.test/"), u"A");

  EXPECT_EQ(list.FindSpaceOf(tab), work);
  EXPECT_EQ(list.FindSpaceOf(list.active_space().today_root()),
            &list.active_space());
}

TEST(SpaceListTest, RemovingTheActiveSpaceActivatesTheNextOne) {
  SpaceList list;
  SpaceModel* home = &list.active_space();
  SpaceModel* work = list.AddSpace(1, u"Work");
  SpaceModel* play = list.AddSpace(2, u"Play");
  Recorder recorder;
  list.AddObserver(&recorder);

  list.SetActiveSpace(*work);
  list.RemoveSpace(*work);
  EXPECT_EQ(&list.active_space(), play);
  // The last one gives way to the one before it.
  list.RemoveSpace(*play);
  EXPECT_EQ(&list.active_space(), home);

  ASSERT_EQ(list.spaces().size(), 1u);
  EXPECT_THAT(recorder.events,
              ElementsAre("active", "active", "removed Work", "active",
                          "removed Play"));
  list.RemoveObserver(&recorder);
}

TEST(SpaceListTest, ReportsChangesToAnySpace) {
  SpaceList list;
  SpaceModel* work = list.AddSpace(1, u"Work");
  Recorder recorder;
  list.AddObserver(&recorder);

  work->SetName(u"Job");
  work->SetColor(SpaceColor::kBlue);
  list.active_space().SetName(u"House");

  EXPECT_THAT(recorder.events,
              ElementsAre("updated Job", "updated Job", "updated House"));
  list.RemoveObserver(&recorder);
}

TEST(SpaceListTest, RemovingAnotherSpaceKeepsTheActiveOne) {
  SpaceList list;
  SpaceModel* home = &list.active_space();
  SpaceModel* work = list.AddSpace(0, u"Work");

  list.RemoveSpace(*work);

  ASSERT_EQ(list.spaces().size(), 1u);
  EXPECT_EQ(&list.active_space(), home);
  EXPECT_EQ(list.FindSpace(home->id()), home);
}

TEST(SpaceListTest, MovesSpacesBySlot) {
  SpaceList list;
  SpaceModel* home = &list.active_space();
  SpaceModel* work = list.AddSpace(1, u"Work");
  SpaceModel* play = list.AddSpace(2, u"Play");
  Recorder recorder;
  list.AddObserver(&recorder);
  auto spaces = [&] {
    std::vector<SpaceModel*> result;
    for (const auto& space : list.spaces()) {
      result.push_back(space.get());
    }
    return result;
  };

  // Slots are counted with the space in place: the ones next to it are no-ops.
  list.MoveSpace(*work, 1);
  list.MoveSpace(*work, 2);
  EXPECT_THAT(spaces(), ElementsAre(home, work, play));

  list.MoveSpace(*home, 3);
  EXPECT_THAT(spaces(), ElementsAre(work, play, home));
  list.MoveSpace(*home, 0);
  EXPECT_THAT(spaces(), ElementsAre(home, work, play));
  list.MoveSpace(*work, 100);
  EXPECT_THAT(spaces(), ElementsAre(home, play, work));

  EXPECT_EQ(&list.active_space(), home);
  EXPECT_THAT(recorder.events,
              ElementsAre("moved Home", "moved Home", "moved Work"));
  list.RemoveObserver(&recorder);
}

// Off the record: no space has Pinned, later ones neither; Favorites stay.
TEST(SpaceListTest, RemovesPinnedSections) {
  SpaceList list;
  EXPECT_TRUE(list.has_pinned());
  list.RemovePinnedSections();
  EXPECT_FALSE(list.has_pinned());
  EXPECT_FALSE(list.active_space().has_pinned());
  SpaceModel* work = list.AddSpace(1, u"Work");
  EXPECT_FALSE(work->has_pinned());
  EXPECT_FALSE(work->CanContain(work->pinned_root(), SidebarNode::Type::kTab));
  EXPECT_TRUE(list.favorites().has_pinned());
  EXPECT_TRUE(list.favorites().CanContain(list.favorites().pinned_root(),
                                          SidebarNode::Type::kTab));
}

}  // namespace
}  // namespace compass
