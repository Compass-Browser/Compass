// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

#include "base/strings/utf_string_conversions.h"
#include "base/test/bind.h"
#include "base/test/task_environment.h"
#include "base/time/time.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/test/base/testing_profile.h"
#include "chrome/test/base/testing_profile_manager.h"
#include "content/public/browser/web_contents.h"
#include "compass/browser/claude/claude_prefs.h"
#include "compass/browser/sidebar/space_list.h"
#include "compass/browser/sidebar/space_model.h"
#include "compass/browser/window_sync/empty_tab.h"
#include "compass/browser/window_sync/live_tab_registry.h"
#include "compass/browser/window_sync/space_directory.h"
#include "compass/browser/window_sync/space_service.h"
#include "compass/browser/window_sync/startup_space.h"
#include "compass/browser/window_sync/window_features.h"
#include "compass/test/compass_browser_window_test.h"
#include "components/prefs/pref_service.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/base/mojom/window_show_state.mojom.h"
#include "ui/gfx/geometry/rect.h"
#include "url/gurl.h"

namespace compass {
namespace {

using ::testing::ElementsAre;
using ::testing::IsEmpty;

// Hosts of the pages in |strip|, left to right.
std::vector<std::string> Hosts(TabStripModel* strip) {
  std::vector<std::string> hosts;
  for (int i = 0; i < strip->count(); ++i) {
    hosts.push_back(
        std::string(strip->GetWebContentsAt(i)->GetLastCommittedURL().host()));
  }
  return hosts;
}

// Switching to spaces of another profile (docs/design/spaces.md, slice 3).
class SpaceSwapTest : public CompassBrowserWindowTest {
 protected:
  SpaceSwapTest()
      : CompassBrowserWindowTest(
            base::test::TaskEnvironment::TimeSource::MOCK_TIME) {}

  void SetUp() override {
    // The tests switch spaces themselves.
    SetShowFirstSpaceAtStartupForTesting(false);
    CompassBrowserWindowTest::SetUp();
    other_profile_ = profile_manager()->CreateTestingProfile("other");
    // Test windows can't be created the production way.
    for (Profile* p : std::vector<Profile*>{profile(), other_profile_.get()}) {
      SpaceService::Get(p)->SetParkingWindowFactoryForTesting(
          base::BindLambdaForTesting([this](Profile* profile) {
            windows_.push_back(CreateBrowser(
                profile, BrowserWindowInterface::TYPE_POPUP,
                /*hosted_app=*/false));
            return windows_.back().get();
          }));
    }
    SetSwapWindowFactoryForTesting(base::BindLambdaForTesting(
        [this](Profile* profile, const gfx::Rect& bounds,
            ui::mojom::WindowShowState show_state) {
          windows_.push_back(CreateBrowser(profile,
                                           BrowserWindowInterface::TYPE_NORMAL,
                                           /*hosted_app=*/false));
          return windows_.back().get();
        }));
    // The directory lists the profiles in a posted task.
    Settle();
    other_home_ = &other_list().active_space();
  }

