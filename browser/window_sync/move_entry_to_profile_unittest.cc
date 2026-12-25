// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/window_sync/move_entry_to_profile.h"

#include <memory>
#include <string>

#include "base/uuid.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/test/base/testing_profile.h"
#include "compass/browser/sidebar/sidebar_node.h"
#include "compass/browser/sidebar/space_list.h"
#include "compass/browser/sidebar/space_model.h"
#include "compass/browser/window_sync/live_tab_registry.h"
#include "compass/browser/window_sync/space_directory.h"
#include "compass/browser/window_sync/space_service.h"
#include "compass/browser/window_sync/tab_strip_bridge.h"
#include "compass/browser/window_sync/two_profile_test.h"
#include "compass/browser/window_sync/window_features.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "extensions/browser/extension_registry.h"
#include "extensions/common/extension_builder.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace compass {
namespace {

using ::testing::ElementsAre;

class MoveEntryToProfileTest : public TwoProfileTest {
 protected:
  void SetUp() override {
    TwoProfileTest::SetUp();
    ListOther();
    home_ = &list().active_space();
  }

  SidebarNode* TodayEntry(size_t index) {
    return home_->today_root()->children()[index].get();
  }

  void MoveToOther(const SidebarNode& entry) {
    MoveEntryToProfile(profile(), entry, {other_profile_, other_home_});
    Settle();
  }

  // The live tab of |node| in the other profile, or null.
  tabs::TabInterface* OtherTab(const SidebarNode* node) {
    return SpaceService::Get(other_profile_)->registry().GetTab(node);
  }

