// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Links from other apps, and little windows' pages, in spaces of another
// profile (docs/design/link-routing.md, "Several profiles"; docs/design/
// little-window.md, "Other profiles' spaces").

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/run_loop.h"
#include "base/test/run_until.h"
#include "base/uuid.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/chrome_browser_main.h"
#include "chrome/browser/chrome_browser_main_extra_parts.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/profiles/profile_test_util.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/browser/ui/startup/startup_tab.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/test/base/ui_test_utils.h"
#include "compass/browser/sidebar/link_rules.h"
#include "compass/browser/sidebar/sidebar_node.h"
#include "compass/browser/sidebar/sidebar_store.h"
#include "compass/browser/sidebar/space_list.h"
#include "compass/browser/sidebar/space_model.h"
#include "compass/browser/ui/views/little_window/little_window.h"
#include "compass/browser/ui/views/little_window/little_window_browsertest.h"
#include "compass/browser/window_sync/space_directory.h"
#include "compass/browser/window_sync/space_service.h"
#include "compass/browser/window_sync/window_features.h"
#include "components/javascript_dialogs/app_modal_dialog_controller.h"
#include "components/javascript_dialogs/app_modal_dialog_view.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/test_launcher.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/base/base_window.h"
#include "ui/menus/simple_menu_model.h"
#include "url/gurl.h"

namespace compass {
namespace {

using ::testing::ElementsAre;

bool TodayHas(const SpaceModel& space, const GURL& url) {
  for (const auto& entry : space.today_root()->children()) {
    if (entry->url() == url) {
      return true;
    }
  }
  return false;
}

// The normal window that shows |space|, or null.
BrowserWindowInterface* FindWindowOn(const SpaceModel& space) {
  BrowserWindowInterface* found = nullptr;
  GlobalBrowserCollection::GetInstance()->ForEach(
      [&](BrowserWindowInterface* window) {
        WindowFeatures* features = WindowFeatures::From(window);
        if (window->GetType() == BrowserWindowInterface::TYPE_NORMAL &&
            features && !features->standby() && !features->swapped_away() &&
            !features->is_parking_window() &&
            &features->space_model() == &space) {
          found = window;
        }
        return !found;
      });
  return found;
}

std::vector<std::u16string> Labels(const ui::MenuModel& menu) {
  std::vector<std::u16string> labels;
  for (size_t i = 0; i < menu.GetItemCount(); ++i) {
    labels.push_back(menu.GetLabelAt(i));
  }
  return labels;
}

// The window's profile has the space Home; another one, "Office", the space
// Work.
class OtherProfileLinksBrowserTest : public LittleWindowBrowserTest {
 protected:
  void SetUpOnMainThread() override {
    LittleWindowBrowserTest::SetUpOnMainThread();
    profile_ = browser()->GetProfile();
    home_ = &SpaceService::Get(profile_)->space_list().active_space();
    home_->SetName(u"Home");
    ProfileManager* manager = g_browser_process->profile_manager();
    other_ = &profiles::testing::CreateProfileSync(
        manager, manager->GenerateNextProfileDirectoryPath());
    SpaceDirectory::Get()->List(other_);
    // Its spaces are its file's, once that's in.
    ASSERT_TRUE(base::test::RunUntil(
        [] { return SpaceDirectory::Get()->IsLoaded(); }));
    work_ = &SpaceService::Get(other_)->space_list().active_space();
    work_->SetName(u"Work");
  }

  void TearDownOnMainThread() override {
    profile_ = nullptr;
    other_ = nullptr;
    home_ = nullptr;
    work_ = nullptr;
    LittleWindowBrowserTest::TearDownOnMainThread();
  }

  GURL Url(const char* host, const char* path = "/title1.html") {
    return embedded_test_server()->GetURL(host, path);
  }

  SpaceList& other_list() { return SpaceService::Get(other_)->space_list(); }