  void TearDown() override {
    SetSwapWindowFactoryForTesting({});
    for (auto& window : windows_) {
      window->GetTabStripModel()->CloseAllTabs();
    }
    windows_.clear();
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

  SpaceList& list() { return SpaceService::Get(profile())->space_list(); }
  SpaceList& other_list() {
    return SpaceService::Get(other_profile_)->space_list();
  }
  BrowserWindowInterface* parking() {
    return SpaceService::Get(profile())->parking_window();
  }
  SpaceDirectory& directory() { return *SpaceDirectory::Get(); }
  // The other profile has no window: it's listed once asked.
  void ListOther() {
    directory().List(other_profile_);
    Settle();
  }
  // The last window a swap opened, or null.
  BrowserWindowInterface* swapped() {
    for (auto it = windows_.rbegin(); it != windows_.rend(); ++it) {
      if ((*it)->GetType() == BrowserWindowInterface::TYPE_NORMAL) {
        return it->get();
      }
    }
    return nullptr;
  }
  std::vector<SpaceModel*> Spaces() {
    std::vector<SpaceModel*> spaces;
    for (const SpaceDirectory::Entry& entry : directory().GetSpaces()) {
      spaces.push_back(entry.space);
    }
    return spaces;
  }

  raw_ptr<TestingProfile> other_profile_ = nullptr;
  raw_ptr<SpaceModel> other_home_ = nullptr;
  std::vector<std::unique_ptr<BrowserWindowInterface>> windows_;
};

TEST_F(SpaceSwapTest, ListsProfilesWithWindowsInOneOrder) {
  SpaceModel* home = &list().active_space();
  // A profile without a window or a space in the list isn't in it.
  EXPECT_THAT(Spaces(), ElementsAre(home));
  EXPECT_FALSE(directory().IsListed(other_profile_));

  ListOther();
  SpaceModel* work = list().AddSpace(1, u"Work");

  // One list: spaces join at its end, whatever their profile.
  EXPECT_THAT(Spaces(), ElementsAre(home, other_home_.get(), work));
  EXPECT_EQ(FindSwitchableSpace(browser(), other_home_->id()).profile,
            other_profile_.get());
}

TEST_F(SpaceSwapTest, MovingASpaceToAProfileReloadsItThere) {
  OpenTabs(browser(), {"a.test", "b.test"});
  browser()->GetTabStripModel()->ActivateTabAt(1);
  Settle();
  SpaceModel* home = &list().active_space();
  const std::string name = base::UTF16ToUTF8(home->name());

  MoveSpaceToProfile(profile(), *home, other_profile_);
  Settle();

  // The other profile's empty Home stayed out: only the moved space is in
  // the list, now the other profile's, with its entries.
  ASSERT_EQ(Spaces().size(), 1u);
  SpaceModel* moved = Spaces()[0];
  EXPECT_EQ(directory().FindSpace(moved->id()).profile, other_profile_.get());
  EXPECT_EQ(base::UTF16ToUTF8(moved->name()), name);
  EXPECT_EQ(other_list().spaces().size(), 1u);
  ASSERT_EQ(moved->today_root()->children().size(), 2u);
  // The profile it left has no space in the list any more.
  EXPECT_FALSE(directory().IsListed(profile()));
  // The window swapped: the new one loads the entry it showed, in the other
  // profile. The old tabs closed.
  BrowserWindowInterface* window = swapped();
  ASSERT_TRUE(window);
  EXPECT_EQ(window->GetProfile(), other_profile_.get());
  ASSERT_EQ(window->GetTabStripModel()->count(), 1);
  EXPECT_EQ(window->GetTabStripModel()->GetActiveWebContents()->GetVisibleURL(),
            GURL("https://b.test/"));
  EXPECT_EQ(WindowFeatures::From(window)->tab_strip_bridge().GetNode(
                window->GetTabStripModel()->GetActiveTab()),
            moved->today_root()->children()[1].get());
  EXPECT_TRUE(browser()->GetTabStripModel()->empty());
}

TEST_F(SpaceSwapTest, AMovedSpaceKeepsItsPlace) {
  SpaceModel* home = &list().active_space();
  SpaceModel* work = list().AddSpace(1, u"Work");
  SpaceModel* play = list().AddSpace(2, u"Play");
  ListOther();
  ASSERT_THAT(Spaces(), ElementsAre(home, work, play, other_home_.get()));
  work->AddTab(work->pinned_root(), 0, GURL("https://w.test/"), u"W");

  // AI off there stays off (docs/design/claude.md, "Per space").
  claude::prefs::SetSpaceMode(profile()->GetPrefs(), work->id(),
                              claude::prefs::SpaceMode::kOff);

  MoveSpaceToProfile(profile(), *work, other_profile_);
  Settle();

  std::vector<SpaceModel*> spaces = Spaces();
  ASSERT_EQ(spaces.size(), 4u);
  EXPECT_FALSE(claude::prefs::AiOnIn(*other_profile_->GetPrefs(),
                                     spaces[1]->id()));
  EXPECT_EQ(spaces[0], home);
  EXPECT_EQ(directory().FindSpace(spaces[1]->id()).profile,
            other_profile_.get());
  EXPECT_EQ(spaces[1]->name(), u"Work");
  EXPECT_EQ(spaces[1]->pinned_root()->children().size(), 1u);
  EXPECT_EQ(spaces[2], play);
  // Both profiles keep spaces: both stay listed.
  EXPECT_TRUE(directory().IsListed(profile()));
  EXPECT_EQ(list().spaces().size(), 2u);
}

TEST_F(SpaceSwapTest, ReordersSpacesAcrossProfiles) {
  SpaceModel* home = &list().active_space();
  SpaceModel* work = list().AddSpace(1, u"Work");
  ListOther();
  ASSERT_THAT(Spaces(), ElementsAre(home, work, other_home_.get()));

  directory().MoveSpace(*other_home_, 1);
  EXPECT_THAT(Spaces(), ElementsAre(home, other_home_.get(), work));
  directory().MoveSpace(*home, 3);
  EXPECT_THAT(Spaces(), ElementsAre(other_home_.get(), work, home));
  // Next to itself, it stays.
  directory().MoveSpace(*work, 2);
  EXPECT_THAT(Spaces(), ElementsAre(other_home_.get(), work, home));

  // The profile keeps its own order; the file has the new one.
  EXPECT_EQ(list().spaces()[0].get(), home);
  const std::optional<std::string> data = directory().SerializeData();
  ASSERT_TRUE(data);
  EXPECT_LT(data->find(other_home_->id().AsLowercaseString()),
            data->find(home->id().AsLowercaseString()));
}

TEST_F(SpaceSwapTest, DeletingAProfilesLastSpaceUnlistsIt) {
  ListOther();
  ASSERT_EQ(Spaces().size(), 2u);

  DeleteSpace(other_profile_, *other_home_);
  Settle();

  EXPECT_THAT(Spaces(), ElementsAre(&list().active_space()));
  EXPECT_FALSE(directory().IsListed(other_profile_));
}

TEST_F(SpaceSwapTest, DeletingTheShownSpaceSwapsToItsNeighbor) {
  ListOther();
  SpaceModel* home = &list().active_space();
  ASSERT_THAT(Spaces(), ElementsAre(home, other_home_.get()));

  DeleteSpace(profile(), *home);
  Settle();

  ASSERT_TRUE(swapped());
  EXPECT_EQ(&WindowFeatures::From(swapped())->space_model(), other_home_);
  EXPECT_THAT(Spaces(), ElementsAre(other_home_.get()));
  EXPECT_FALSE(directory().IsListed(profile()));
}

// The same while the swap waits for the new window to paint: the space and
// its nodes go before the old window empties, and its tabs, whose entries
// went with them, close when it does.
TEST_F(SpaceSwapTest, DeletingTheShownSpaceMidSwapClosesItsTabs) {
  ListOther();
  OpenTabs(browser(), {"a.test", "b.test"});
  SpaceModel* home = &list().active_space();
  LiveTabRegistry& registry = WindowFeatures::From(browser())->registry();
  ASSERT_TRUE(registry.GetNode(browser()->GetTabStripModel()->GetTabAtIndex(0)));
  std::vector<base::OnceClosure> leaves;
  SetSwapPresenter(base::BindLambdaForTesting(
      [&](BrowserWindowInterface* old, BrowserWindowInterface* window,
          base::OnceClosure leave) { leaves.push_back(std::move(leave)); }));

  DeleteSpace(profile(), *home);
  Settle();

  ASSERT_TRUE(swapped());
  EXPECT_THAT(Spaces(), ElementsAre(other_home_.get()));
  // The old window still shows them, with no entry to point at.
  TabStripModel* strip = browser()->GetTabStripModel();
  ASSERT_EQ(strip->count(), 2);
  for (int i = 0; i < strip->count(); ++i) {
    EXPECT_FALSE(registry.GetNode(strip->GetTabAtIndex(i)));
  }

  ASSERT_EQ(leaves.size(), 1u);
  std::move(leaves[0]).Run();
  Settle();
  SetSwapPresenter({});

  EXPECT_TRUE(strip->empty());
  EXPECT_FALSE(parking() && !parking()->GetTabStripModel()->empty());
}

TEST_F(SpaceSwapTest, OffTheRecordWindowsListOnlyTheirOwn) {
  Profile* incognito =
      profile()->GetPrimaryOTRProfile(/*create_if_needed=*/true);
  std::unique_ptr<BrowserWindowInterface> window = CreateBrowser(
      incognito, BrowserWindowInterface::TYPE_NORMAL, /*hosted_app=*/false);

  std::vector<SpaceDirectory::Entry> spaces =
      GetSwitchableSpaces(window.get());

  ASSERT_EQ(spaces.size(), 1u);
  EXPECT_EQ(spaces[0].profile, incognito);
  // And the others don't list it.
  for (const SpaceDirectory::Entry& entry : GetSwitchableSpaces(browser())) {
    EXPECT_NE(entry.profile, incognito);
  }
  window->GetTabStripModel()->CloseAllTabs();
}

TEST_F(SpaceSwapTest, SwapsTheWindowAndParksItsTabs) {
  ListOther();
  OpenTabs(browser(), {"a.test", "b.test"});
  SpaceModel* work = other_list().AddSpace(1, u"Work");
  work->AddTab(work->pinned_root(), 0, GURL("https://w.test/"), u"W");

  BrowserWindowInterface* window =
      SwitchWindowToSpace(browser(), other_profile_, *work);
  Settle();

  ASSERT_TRUE(window);
  ASSERT_NE(window, browser());
  EXPECT_EQ(window->GetProfile(), other_profile_.get());
  EXPECT_EQ(&WindowFeatures::From(window)->space_model(), work);
  EXPECT_EQ(&other_list().active_space(), work);
  // Nothing of the space was open: the new window shows the empty tab, as a
  // switch does, and doesn't load its entry.
  ASSERT_EQ(window->GetTabStripModel()->count(), 1);
  EXPECT_TRUE(IsEmptyTab(window->GetTabStripModel()->GetActiveTab()));
  EXPECT_FALSE(WindowFeatures::From(window)->registry().GetTab(
      work->pinned_root()->children()[0].get()));
  // The old window emptied; its tabs are parked in their profile.
  EXPECT_TRUE(browser()->GetTabStripModel()->empty());
  EXPECT_TRUE(WindowFeatures::From(browser())->swapped_away());
  ASSERT_TRUE(parking());
  EXPECT_THAT(Hosts(parking()->GetTabStripModel()),
              ElementsAre("a.test", "b.test"));
}

TEST_F(SpaceSwapTest, SwappingBackBringsTheTabsBack) {
  ListOther();
  OpenTabs(browser(), {"a.test", "b.test"});
  browser()->GetTabStripModel()->ActivateTabAt(1);
  content::WebContents* b = browser()->GetTabStripModel()->GetWebContentsAt(1);
  SpaceModel& home = list().active_space();

  BrowserWindowInterface* other =
      SwitchWindowToSpace(browser(), other_profile_, *other_home_);
  Settle();
  ASSERT_TRUE(other);
  BrowserWindowInterface* back = SwitchWindowToSpace(other, profile(), home);
  Settle();

  ASSERT_TRUE(back);
  EXPECT_EQ(back->GetProfile(), profile());
  EXPECT_THAT(Hosts(back->GetTabStripModel()), ElementsAre("a.test", "b.test"));
  EXPECT_EQ(back->GetTabStripModel()->GetActiveWebContents(), b);
  EXPECT_TRUE(parking()->GetTabStripModel()->empty());
  // The other profile's empty space had a new tab, which closed with its
  // entry.
  EXPECT_TRUE(other->GetTabStripModel()->empty());
  EXPECT_THAT(other_home_->today_root()->children(), IsEmpty());
}

// The window a swap leaves is kept, empty, as its profile's standby window,
// and the swap back takes it rather than building one: building a window was
// most of a switch across profiles.
TEST_F(SpaceSwapTest, SwappingBackReusesTheWindow) {
  ListOther();
  OpenTabs(browser(), {"a.test", "b.test"});
  SpaceModel& home = list().active_space();
  SpaceService* service = SpaceService::Get(profile());

  BrowserWindowInterface* other =
      SwitchWindowToSpace(browser(), other_profile_, *other_home_);
  Settle();
  ASSERT_TRUE(other);
  WindowFeatures* features = WindowFeatures::From(browser());
  EXPECT_TRUE(features->standby());
  EXPECT_TRUE(features->swapped_away());
  EXPECT_TRUE(browser()->GetTabStripModel()->empty());
  EXPECT_EQ(service->standby_window(), browser());

  const size_t windows = windows_.size();
  BrowserWindowInterface* back = SwitchWindowToSpace(other, profile(), home);
  Settle();
  EXPECT_EQ(back, browser());
  EXPECT_EQ(windows_.size(), windows);
  EXPECT_FALSE(features->standby());
  EXPECT_FALSE(features->swapped_away());
  EXPECT_EQ(&features->space_model(), &home);
  EXPECT_TRUE(features->has_tab_strip_bridge());
  EXPECT_THAT(Hosts(back->GetTabStripModel()), ElementsAre("a.test", "b.test"));
  EXPECT_EQ(service->standby_window(), nullptr);
  // And the other profile's window is its standby now, for the next swap.
  EXPECT_TRUE(WindowFeatures::From(other)->standby());
  EXPECT_EQ(SpaceService::Get(other_profile_)->standby_window(), other);
  EXPECT_EQ(SwitchWindowToSpace(back, other_profile_, *other_home_), other);
  Settle();
  EXPECT_EQ(windows_.size(), windows);
}

// A standby window built ahead, as the browser does once a window settles:
// hidden, empty, a standby from the start, and the first swap takes it.
TEST_F(SpaceSwapTest, FirstSwapTakesTheStandbyBuiltAhead) {
  ListOther();
  OpenTabs(browser(), {"a.test"});
  // Not for the window's own profile.
  EXPECT_FALSE(BuildStandbyWindow(profile(), browser()));
  BrowserWindowInterface* standby = BuildStandbyWindow(other_profile_, browser());
  ASSERT_TRUE(standby);
  Settle();
  WindowFeatures* features = WindowFeatures::From(standby);
  EXPECT_TRUE(features->standby());
  EXPECT_TRUE(features->swapped_away());
  EXPECT_FALSE(features->has_tab_strip_bridge());
  EXPECT_TRUE(standby->GetTabStripModel()->empty());
  EXPECT_EQ(SpaceService::Get(other_profile_)->standby_window(), standby);
  // One is enough.
  EXPECT_FALSE(BuildStandbyWindow(other_profile_, browser()));

  // Normal ones: the swap parks a.test in a new parking window.
  auto normal_windows = [&] {
    return std::ranges::count_if(windows_, [](const auto& window) {
      return window->GetType() == BrowserWindowInterface::TYPE_NORMAL;
    });
  };
  const auto windows = normal_windows();
  EXPECT_EQ(SwitchWindowToSpace(browser(), other_profile_, *other_home_),
            standby);
  Settle();
  EXPECT_EQ(normal_windows(), windows);
  EXPECT_FALSE(features->standby());
  EXPECT_EQ(&features->space_model(), other_home_.get());
  EXPECT_TRUE(features->has_tab_strip_bridge());
}

// Something other than a switch puts a tab in the standby window (an
// extension, a link opened in the profile's last window): it becomes an
// ordinary window of its profile, and the tab an entry of its space.
TEST_F(SpaceSwapTest, StandbyWindowWakesWithATab) {
  ListOther();
  OpenTabs(browser(), {"a.test"});
  SpaceModel& home = list().active_space();
  ASSERT_TRUE(SwitchWindowToSpace(browser(), other_profile_, *other_home_));
  Settle();
  WindowFeatures* features = WindowFeatures::From(browser());
  ASSERT_TRUE(features->standby());

  AddTab(browser(), GURL("https://c.test/"));
  // StandbyWatch (sidebar_swap.cc) does this in the browser.
  features->WakeFromStandby();
  Settle();
  EXPECT_FALSE(features->standby());
  EXPECT_FALSE(features->swapped_away());
  EXPECT_EQ(SpaceService::Get(profile())->standby_window(), nullptr);
  EXPECT_EQ(&features->space_model(), &home);
  ASSERT_EQ(browser()->GetTabStripModel()->count(), 1);
  SidebarNode* node = features->registry().GetNode(
      browser()->GetTabStripModel()->GetTabAtIndex(0));
  ASSERT_TRUE(node);
  EXPECT_TRUE(home.Contains(node));
}

// Swapping back before the first swap's old window has left (its transition
// waits for the new window to paint): the space's tabs are still in that
// window, so the window swapped back to opens on the empty tab. When the old
// window hands them over, the space's last tab shows instead, as if they had
// been parked.
TEST_F(SpaceSwapTest, SwappingBackQuicklyStillShowsTheLastTab) {
  ListOther();
  OpenTabs(browser(), {"a.test", "b.test"});
  browser()->GetTabStripModel()->ActivateTabAt(1);
  content::WebContents* b = browser()->GetTabStripModel()->GetWebContentsAt(1);
  SpaceModel& home = list().active_space();
  std::vector<base::OnceClosure> leaves;
  SetSwapPresenter(base::BindLambdaForTesting(
      [&](BrowserWindowInterface* old, BrowserWindowInterface* window,
          base::OnceClosure leave) { leaves.push_back(std::move(leave)); }));

  BrowserWindowInterface* other =
      SwitchWindowToSpace(browser(), other_profile_, *other_home_);
  ASSERT_TRUE(other);
  BrowserWindowInterface* back = SwitchWindowToSpace(other, profile(), home);
  ASSERT_TRUE(back);
  Settle();
  // Home's tabs haven't left the first window yet.
  EXPECT_TRUE(IsEmptyTab(back->GetTabStripModel()->GetActiveTab()));

  ASSERT_EQ(leaves.size(), 2u);
  for (base::OnceClosure& leave : leaves) {
    std::move(leave).Run();
  }
  Settle();
  SetSwapPresenter({});

  EXPECT_THAT(Hosts(back->GetTabStripModel()), ElementsAre("a.test", "b.test"));
  EXPECT_EQ(back->GetTabStripModel()->GetActiveWebContents(), b);
}

// The same, but the person has already typed a page into the empty tab's
// command bar: what they opened stays in front.
TEST_F(SpaceSwapTest, SwappingBackQuicklyKeepsWhatWasOpenedMeanwhile) {
  ListOther();
  OpenTabs(browser(), {"a.test"});
  SpaceModel& home = list().active_space();
  std::vector<base::OnceClosure> leaves;
  SetSwapPresenter(base::BindLambdaForTesting(
      [&](BrowserWindowInterface* old, BrowserWindowInterface* window,
          base::OnceClosure leave) { leaves.push_back(std::move(leave)); }));

  BrowserWindowInterface* other =
      SwitchWindowToSpace(browser(), other_profile_, *other_home_);
  ASSERT_TRUE(other);
  BrowserWindowInterface* back = SwitchWindowToSpace(other, profile(), home);
  ASSERT_TRUE(back);
  Settle();
  NavigateAndCommit(back->GetTabStripModel()->GetActiveWebContents(),
                    GURL("https://typed.test/"));
  Settle();

  for (base::OnceClosure& leave : leaves) {
    std::move(leave).Run();
  }
  Settle();
  SetSwapPresenter({});

  EXPECT_EQ(back->GetTabStripModel()
                ->GetActiveWebContents()
                ->GetLastCommittedURL()
                .host(),
            "typed.test");
}

TEST_F(SpaceSwapTest, ParkedTabsStayWhileAnotherProfilesWindowIsOpen) {
  ListOther();
  OpenTabs(browser(), {"a.test"});
  BrowserWindowInterface* window =
      SwitchWindowToSpace(browser(), other_profile_, *other_home_);
  ASSERT_TRUE(window);
  BrowserWindowInterface* parked = parking();
  ASSERT_TRUE(parked);

  // The swapped-away window goes; the other profile's still shows.
  std::unique_ptr<BrowserWindowInterface> old = release_browser();
  old.reset();
  Settle();

  EXPECT_EQ(parking(), parked);
  EXPECT_THAT(Hosts(parked->GetTabStripModel()), ElementsAre("a.test"));
}

TEST_F(SpaceSwapTest, SwitchingWithinTheProfileStillRebinds) {
  SpaceModel* work = list().AddSpace(1, u"Work");

  EXPECT_EQ(SwitchWindowToSpace(browser(), profile(), *work), browser());
  EXPECT_EQ(&WindowFeatures::From(browser())->space_model(), work);
}

}  // namespace
}  // namespace compass
