// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// What Chrome's session restore brings back, and into which space. See
// docs/design/spaces.md, "Startup".

#include <string>
#include <string_view>
#include <vector>

#include "base/run_loop.h"
#include "base/strings/strcat.h"
#include "base/test/run_until.h"
#include "chrome/browser/prefs/session_startup_pref.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/create_browser_window.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "compass/browser/sidebar/sidebar_node.h"
#include "compass/browser/sidebar/sidebar_store.h"
#include "compass/browser/sidebar/space_list.h"
#include "compass/browser/sidebar/space_model.h"
#include "compass/browser/ui/views/little_window/little_window.h"
#include "compass/browser/window_sync/empty_tab.h"
#include "compass/browser/window_sync/live_tab_registry.h"
#include "compass/browser/window_sync/space_service.h"
#include "compass/browser/window_sync/tab_strip_bridge.h"
#include "compass/browser/window_sync/window_features.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/gfx/geometry/point.h"
#include "url/gurl.h"

namespace compass {
namespace {

using ::testing::ElementsAre;
using ::testing::IsEmpty;
using ::testing::UnorderedElementsAre;

GURL Page(std::string_view name) {
  return GURL(base::StrCat({"data:text/html,", name}));
}

// The names of Page()s, for |url|.
std::string NameOf(const GURL& url) {
  return std::string(url.GetContent().substr(url.GetContent().find(',') + 1));
}

// The pages under |parent|, in order.
std::vector<std::string> Pages(const SidebarNode* parent) {
  std::vector<std::string> names;
  for (const auto& child : parent->children()) {
    names.push_back(NameOf(child->url()));
  }
  return names;
}

// The pages of |window|'s tabs, left to right.
std::vector<std::string> Pages(BrowserWindowInterface* window) {
  std::vector<std::string> names;
  TabStripModel* strip = window->GetTabStripModel();
  for (int i = 0; i < strip->count(); ++i) {
    names.push_back(NameOf(strip->GetWebContentsAt(i)->GetVisibleURL()));
  }
  return names;
}

class SessionSpacesBrowserTest : public InProcessBrowserTest {
 protected:
  SessionSpacesBrowserTest() {
    // The second start shows what the first left.
    set_open_about_blank_on_browser_launch(false);
  }

  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    ASSERT_TRUE(base::test::RunUntil([&] { return service().loaded(); }));
  }

  // The profile starts with what was open last, from here on.
  void ContinueWhereLeftOff() {
    SessionStartupPref::SetStartupPref(
        profile(), SessionStartupPref(SessionStartupPref::LAST));
  }

  // Shows |name| in the window's tab, or in a new one.
  void Show(BrowserWindowInterface* window, std::string_view name) {
    ASSERT_TRUE(ui_test_utils::NavigateToURL(window, Page(name)));
  }
  void Open(BrowserWindowInterface* window, std::string_view name) {
    ui_test_utils::NavigateToURLWithDisposition(
        window, Page(name), WindowOpenDisposition::kNewForegroundTab,
        ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP);
  }

  // The normal window that shows |space|, or null.
  BrowserWindowInterface* WindowShowing(const SpaceModel& space) {
    BrowserWindowInterface* found = nullptr;
    GlobalBrowserCollection::GetInstance()->ForEach(
        [&](BrowserWindowInterface* window) {
          WindowFeatures* features = WindowFeatures::From(window);
          if (window->GetType() == BrowserWindowInterface::TYPE_NORMAL &&
              features && &features->space_model() == &space) {
            found = window;
          }
          return !found;
        });
    return found;
  }

  SpaceModel* FindSpace(std::u16string_view name) {
    for (const auto& space : list().spaces()) {
      if (space->name() == name) {
        return space.get();
      }
    }
    return nullptr;
  }