  // The window is on Work now, with |url| in front, in the other profile.
  void ExpectOpenedInWork(const GURL& url) {
    ASSERT_TRUE(base::test::RunUntil([&] { return TodayHas(*work_, url); }));
    BrowserWindowInterface* window = FindWindowOn(*work_);
    ASSERT_TRUE(window);
    EXPECT_EQ(window->GetProfile(), other_.get());
    content::WebContents* page =
        window->GetTabStripModel()->GetActiveWebContents();
    ASSERT_TRUE(page);
    ASSERT_TRUE(content::WaitForLoadStop(page));
    EXPECT_EQ(page->GetLastCommittedURL(), url);
    EXPECT_EQ(page->GetBrowserContext(), other_.get());
  }

  raw_ptr<Profile> profile_ = nullptr;
  raw_ptr<Profile> other_ = nullptr;
  raw_ptr<SpaceModel> home_ = nullptr;
  raw_ptr<SpaceModel> work_ = nullptr;
};

// #75: last in Home, a link that a rule of the other profile takes opens in
// Work with that profile, in the same native window.
IN_PROC_BROWSER_TEST_F(OtherProfileLinksBrowserTest,
                       ALinkOpensInTheOtherProfilesSpace) {
  ASSERT_TRUE(other_list().SetLinkRule("github.test", work_->id()));
  const gfx::NativeWindow native = browser()->GetWindow()->GetNativeWindow();
  const GURL url = Url("gist.github.test");

  OpenLinksFromAnotherApp({url});

  ExpectOpenedInWork(url);
  BrowserWindowInterface* window = FindWindowOn(*work_);
  ASSERT_TRUE(window);
  EXPECT_TRUE(base::test::RunUntil([&] {
    return window->GetWindow()->GetNativeWindow() == native;
  }));
  EXPECT_FALSE(FindWindowOn(*home_));
  EXPECT_FALSE(FindLittleWindow());
  EXPECT_FALSE(TodayHas(*home_, url));
}

// Without a rule anywhere, a little window of the last used profile.
IN_PROC_BROWSER_TEST_F(OtherProfileLinksBrowserTest,
                       OtherLinksStayInALittleWindow) {
  ASSERT_TRUE(other_list().SetLinkRule("github.test", work_->id()));
  const GURL url = Url("example.test");

  OpenLinksFromAnotherApp({url});

  ASSERT_TRUE(base::test::RunUntil([&] { return FindLittleWindow(); }));
  EXPECT_EQ(FindLittleWindow()->GetProfile(), profile_.get());
  EXPECT_EQ(FindWindowOn(*home_), browser());
}

// The little window's menu: each profile's spaces under its name, here and in
// "Always Open", which makes the rule in the profile of the space.
IN_PROC_BROWSER_TEST_F(OtherProfileLinksBrowserTest,
                       TheLittleWindowsMenuListsEveryProfilesSpaces) {
  const GURL url = Url("github.test");
  // Its rule goes to Home now.
  SpaceList& own_list = SpaceService::Get(profile_)->space_list();
  ASSERT_TRUE(own_list.SetLinkRule("github.test", home_->id()));
  BrowserWindowInterface* little = OpenLittleWindow(profile_, url);
  ASSERT_TRUE(little);
  ASSERT_TRUE(content::WaitForLoadStop(PageOf(little)));

  ui::SimpleMenuModel* menu = BuildLittleWindowSpaceMenuForTesting(little);
  ASSERT_TRUE(menu);
  const std::u16string own_name = SpaceDirectory::GetProfileName(profile_);
  const std::u16string other_name = SpaceDirectory::GetProfileName(other_);
  ASSERT_EQ(menu->GetItemCount(), 6u);
  EXPECT_EQ(menu->GetTypeAt(0), ui::MenuModel::TYPE_TITLE);
  EXPECT_EQ(menu->GetLabelAt(0), own_name);
  EXPECT_EQ(menu->GetLabelAt(1), u"Home");
  EXPECT_EQ(menu->GetTypeAt(2), ui::MenuModel::TYPE_TITLE);
  EXPECT_EQ(menu->GetLabelAt(2), other_name);
  EXPECT_EQ(menu->GetLabelAt(3), u"Work");
  EXPECT_EQ(menu->GetTypeAt(4), ui::MenuModel::TYPE_SEPARATOR);
  ui::MenuModel* always = menu->GetSubmenuModelAt(5);
  ASSERT_TRUE(always);
  EXPECT_THAT(Labels(*always),
              ElementsAre(own_name, u"Home", other_name, u"Work"));
  EXPECT_TRUE(always->IsItemCheckedAt(1));
  EXPECT_FALSE(always->IsItemCheckedAt(3));

  always->ActivatedAt(3);

  ExpectOpenedInWork(url);
  EXPECT_FALSE(own_list.link_rules().Find("github.test"));
  const base::Uuid* rule = other_list().link_rules().Find("github.test");
  ASSERT_TRUE(rule);
  EXPECT_EQ(*rule, work_->id());
  EXPECT_TRUE(base::test::RunUntil([&] { return !FindLittleWindow(); }));
}

// An incognito little window lists only its own spaces.
IN_PROC_BROWSER_TEST_F(OtherProfileLinksBrowserTest,
                       IncognitoListsNoOtherProfiles) {
  // Incognito's own space is a Home too.
  home_->SetName(u"Mine");
  BrowserWindowInterface* incognito = CreateIncognitoBrowser(profile_);
  BrowserWindowInterface* little =
      OpenLittleWindow(incognito->GetProfile(), Url("github.test"));
  ASSERT_TRUE(little);
  ui::SimpleMenuModel* menu = BuildLittleWindowSpaceMenuForTesting(little);
  ASSERT_TRUE(menu);
  const std::vector<std::u16string> labels = Labels(*menu);
  EXPECT_FALSE(labels.empty());
  for (const std::u16string& label : labels) {
    EXPECT_NE(label, u"Work");
    EXPECT_NE(label, u"Mine");
  }
}

// A page that asks before it closes asks before it moves.
IN_PROC_BROWSER_TEST_F(OtherProfileLinksBrowserTest,
                       APageThatAsksCanStayInTheLittleWindow) {
  const GURL url = Url("github.test", "/beforeunload.html");
  BrowserWindowInterface* little = OpenLittleWindow(profile_, url);
  ASSERT_TRUE(little);
  ASSERT_TRUE(content::WaitForLoadStop(PageOf(little)));
  content::PrepContentsForBeforeUnloadTest(PageOf(little));

  OpenLittleWindowInSpace(little, work_, other_);
  ui_test_utils::WaitForAppModalDialog()->view()->CancelAppModalDialog();
  ASSERT_TRUE(content::ExecJs(PageOf(little), "true"));
  EXPECT_EQ(FindLittleWindow(), little);
  EXPECT_FALSE(TodayHas(*work_, url));
  EXPECT_EQ(FindWindowOn(*home_), browser());

  OpenLittleWindowInSpace(little, work_, other_);
  ui_test_utils::WaitForAppModalDialog()->view()->AcceptAppModalDialog();
  ExpectOpenedInWork(url);
  EXPECT_TRUE(base::test::RunUntil([&] { return !FindLittleWindow(); }));
}

// A cold start with two profiles ------------------------------------------

constexpr char kColdLink[] = "https://github.test/cold";

// Opens a link as another app that starts Compass does: before the profiles
// in the switcher have loaded.
class OpenLinkAtStartup : public ChromeBrowserMainExtraParts {
 public:
  OpenLinkAtStartup(GURL url, bool* was_loaded)
      : url_(std::move(url)), was_loaded_(was_loaded) {}

