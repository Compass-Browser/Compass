// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include <memory>
#include <string>
#include <vector>

#include "base/test/bind.h"
#include "base/test/task_environment.h"
#include "base/time/time.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "compass/browser/prefs/compass_prefs.h"
#include "compass/browser/sidebar/space_list.h"
#include "compass/browser/sidebar/space_model.h"
#include "compass/browser/window_sync/empty_tab.h"
#include "compass/browser/window_sync/window_features.h"
#include "compass/test/compass_browser_window_test.h"
#include "components/prefs/pref_service.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace compass {
namespace {

using ::testing::ElementsAre;

// Hosts of the pages in |strip|, left to right.
std::vector<std::string> Hosts(TabStripModel* strip) {
  std::vector<std::string> hosts;
  for (int i = 0; i < strip->count(); ++i) {
    hosts.push_back(
        std::string(strip->GetWebContentsAt(i)->GetLastCommittedURL().host()));
  }
  return hosts;
}

// Hosts of |parent|'s children.
std::vector<std::string> Hosts(const SidebarNode* parent) {
  std::vector<std::string> hosts;
  for (const auto& child : parent->children()) {
    hosts.push_back(std::string(child->url().host()));
  }
  return hosts;
}

class SpaceSwitchTest : public CompassBrowserWindowTest {
 protected:
  // Mock time lets tests step past Browser's coalesced UI updates.
  SpaceSwitchTest()
      : CompassBrowserWindowTest(
            base::test::TaskEnvironment::TimeSource::MOCK_TIME) {}

  void SetUp() override {
    CompassBrowserWindowTest::SetUp();
    // Test windows can't be created the production way.
    service().SetParkingWindowFactoryForTesting(
        base::BindLambdaForTesting([this](Profile* profile) {
          parking_ = CreateBrowser(profile, BrowserWindowInterface::TYPE_POPUP,
                                   /*hosted_app=*/false);
          return parking_.get();
        }));
    home_ = &list().active_space();
    work_ = list().AddSpace(1, u"Work");
  }

  void TearDown() override {
    for (auto* window : {second_.get(), parking_.get()}) {
      if (window) {
        window->GetTabStripModel()->CloseAllTabs();
      }
    }
    second_.reset();
    parking_.reset();
    CompassBrowserWindowTest::TearDown();
  }

  // Opens tabs so the strip reads |hosts|, left to right.
  void OpenTabs(BrowserWindowInterface* window,
                const std::vector<std::string>& hosts) {
    // AddTab() inserts at the front and activates.
    for (auto it = hosts.rbegin(); it != hosts.rend(); ++it) {
      AddTab(window, GURL("https://" + *it + "/"));
    }
    Settle();
  }

  // Runs pending tasks and Browser's coalesced UI updates.
  void Settle() { task_environment()->FastForwardBy(base::Seconds(1)); }

  void SwitchTo(BrowserWindowInterface* window, SpaceModel& space) {
    WindowFeatures::From(window)->SwitchToSpace(space);
    Settle();
  }

  WindowFeatures& features() { return *WindowFeatures::From(browser()); }
  SpaceService& service() { return features().service(); }
  SpaceList& list() { return service().space_list(); }
  TabStripModel* strip() { return browser()->GetTabStripModel(); }

