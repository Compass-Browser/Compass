// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/window_sync/move_entry_to_profile.h"

#include "base/memory/raw_ptr.h"
#include "base/run_loop.h"
#include "base/test/run_until.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/profiles/profile_test_util.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "compass/browser/sidebar/sidebar_node.h"
#include "compass/browser/sidebar/space_list.h"
#include "compass/browser/sidebar/space_model.h"
#include "compass/browser/window_sync/live_tab_registry.h"
#include "compass/browser/window_sync/space_directory.h"
#include "compass/browser/window_sync/space_service.h"
#include "compass/browser/window_sync/window_features.h"
#include "components/javascript_dialogs/app_modal_dialog_controller.h"
#include "components/javascript_dialogs/app_modal_dialog_view.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "net/dns/mock_host_resolver.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/base/window_open_disposition.h"
#include "url/gurl.h"

namespace compass {
namespace {

// Real pages moved to a space of another profile (docs/design/spaces.md,
// "Moving entries to another profile"). The rest is in
// move_entry_to_profile_unittest.cc.
class MoveEntryToProfileBrowserTest : public InProcessBrowserTest {
 protected:
  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    host_resolver()->AddRule("*", "127.0.0.1");
    ASSERT_TRUE(embedded_test_server()->Start());
    profile_ = browser()->GetProfile();
    home_ = &SpaceService::Get(profile_)->space_list().active_space();
    ProfileManager* manager = g_browser_process->profile_manager();
    other_ = &profiles::testing::CreateProfileSync(
        manager, manager->GenerateNextProfileDirectoryPath());
    SpaceDirectory::Get()->List(other_);
    // Its spaces are its file's, once that's in.
    ASSERT_TRUE(base::test::RunUntil(
        [] { return SpaceDirectory::Get()->IsLoaded(); }));
    work_ = &SpaceService::Get(other_)->space_list().active_space();
  }

  void TearDownOnMainThread() override {
    profile_ = nullptr;
    other_ = nullptr;
    home_ = nullptr;
    work_ = nullptr;
    InProcessBrowserTest::TearDownOnMainThread();
  }

  // Opens |path| in a new tab in front. Returns its entry.
  SidebarNode* Open(const char* path) {
    const GURL url = embedded_test_server()->GetURL("a.test", path);
    EXPECT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
        browser(), url, WindowOpenDisposition::kNewForegroundTab,
        ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));
    return SpaceService::Get(profile_)->registry().GetNode(
        browser()->GetTabStripModel()->GetActiveTab());
  }

  TabStripModel* strip() { return browser()->GetTabStripModel(); }
  size_t HomeEntries() { return home_->today_root()->children().size(); }
  size_t WorkEntries() { return work_->today_root()->children().size(); }

  // Waits for the page of Work's last entry, loaded in its profile.
  void ExpectReopened(const GURL& url) {
    ASSERT_GT(WorkEntries(), 0u);
    SidebarNode* moved = work_->today_root()->children().back().get();
    tabs::TabInterface* tab =
        SpaceService::Get(other_)->registry().GetTab(moved);
    ASSERT_TRUE(tab);
    EXPECT_EQ(tab->GetContents()->GetBrowserContext(), other_.get());
    ASSERT_TRUE(content::WaitForLoadStop(tab->GetContents()));
    EXPECT_EQ(tab->GetContents()->GetLastCommittedURL(), url);
    EXPECT_EQ(moved->url(), url);
  }

  raw_ptr<Profile> profile_ = nullptr;
  raw_ptr<Profile> other_ = nullptr;
  raw_ptr<SpaceModel> home_ = nullptr;
  raw_ptr<SpaceModel> work_ = nullptr;
};

IN_PROC_BROWSER_TEST_F(MoveEntryToProfileBrowserTest, ThePageLoadsThere) {
  SidebarNode* entry = Open("/title1.html");
  ASSERT_TRUE(entry);
  const GURL url = entry->url();
  const int tabs = strip()->count();
  const size_t entries = HomeEntries();
  content::WebContentsDestroyedWatcher closed(strip()->GetActiveWebContents());

  MoveEntryToProfile(profile_, *entry, {other_, work_});
  closed.Wait();

  ExpectReopened(url);
  EXPECT_EQ(strip()->count(), tabs - 1);
  EXPECT_EQ(HomeEntries(), entries - 1);
  // The window stays where it was.
  EXPECT_EQ(&WindowFeatures::From(browser())->space_model(), home_.get());
}