  void PostBrowserStart() override {
    Profile* profile = ProfileManager::GetLastUsedProfileIfLoaded();
    ASSERT_TRUE(profile);
    *was_loaded_ = SpaceDirectory::Get()->IsLoaded();
    EXPECT_TRUE(OpenInLittleWindows({StartupTab(url_)}, profile));
  }

 private:
  const GURL url_;
  const raw_ptr<bool> was_loaded_;
};

class ColdStartLinkBrowserTest : public InProcessBrowserTest {
 protected:
  void CreatedBrowserMainParts(content::BrowserMainParts* parts) override {
    InProcessBrowserTest::CreatedBrowserMainParts(parts);
    if (!content::IsPreTest()) {
      static_cast<ChromeBrowserMainParts*>(parts)->AddParts(
          std::make_unique<OpenLinkAtStartup>(GURL(kColdLink), &was_loaded_));
    }
  }

  // The listed space named |name|.
  SpaceDirectory::Entry Find(const std::u16string& name) {
    for (const SpaceDirectory::Entry& entry :
         SpaceDirectory::Get()->GetSpaces()) {
      if (entry.space->name() == name) {
        return entry;
      }
    }
    return {};
  }

  bool was_loaded_ = true;
};

IN_PROC_BROWSER_TEST_F(ColdStartLinkBrowserTest, PRE_ALinkWaitsForItsRule) {
  Profile* profile = browser()->GetProfile();
  SpaceService::Get(profile)->space_list().active_space().SetName(u"Home");
  ProfileManager* manager = g_browser_process->profile_manager();
  Profile& other = profiles::testing::CreateProfileSync(
      manager, manager->GenerateNextProfileDirectoryPath());
  SpaceDirectory::Get()->List(&other);
  ASSERT_TRUE(
      base::test::RunUntil([] { return SpaceDirectory::Get()->IsLoaded(); }));
  SpaceList& list = SpaceService::Get(&other)->space_list();
  list.active_space().SetName(u"Work");
  ASSERT_TRUE(list.SetLinkRule("github.test", list.active_space().id()));
  ASSERT_EQ(SpaceDirectory::Get()->GetSpaces().size(), 2u);
  SpaceService::Get(profile)->store()->Flush();
  SpaceService::Get(&other)->store()->Flush();
  SpaceDirectory::Get()->Flush();
}

// The rule is the profile's that isn't used yet: the link waits for it, opens
// in its space, and the window stays there rather than show the switcher's
// first space, as it does at other starts.
IN_PROC_BROWSER_TEST_F(ColdStartLinkBrowserTest, ALinkWaitsForItsRule) {
  EXPECT_FALSE(was_loaded_);
  ASSERT_TRUE(
      base::test::RunUntil([] { return SpaceDirectory::Get()->IsLoaded(); }));
  const SpaceDirectory::Entry home = Find(u"Home");
  const SpaceDirectory::Entry work = Find(u"Work");
  ASSERT_TRUE(home.space);
  ASSERT_TRUE(work.space);
  ASSERT_NE(home.profile, work.profile);
  ASSERT_EQ(SpaceDirectory::Get()->GetSpaces()[0].space, home.space);

  ASSERT_TRUE(base::test::RunUntil(
      [&] { return TodayHas(*work.space, GURL(kColdLink)); }));
  ASSERT_TRUE(
      base::test::RunUntil([&] { return FindWindowOn(*work.space); }));
  // Whatever still waits to pick the first window's space has its turn.
  base::RunLoop().RunUntilIdle();
  BrowserWindowInterface* window = FindWindowOn(*work.space);
  ASSERT_TRUE(window);
  EXPECT_EQ(window->GetProfile(), work.profile);
  EXPECT_EQ(window->GetTabStripModel()->GetActiveWebContents()->GetVisibleURL(),
            GURL(kColdLink));
  EXPECT_FALSE(FindWindowOn(*home.space));
  GlobalBrowserCollection::GetInstance()->ForEach(
      [](BrowserWindowInterface* any) {
        EXPECT_FALSE(IsLittleWindow(any));
        return true;
      });
}

}  // namespace
}  // namespace compass