  raw_ptr<SpaceModel> home_ = nullptr;
  raw_ptr<SpaceModel> work_ = nullptr;
  std::unique_ptr<BrowserWindowInterface> second_;
  std::unique_ptr<BrowserWindowInterface> parking_;
};

TEST_F(SpaceSwitchTest, ParksTheTabsAndBringsThemBack) {
  OpenTabs(browser(), {"a.test", "b.test"});
  strip()->ActivateTabAt(1);
  content::WebContents* b = strip()->GetWebContentsAt(1);

  SwitchTo(browser(), *work_);

  EXPECT_EQ(&features().space_model(), work_);
  EXPECT_EQ(&list().active_space(), work_);
  // The new space had nothing to show, so it shows the empty tab, which has
  // no entry.
  EXPECT_EQ(strip()->count(), 1);
  EXPECT_TRUE(IsEmptyTab(strip()->GetActiveTab()));
  EXPECT_TRUE(work_->today_root()->children().empty());
  // Home's tabs are alive in the parking window, with their entries.
  ASSERT_TRUE(parking_);
  EXPECT_THAT(Hosts(parking_->GetTabStripModel()),
              ElementsAre("a.test", "b.test"));
  EXPECT_THAT(Hosts(home_->today_root()), ElementsAre("a.test", "b.test"));
  EXPECT_TRUE(features().registry().GetTab(
      home_->today_root()->children()[0].get()));

  SwitchTo(browser(), *home_);

  // The same tabs, on the one the space showed last. Work's empty tab
  // closed.
  EXPECT_THAT(Hosts(strip()), ElementsAre("a.test", "b.test"));
  EXPECT_EQ(strip()->GetActiveWebContents(), b);
  EXPECT_TRUE(work_->today_root()->children().empty());
  EXPECT_TRUE(parking_->GetTabStripModel()->empty());
}

// A space with entries but none open doesn't load one: the window shows the
// empty tab, whose command bar asks what to open. Its last active entry
// stays unloaded too.
// A space comes back where it was left: its last entry loads if no window
// has it open (after a restart, other spaces' tabs come back unloaded).
TEST_F(SpaceSwitchTest, LoadsTheLastEntryIfItIsNotOpen) {
  OpenTabs(browser(), {"a.test"});
  work_->AddTab(work_->pinned_root(), 0, GURL("https://first.test/"), u"F");
  SidebarNode* last =
      work_->AddTab(work_->pinned_root(), 1, GURL("https://p.test/"), u"P");
  service().SetLastActiveNode(*work_, *last);
  EXPECT_EQ(PredictShownEntry(service(), *work_), last);

  SwitchTo(browser(), *work_);

  EXPECT_EQ(features().tab_strip_bridge().GetNode(strip()->GetActiveTab()),
            last);
  EXPECT_FALSE(IsEmptyTab(strip()->GetActiveTab()));
}

// Without a last entry this session, the one used most recently by its saved
// time: the window's own memory of it doesn't survive a restart.
TEST_F(SpaceSwitchTest, FallsBackToTheMostRecentlyUsedEntry) {
  OpenTabs(browser(), {"a.test"});
  SidebarNode* older =
      work_->AddTab(work_->pinned_root(), 0, GURL("https://old.test/"), u"O");
  SidebarNode* newer =
      work_->AddTab(work_->today_root(), 0, GURL("https://new.test/"), u"N");
  const base::Time now = base::Time::Now();
  work_->SetLastActive(older, now - base::Hours(2));
  work_->SetLastActive(newer, now - base::Hours(1));

  EXPECT_EQ(service().GetLastActiveNode(*work_), newer);
  SwitchTo(browser(), *work_);

  EXPECT_EQ(features().tab_strip_bridge().GetNode(strip()->GetActiveTab()),
            newer);
}

// A space that has never shown anything shows the empty tab, whose command
// bar asks what to open, and loads none of its entries.
TEST_F(SpaceSwitchTest, ShowsTheEmptyTabForASpaceWithNothingOpen) {
  OpenTabs(browser(), {"a.test"});
  SidebarNode* pinned =
      work_->AddTab(work_->pinned_root(), 0, GURL("https://p.test/"), u"P");

  SwitchTo(browser(), *work_);

  ASSERT_EQ(strip()->count(), 1);
  EXPECT_TRUE(IsEmptyTab(strip()->GetActiveTab()));
  EXPECT_FALSE(features().tab_strip_bridge().GetNode(strip()->GetActiveTab()));
  EXPECT_FALSE(features().registry().GetTab(pinned));
  EXPECT_TRUE(work_->today_root()->children().empty());
  EXPECT_EQ(PredictShownEntry(service(), *work_), nullptr);
}

TEST_F(SpaceSwitchTest, AnotherWindowOnTheSpaceTakesTheTabs) {
  OpenTabs(browser(), {"a.test"});
  second_ = CreateBrowser(profile(), BrowserWindowInterface::TYPE_NORMAL,
                          /*hosted_app=*/false);
  OpenTabs(second_.get(), {"b.test"});

  SwitchTo(browser(), *work_);

  EXPECT_THAT(Hosts(second_->GetTabStripModel()),
              ElementsAre("b.test", "a.test"));
  EXPECT_FALSE(parking_);
}

TEST_F(SpaceSwitchTest, ClosingAWindowHandsTabsOnlyToItsSpace) {
  OpenTabs(browser(), {"a.test"});
  second_ = CreateBrowser(profile(), BrowserWindowInterface::TYPE_NORMAL,
                          /*hosted_app=*/false);
  OpenTabs(second_.get(), {"b.test"});
  // The second window's Home tab comes to this window, which shows Home.
  SwitchTo(second_.get(), *work_);
  ASSERT_THAT(Hosts(strip()), ElementsAre("b.test", "a.test"));

  // No other window shows Home, so closing this one hands nothing off.
  EXPECT_FALSE(HandOffTabsBeforeClose(browser()));
  EXPECT_EQ(strip()->count(), 2);
}

// A tab shown since it was opened is what its space shows again, not the one
// before it.
TEST_F(SpaceSwitchTest, ShowsTheTabOpenedLastAgain) {
  OpenTabs(browser(), {"a.test", "b.test"});
  strip()->ActivateTabAt(1);
  Settle();
  OpenTabs(browser(), {"c.test"});
  ASSERT_EQ(strip()->active_index(), 0);
  content::WebContents* shown = strip()->GetActiveWebContents();

  SwitchTo(browser(), *work_);
  SwitchTo(browser(), *home_);

  EXPECT_THAT(Hosts(strip()), ElementsAre("c.test", "a.test", "b.test"));
  EXPECT_EQ(strip()->GetActiveWebContents(), shown);
}

TEST_F(SpaceSwitchTest, NewWindowsOpenInTheActiveSpace) {
  SwitchTo(browser(), *work_);

  second_ = CreateBrowser(profile(), BrowserWindowInterface::TYPE_NORMAL,
                          /*hosted_app=*/false);

  EXPECT_EQ(&WindowFeatures::From(second_.get())->space_model(), work_);
}

TEST_F(SpaceSwitchTest, FavoritesComeFirstAndStayAcrossSwitches) {
  OpenTabs(browser(), {"a.test", "b.test", "c.test"});
  SidebarNode* c = home_->today_root()->children()[2].get();
  SpaceModel& favorites = list().favorites();

  MoveEntry(profile(), c, favorites, favorites.pinned_root(), 0);
  Settle();

  // Same node, same tab, now first in the strip.
  EXPECT_THAT(Hosts(favorites.pinned_root()), ElementsAre("c.test"));
  EXPECT_THAT(Hosts(home_->today_root()), ElementsAre("a.test", "b.test"));
  EXPECT_THAT(Hosts(strip()), ElementsAre("c.test", "a.test", "b.test"));
  EXPECT_EQ(features().tab_strip_bridge().GetNode(strip()->GetTabAtIndex(0)),
            c);

  SwitchTo(browser(), *work_);

  // Home's tabs are parked; the favorite's stays.
  EXPECT_EQ(Hosts(strip())[0], "c.test");
  EXPECT_THAT(Hosts(parking_->GetTabStripModel()),
              ElementsAre("a.test", "b.test"));
  EXPECT_EQ(features().tab_strip_bridge().GetTab(c), strip()->GetTabAtIndex(0));
}

// "Separate favorites for each space" (docs/design/sidebar.md, "Favorites per
// space"): a favorite's tab goes and comes with its space, and is what the
// space shows again if it was.
TEST_F(SpaceSwitchTest, AFavoriteOfOneSpaceLeavesWithIt) {
  profile()->GetPrefs()->SetBoolean(prefs::kFavoritesPerSpace, true);
  OpenTabs(browser(), {"b.test", "c.test"});
  OpenTabs(browser(), {"a.test"});
  SidebarNode* a = home_->today_root()->children()[0].get();
  SidebarNode* b = home_->today_root()->children()[1].get();
  SpaceModel& favorites = list().favorites();
  MoveEntry(profile(), a, favorites, favorites.pinned_root(), 0);
  MoveEntry(profile(), b, favorites, favorites.pinned_root(), 1);
  favorites.SetFavoriteSpace(b, base::Uuid());
  EXPECT_EQ(a->favorite_space(), home_->id());
  Settle();
  ASSERT_THAT(Hosts(strip()), ElementsAre("a.test", "b.test", "c.test"));
  // Shown since it was opened, before it was a favorite.
  ASSERT_EQ(strip()->active_index(), 0);
  content::WebContents* shown = strip()->GetActiveWebContents();

  SwitchTo(browser(), *work_);

  EXPECT_EQ(Hosts(strip())[0], "b.test");
  EXPECT_THAT(Hosts(parking_->GetTabStripModel()),
              ElementsAre("a.test", "c.test"));
  EXPECT_EQ(PredictShownEntry(service(), *home_), a);

  SwitchTo(browser(), *home_);

  EXPECT_THAT(Hosts(strip()), ElementsAre("a.test", "b.test", "c.test"));
  EXPECT_EQ(strip()->GetActiveWebContents(), shown);
  EXPECT_TRUE(parking_->GetTabStripModel()->empty());
}

// Giving a favorite to a space, or turning the setting on, sends its tab out
// of the windows that show another space, but not the tab one shows.
TEST_F(SpaceSwitchTest, AFavoriteGivenToASpaceGoesThere) {
  OpenTabs(browser(), {"a.test", "b.test", "c.test"});
  SidebarNode* a = home_->today_root()->children()[0].get();
  SidebarNode* b = home_->today_root()->children()[1].get();
  SpaceModel& favorites = list().favorites();
  MoveEntry(profile(), a, favorites, favorites.pinned_root(), 0);
  MoveEntry(profile(), b, favorites, favorites.pinned_root(), 1);
  // Off: no space.
  EXPECT_FALSE(a->favorite_space().is_valid());
  favorites.SetFavoriteSpace(a, work_->id());
  Settle();
  strip()->ActivateTabAt(2);
  ASSERT_THAT(Hosts(strip()), ElementsAre("a.test", "b.test", "c.test"));

  profile()->GetPrefs()->SetBoolean(prefs::kFavoritesPerSpace, true);
  Settle();
  EXPECT_THAT(Hosts(strip()), ElementsAre("b.test", "c.test"));
  ASSERT_TRUE(parking_);
  EXPECT_THAT(Hosts(parking_->GetTabStripModel()), ElementsAre("a.test"));

  strip()->ActivateTabAt(0);
  favorites.SetFavoriteSpace(b, work_->id());
  Settle();
  EXPECT_THAT(Hosts(strip()), ElementsAre("b.test", "c.test"));

  SwitchTo(browser(), *work_);
  EXPECT_THAT(Hosts(strip()), ElementsAre("a.test", "b.test"));
}

TEST_F(SpaceSwitchTest, AClosedFavoriteStaysUnloaded) {
  OpenTabs(browser(), {"a.test", "b.test"});
  SidebarNode* a = home_->today_root()->children()[0].get();
  SpaceModel& favorites = list().favorites();
  MoveEntry(profile(), a, favorites, favorites.pinned_root(), 0);
  Settle();

  strip()->CloseWebContentsAt(0, CLOSE_NONE);
  Settle();

  ASSERT_THAT(Hosts(favorites.pinned_root()), ElementsAre("a.test"));
  EXPECT_FALSE(features().registry().GetTab(a));
  EXPECT_THAT(Hosts(strip()), ElementsAre("b.test"));

  // Opening it puts it back first.
  tabs::TabInterface* tab = features().tab_strip_bridge().OpenNode(a);
  ASSERT_TRUE(tab);
  CommitPendingLoad(&tab->GetContents()->GetController());
  Settle();
  EXPECT_THAT(Hosts(strip()), ElementsAre("a.test", "b.test"));
}

TEST_F(SpaceSwitchTest, AFavoriteMovedIntoAnotherSpaceLeavesTheWindow) {
  OpenTabs(browser(), {"a.test", "b.test"});
  SidebarNode* a = home_->today_root()->children()[0].get();
  SpaceModel& favorites = list().favorites();
  MoveEntry(profile(), a, favorites, favorites.pinned_root(), 0);
  Settle();

  // Work isn't shown anywhere: its tab is parked.
  MoveEntry(profile(), a, *work_, work_->pinned_root(), 0);
  Settle();

  EXPECT_TRUE(favorites.pinned_root()->children().empty());
  EXPECT_THAT(Hosts(work_->pinned_root()), ElementsAre("a.test"));
  EXPECT_THAT(Hosts(strip()), ElementsAre("b.test"));
  ASSERT_TRUE(parking_);
  EXPECT_THAT(Hosts(parking_->GetTabStripModel()), ElementsAre("a.test"));
}

// An entry can go while no window shows its space: no TabStripBridge hears
// of it, yet its tab must not stay parked with the removed node (switching
// back to the space read the freed node).
TEST_F(SpaceSwitchTest, ARemovedEntryClosesItsParkedTab) {
  OpenTabs(browser(), {"a.test", "b.test"});
  SwitchTo(browser(), *work_);
  ASSERT_TRUE(parking_);
  SidebarNode* a = home_->today_root()->children()[0].get();
  tabs::TabInterface* parked = features().registry().GetTab(a);
  ASSERT_TRUE(parked);

  home_->Remove(a);

  EXPECT_FALSE(features().registry().GetNode(parked));
  Settle();
  EXPECT_THAT(Hosts(parking_->GetTabStripModel()), ElementsAre("b.test"));

  SwitchTo(browser(), *home_);
  EXPECT_THAT(Hosts(strip()), ElementsAre("b.test"));
  EXPECT_THAT(Hosts(home_->today_root()), ElementsAre("b.test"));
}

// The hourly archiving goes through every space, shown or not.
TEST_F(SpaceSwitchTest, ArchivingAnotherSpaceClosesItsParkedTabs) {
  OpenTabs(browser(), {"a.test", "b.test"});
  SwitchTo(browser(), *work_);
  ASSERT_TRUE(parking_);
  for (const auto& entry : home_->today_root()->children()) {
    home_->SetLastActive(entry.get(), base::Time::Now());
  }

  ArchiveIdleTodayEntries(profile(),
                          base::Time::Now() + kDefaultArchiveAfter * 2);
  Settle();

  EXPECT_TRUE(home_->today_root()->children().empty());
  EXPECT_EQ(home_->archive().size(), 2u);
  EXPECT_TRUE(parking_->GetTabStripModel()->empty());

  SwitchTo(browser(), *home_);
  EXPECT_EQ(strip()->count(), 1);
  EXPECT_TRUE(IsEmptyTab(strip()->GetActiveTab()));
}

// A space sync removes (another device deleted it) goes with its nodes.
TEST_F(SpaceSwitchTest, ARemovedSpaceClosesItsParkedTabs) {
  OpenTabs(browser(), {"a.test", "b.test"});
  SwitchTo(browser(), *work_);
  ASSERT_TRUE(parking_);
  tabs::TabInterface* parked = parking_->GetTabStripModel()->GetTabAtIndex(0);

  SpaceModel* home = home_;
  home_ = nullptr;
  list().RemoveSpace(*home);

  EXPECT_FALSE(features().registry().GetNode(parked));
  Settle();
  EXPECT_TRUE(parking_->GetTabStripModel()->empty());
}

}  // namespace
}  // namespace compass