// A space given to a new profile, without sync: that profile is made here, not
// by the maker sync sets, and the space moves into it.
IN_PROC_BROWSER_TEST_F(MoveEntryToProfileBrowserTest,
                       ASpaceMovesIntoANewProfile) {
  SpaceModel* space =
      SpaceService::Get(profile_)->space_list().AddSpace(1, u"Office");
  space->AddTab(space->pinned_root(), 0, GURL("https://o.test/"), u"O");
  const base::Uuid id = space->id();

  AssignSpaceToProfile(id, std::nullopt);

  SpaceDirectory* directory = SpaceDirectory::Get();
  ASSERT_TRUE(base::test::RunUntil([&] {
    const SpaceDirectory::Entry entry = directory->FindSpace(id);
    return entry.space && entry.profile != profile_;
  }));
  const SpaceDirectory::Entry entry = directory->FindSpace(id);
  EXPECT_NE(entry.profile, other_);
  EXPECT_TRUE(directory->IsListed(entry.profile));
  EXPECT_EQ(entry.space->name(), u"Office");
  EXPECT_EQ(entry.space->pinned_root()->children().size(), 1u);
  // Without the empty space the profile started with.
  EXPECT_EQ(SpaceService::Get(entry.profile)->space_list().spaces().size(), 1u);
}

IN_PROC_BROWSER_TEST_F(MoveEntryToProfileBrowserTest, APageThatAsksCanStay) {
  SidebarNode* entry = Open("/beforeunload.html");
  ASSERT_TRUE(entry);
  const GURL url = entry->url();
  const int tabs = strip()->count();
  const size_t entries = HomeEntries();
  content::WebContents* page = strip()->GetActiveWebContents();
  content::PrepContentsForBeforeUnloadTest(page);

  MoveEntryToProfile(profile_, *entry, {other_, work_});
  ui_test_utils::WaitForAppModalDialog()->view()->CancelAppModalDialog();
  ASSERT_TRUE(content::ExecJs(page, "true"));
  base::RunLoop().RunUntilIdle();

  // As if nothing had been asked.
  EXPECT_EQ(WorkEntries(), 0u);
  EXPECT_EQ(HomeEntries(), entries);
  EXPECT_EQ(strip()->count(), tabs);
  EXPECT_EQ(SpaceService::Get(profile_)->registry().GetNode(
                strip()->GetActiveTab()),
            entry);

  content::PrepContentsForBeforeUnloadTest(page);
  content::WebContentsDestroyedWatcher closed(page);
  MoveEntryToProfile(profile_, *entry, {other_, work_});
  ui_test_utils::WaitForAppModalDialog()->view()->AcceptAppModalDialog();
  closed.Wait();

  ASSERT_TRUE(base::test::RunUntil([&] { return WorkEntries() == 1u; }));
  ExpectReopened(url);
  // One entry left, and the closing tab made no new one.
  EXPECT_EQ(HomeEntries(), entries - 1);
  EXPECT_EQ(strip()->count(), tabs - 1);
}

// Two panes that both ask: the first agrees and closes, then the user stays
// on the second. The split stays, and the first pane's page comes back.
IN_PROC_BROWSER_TEST_F(MoveEntryToProfileBrowserTest,
                       ASplitStaysIfOnePageStays) {
  SidebarNode* first = Open("/beforeunload.html");
  content::WebContents* first_page = strip()->GetActiveWebContents();
  SidebarNode* second = Open("/beforeunload.html?2");
  content::WebContents* second_page = strip()->GetActiveWebContents();
  ASSERT_TRUE(first);
  ASSERT_TRUE(second);
  SidebarNode* split = home_->Split(first, second);
  ASSERT_TRUE(split);
  const base::Uuid first_id = first->id();
  base::RunLoop().RunUntilIdle();
  content::PrepContentsForBeforeUnloadTest(first_page);
  content::PrepContentsForBeforeUnloadTest(second_page);

  MoveEntryToProfile(profile_, *split, {other_, work_});
  ui_test_utils::WaitForAppModalDialog()->view()->AcceptAppModalDialog();
  ui_test_utils::WaitForAppModalDialog()->view()->CancelAppModalDialog();

  LiveTabRegistry& registry = SpaceService::Get(profile_)->registry();
  EXPECT_TRUE(base::test::RunUntil([&] {
    SidebarNode* node = home_->FindById(first_id);
    return node && registry.GetTab(node);
  }));
  EXPECT_EQ(WorkEntries(), 0u);
  SidebarNode* node = home_->FindById(first_id);
  ASSERT_TRUE(node);
  EXPECT_EQ(node->parent()->type(), SidebarNode::Type::kSplit);
  EXPECT_EQ(node->parent()->children().size(), 2u);
  // The second page still would ask: not when the test closes its window.
  ASSERT_NE(strip()->GetIndexOfWebContents(second_page), TabStripModel::kNoTab);
  EXPECT_TRUE(content::ExecJs(second_page, "window.onbeforeunload = null"));
}

}  // namespace
}  // namespace compass