  Profile* profile() { return browser()->GetProfile(); }
  SpaceService& service() { return *SpaceService::Get(profile()); }
  SpaceList& list() { return service().space_list(); }
  WindowFeatures& features() { return *WindowFeatures::From(browser()); }
};

// The tabs of a space the window left wait in the parking window, which isn't
// in the session. They don't come back as new tabs of the space it shows.
IN_PROC_BROWSER_TEST_F(SessionSpacesBrowserTest, PRE_ParkedTabs) {
  ContinueWhereLeftOff();
  list().active_space().SetName(u"Home");
  Show(browser(), "one");
  Open(browser(), "two");
  features().SwitchToSpace(*list().AddSpace(1, u"Work"));
  Show(browser(), "three");
  EXPECT_THAT(Pages(FindSpace(u"Home")->today_root()),
              UnorderedElementsAre("one", "two"));
  EXPECT_THAT(Pages(FindSpace(u"Work")->today_root()), ElementsAre("three"));
}

IN_PROC_BROWSER_TEST_F(SessionSpacesBrowserTest, ParkedTabs) {
  SpaceModel* home = FindSpace(u"Home");
  SpaceModel* work = FindSpace(u"Work");
  ASSERT_TRUE(home);
  ASSERT_TRUE(work);
  EXPECT_EQ(&features().space_model(), work);
  EXPECT_THAT(Pages(work->today_root()), ElementsAre("three"));
  EXPECT_THAT(Pages(home->today_root()), UnorderedElementsAre("one", "two"));
  EXPECT_THAT(Pages(browser()), ElementsAre("three"));
  for (const auto& entry : home->today_root()->children()) {
    EXPECT_FALSE(service().registry().GetTab(entry.get()));
  }
}

// A tab that was parked and came back is in the session with its history.
IN_PROC_BROWSER_TEST_F(SessionSpacesBrowserTest, PRE_TabBackFromParking) {
  ContinueWhereLeftOff();
  list().active_space().SetName(u"Home");
  Show(browser(), "one");
  Show(browser(), "two");
  SpaceModel* work = list().AddSpace(1, u"Work");
  features().SwitchToSpace(*work);
  Show(browser(), "three");
  features().SwitchToSpace(*FindSpace(u"Home"));
  ASSERT_THAT(Pages(browser()), ElementsAre("two"));
}

IN_PROC_BROWSER_TEST_F(SessionSpacesBrowserTest, TabBackFromParking) {
  EXPECT_EQ(&features().space_model(), FindSpace(u"Home"));
  EXPECT_THAT(Pages(FindSpace(u"Home")->today_root()), ElementsAre("two"));
  EXPECT_THAT(Pages(FindSpace(u"Work")->today_root()), ElementsAre("three"));
  ASSERT_THAT(Pages(browser()), ElementsAre("two"));
  content::NavigationController& controller =
      browser()->GetTabStripModel()->GetWebContentsAt(0)->GetController();
  ASSERT_TRUE(controller.CanGoBack());
  EXPECT_EQ(controller.GetEntryAtOffset(-1)->GetURL(), Page("one"));
}

// Each window comes back on the space it showed, whichever was used last.
IN_PROC_BROWSER_TEST_F(SessionSpacesBrowserTest, PRE_TwoWindows) {
  ContinueWhereLeftOff();
  SpaceModel& home = list().active_space();
  home.SetName(u"Home");
  Show(browser(), "one");
  Open(browser(), "two");
  SpaceModel* work = list().AddSpace(1, u"Work");
  BrowserWindowInterface* second = CreateBrowser(profile());
  WindowFeatures::From(second)->SwitchToSpace(*work);
  Show(second, "three");
  Open(second, "four");
  EXPECT_THAT(Pages(home.today_root()), UnorderedElementsAre("one", "two"));
  EXPECT_THAT(Pages(work->today_root()), UnorderedElementsAre("three", "four"));
}

IN_PROC_BROWSER_TEST_F(SessionSpacesBrowserTest, TwoWindows) {
  SpaceModel* home = FindSpace(u"Home");
  SpaceModel* work = FindSpace(u"Work");
  EXPECT_THAT(Pages(home->today_root()), UnorderedElementsAre("one", "two"));
  EXPECT_THAT(Pages(work->today_root()), UnorderedElementsAre("three", "four"));
  BrowserWindowInterface* home_window = WindowShowing(*home);
  BrowserWindowInterface* work_window = WindowShowing(*work);
  ASSERT_TRUE(home_window);
  ASSERT_TRUE(work_window);
  EXPECT_THAT(Pages(home_window), UnorderedElementsAre("one", "two"));
  EXPECT_THAT(Pages(work_window), UnorderedElementsAre("three", "four"));
  // The tab each showed.
  EXPECT_EQ(
      home_window->GetTabStripModel()->GetActiveWebContents()->GetVisibleURL(),
      Page("two"));
  EXPECT_EQ(
      work_window->GetTabStripModel()->GetActiveWebContents()->GetVisibleURL(),
      Page("four"));
}

// A window that showed a favorite shows it again, on its own space.
IN_PROC_BROWSER_TEST_F(SessionSpacesBrowserTest, PRE_AWindowShowingAFavorite) {
  ContinueWhereLeftOff();
  SpaceModel& home = list().active_space();
  home.SetName(u"Home");
  Show(browser(), "one");
  Open(browser(), "two");
  SpaceModel* work = list().AddSpace(1, u"Work");
  BrowserWindowInterface* second = CreateBrowser(profile());
  WindowFeatures::From(second)->SwitchToSpace(*work);
  Show(second, "three");
  Open(second, "four");
  Open(second, "favorite");
  SidebarNode* node =
      service().registry().GetNode(second->GetTabStripModel()->GetActiveTab());
  ASSERT_TRUE(node);
  SpaceModel& favorites = list().favorites();
  MoveEntry(profile(), node, favorites, favorites.pinned_root(), 0);
  EXPECT_THAT(Pages(favorites.pinned_root()), ElementsAre("favorite"));
}

IN_PROC_BROWSER_TEST_F(SessionSpacesBrowserTest, AWindowShowingAFavorite) {
  EXPECT_THAT(Pages(list().favorites().pinned_root()), ElementsAre("favorite"));
  BrowserWindowInterface* window = WindowShowing(*FindSpace(u"Work"));
  ASSERT_TRUE(window);
  EXPECT_EQ(window->GetTabStripModel()->GetActiveWebContents()->GetVisibleURL(),
            Page("favorite"));
  EXPECT_THAT(Pages(FindSpace(u"Home")->today_root()),
              UnorderedElementsAre("one", "two"));
  EXPECT_THAT(Pages(FindSpace(u"Work")->today_root()),
              UnorderedElementsAre("three", "four"));
}

// A tab dragged out into a little window left the session with it.
IN_PROC_BROWSER_TEST_F(SessionSpacesBrowserTest, PRE_ATabDraggedOut) {
  ContinueWhereLeftOff();
  Show(browser(), "one");
  Open(browser(), "two");
  BrowserWindowInterface* little = OpenTabInLittleWindowAt(
      profile(),
      features().tab_strip_bridge().ReleaseTab(
          browser()->GetTabStripModel()->GetActiveTab()),
      gfx::Point(300, 300));
  ASSERT_TRUE(little);
  EXPECT_THAT(Pages(list().active_space().today_root()), ElementsAre("one"));
}

IN_PROC_BROWSER_TEST_F(SessionSpacesBrowserTest, ATabDraggedOut) {
  EXPECT_THAT(Pages(browser()), ElementsAre("one"));
  EXPECT_THAT(Pages(list().active_space().today_root()), ElementsAre("one"));
}

// A window whose last tab closed stays open, on the empty tab. A new window
// then doesn't bring a second copy of the session.
IN_PROC_BROWSER_TEST_F(SessionSpacesBrowserTest, NewWindowAfterTheLastTab) {
  ContinueWhereLeftOff();
  Show(browser(), "one");
  TabStripModel* strip = browser()->GetTabStripModel();
  strip->CloseWebContentsAt(0, TabCloseTypes::CLOSE_USER_GESTURE);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return strip->count() == 1 && IsEmptyTab(strip->GetTabAtIndex(0));
  }));
  Open(browser(), "two");

  chrome::NewWindow(browser());
  auto count_windows = [&] {
    int count = 0;
    GlobalBrowserCollection::GetInstance()->ForEach(
        [&](BrowserWindowInterface* window) {
          count += window->GetType() == BrowserWindowInterface::TYPE_NORMAL;
          return true;
        });
    return count;
  };
  ASSERT_TRUE(base::test::RunUntil([&] { return count_windows() > 1; }));
  base::RunLoop().RunUntilIdle();
  EXPECT_EQ(count_windows(), 2);
  EXPECT_THAT(Pages(list().active_space().today_root()), ElementsAre("two"));
}

}  // namespace
}  // namespace compass