  raw_ptr<SpaceModel> home_ = nullptr;
};

TEST_F(MoveEntryToProfileTest, ATabReopensThereInTheBackground) {
  OpenTabs(browser(), {"a.test", "b.test"});
  other_home_->AddTab(other_home_->today_root(), 0, GURL("https://x.test/"),
                      u"X");
  SidebarNode* entry = TodayEntry(1);
  const base::Uuid id = entry->id();
  home_->SetCustomTitle(entry, u"Mine");

  MoveToOther(*entry);

  // The same entry, at the end of Today there.
  ASSERT_EQ(other_home_->today_root()->children().size(), 2u);
  SidebarNode* moved = other_home_->today_root()->children()[1].get();
  EXPECT_EQ(moved->id(), id);
  EXPECT_EQ(moved->custom_title(), u"Mine");
  EXPECT_EQ(moved->url(), GURL("https://b.test/"));
  // Its page loads there, with that profile.
  tabs::TabInterface* tab = OtherTab(moved);
  ASSERT_TRUE(tab);
  EXPECT_EQ(tab->GetContents()->GetBrowserContext(), other_profile_.get());
  EXPECT_EQ(tab->GetContents()->GetVisibleURL(), GURL("https://b.test/"));
  // The original closed, and left no entry; the window kept its space.
  EXPECT_EQ(home_->today_root()->children().size(), 1u);
  EXPECT_THAT(Hosts(browser()->GetTabStripModel()), ElementsAre("a.test"));
  EXPECT_EQ(&WindowFeatures::From(browser())->space_model(), home_.get());
  EXPECT_FALSE(swapped());
}

TEST_F(MoveEntryToProfileTest, TheShownTabGivesWayToAnother) {
  OpenTabs(browser(), {"a.test", "b.test", "c.test"});
  browser()->GetTabStripModel()->ActivateTabAt(1);

  MoveToOther(*TodayEntry(1));

  EXPECT_THAT(Hosts(browser()->GetTabStripModel()),
              ElementsAre("a.test", "c.test"));
  EXPECT_EQ(browser()->GetTabStripModel()->active_index(), 0);
}

TEST_F(MoveEntryToProfileTest, TheOnlyTabLeavesAnEmptyOne) {
  OpenTabs(browser(), {"a.test"});

  MoveToOther(*TodayEntry(0));

  EXPECT_EQ(browser()->GetTabStripModel()->count(), 1);
  EXPECT_TRUE(home_->today_root()->children().empty());
  EXPECT_EQ(other_home_->today_root()->children().size(), 1u);
}

TEST_F(MoveEntryToProfileTest, APinnedTabStaysPinnedWithItsUrl) {
  other_home_->AddTab(other_home_->pinned_root(), 0, GURL("https://x.test/"),
                      u"X");
  OpenTabs(browser(), {"a.test", "b.test"});
  SidebarNode* entry = TodayEntry(1);
  home_->Move(entry, home_->pinned_root(), 0);
  home_->SetSavedUrl(entry, GURL("https://b.test/start"), u"Start");
  home_->SetCustomTitle(entry, u"Mine");
  Settle();

  MoveToOther(*entry);

  ASSERT_EQ(other_home_->pinned_root()->children().size(), 2u);
  SidebarNode* moved = other_home_->pinned_root()->children()[1].get();
  EXPECT_EQ(moved->saved_url(), GURL("https://b.test/start"));
  EXPECT_EQ(moved->custom_title(), u"Mine");
  // Its page is the one it showed, not the pinned one.
  ASSERT_TRUE(OtherTab(moved));
  EXPECT_EQ(OtherTab(moved)->GetContents()->GetVisibleURL(),
            GURL("https://b.test/"));
  EXPECT_TRUE(home_->pinned_root()->children().empty());
}

TEST_F(MoveEntryToProfileTest, AnUnloadedEntryStaysUnloaded) {
  SidebarNode* entry = home_->AddTab(home_->today_root(), 0,
                                     GURL("https://a.test/"), u"A");

  MoveToOther(*entry);

  ASSERT_EQ(other_home_->today_root()->children().size(), 1u);
  EXPECT_FALSE(OtherTab(other_home_->today_root()->children()[0].get()));
  EXPECT_TRUE(home_->today_root()->children().empty());
}

TEST_F(MoveEntryToProfileTest, AFolderArrivesUnloaded) {
  OpenTabs(browser(), {"a.test", "b.test"});
  SidebarNode* folder = home_->AddFolder(home_->pinned_root(), 0, u"Folder");
  SidebarNode* tab = TodayEntry(1);
  home_->Move(tab, folder, 0);
  home_->AddTab(folder, 1, GURL("https://c.test/"), u"C");
  Settle();

  MoveToOther(*folder);

  ASSERT_EQ(other_home_->pinned_root()->children().size(), 1u);
  SidebarNode* moved = other_home_->pinned_root()->children()[0].get();
  EXPECT_EQ(moved->title(), u"Folder");
  ASSERT_EQ(moved->children().size(), 2u);
  EXPECT_EQ(moved->children()[0]->url(), GURL("https://b.test/"));
  EXPECT_FALSE(OtherTab(moved->children()[0].get()));
  EXPECT_THAT(Hosts(browser()->GetTabStripModel()), ElementsAre("a.test"));
}

TEST_F(MoveEntryToProfileTest, ASplitKeepsItsPanes) {
  OpenTabs(browser(), {"a.test", "b.test", "c.test"});
  SidebarNode* split = home_->Split(TodayEntry(1), TodayEntry(2));
  ASSERT_TRUE(split);
  Settle();

  MoveToOther(*split);

  ASSERT_EQ(other_home_->today_root()->children().size(), 1u);
  SidebarNode* moved = other_home_->today_root()->children()[0].get();
  ASSERT_EQ(moved->type(), SidebarNode::Type::kSplit);
  ASSERT_EQ(moved->children().size(), 2u);
  EXPECT_TRUE(OtherTab(moved->children()[0].get()));
  EXPECT_TRUE(OtherTab(moved->children()[1].get()));
  EXPECT_THAT(Hosts(browser()->GetTabStripModel()), ElementsAre("a.test"));
}

TEST_F(MoveEntryToProfileTest, OpensInAWindowThatShowsTheSpace) {
  std::unique_ptr<BrowserWindowInterface> other_window = CreateBrowser(
      other_profile_, BrowserWindowInterface::TYPE_NORMAL, false);
  Settle();
  ASSERT_EQ(&WindowFeatures::From(other_window.get())->space_model(),
            other_home_.get());
  OpenTabs(other_window.get(), {"x.test"});
  OpenTabs(browser(), {"a.test", "b.test"});

  MoveToOther(*TodayEntry(1));

  TabStripModel* strip = other_window->GetTabStripModel();
  ASSERT_EQ(strip->count(), 2);
  EXPECT_EQ(strip->GetActiveWebContents()->GetVisibleURL(),
            GURL("https://x.test/"));
  SidebarNode* moved = other_home_->today_root()->children().back().get();
  EXPECT_EQ(moved->url(), GURL("https://b.test/"));
  ASSERT_TRUE(OtherTab(moved));
  EXPECT_EQ(OtherTab(moved)->GetBrowserWindowInterface(), other_window.get());

  strip->CloseAllTabs();
}

TEST_F(MoveEntryToProfileTest, NothingMovesOffTheRecordOrWithinAProfile) {
  SidebarNode* entry = home_->AddTab(home_->today_root(), 0,
                                     GURL("https://a.test/"), u"A");
  SpaceModel* work = list().AddSpace(1, u"Work");
  MoveEntryToProfile(profile(), *entry, {profile(), work});
  Settle();
  EXPECT_EQ(home_->today_root()->children().size(), 1u);

  Profile* incognito = profile()->GetPrimaryOTRProfile(/*create=*/true);
  SpaceModel& theirs =
      SpaceService::Get(incognito)->space_list().active_space();
  MoveEntryToProfile(profile(), *entry, {incognito, &theirs});
  Settle();
  EXPECT_EQ(home_->today_root()->children().size(), 1u);
}

TEST_F(MoveEntryToProfileTest, KnowsWhichPagesCanReopen) {
  for (const char* url :
       {"https://a.test/", "http://a.test/", "chrome://settings/",
        "file:///tmp/a.html", "about:blank", "data:text/html,hi"}) {
    EXPECT_TRUE(CanReopenInProfile(GURL(url), other_profile_)) << url;
  }
  EXPECT_TRUE(CanReopenInProfile(GURL(), other_profile_));
  EXPECT_FALSE(CanReopenInProfile(
      GURL("blob:https://a.test/7f3d2a52-4b0f-4a3f-9d8f-3f0f6ec4f0c1"),
      other_profile_));

  // An extension's page needs the extension there too.
  scoped_refptr<const extensions::Extension> extension =
      extensions::ExtensionBuilder("Test").Build();
  const GURL page = extension->GetResourceURL("page.html");
  EXPECT_FALSE(CanReopenInProfile(page, other_profile_));
  extensions::ExtensionRegistry::Get(other_profile_)->AddEnabled(extension);
  EXPECT_TRUE(CanReopenInProfile(page, other_profile_));

  // Folders always go; a split only if each pane does.
  SidebarNode* a = home_->AddTab(home_->today_root(), 0, page, u"Page");
  SidebarNode* b =
      home_->AddTab(home_->today_root(), 1, GURL("https://b.test/"), u"B");
  EXPECT_FALSE(CanMoveEntryToProfile(*a, profile()));
  EXPECT_TRUE(CanMoveEntryToProfile(*b, profile()));
  SidebarNode* split = home_->Split(a, b);
  ASSERT_TRUE(split);
  EXPECT_FALSE(CanMoveEntryToProfile(*split, profile()));
  EXPECT_TRUE(CanMoveEntryToProfile(*split, other_profile_));
  EXPECT_FALSE(CanMoveEntryToProfile(*home_->today_root(), other_profile_));
}

}  // namespace
}  // namespace compass
