// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Little windows on every platform (docs/design/little-window.md); macOS's
// own tests are in little_window_browsertest_mac.mm.

#include "compass/browser/prefs/compass_prefs.h"
#include "compass/browser/ui/views/little_window/little_window.h"

#include <memory>
#include <string_view>
#include <vector>

#include "base/command_line.h"
#include "base/files/file_path.h"
#include "base/test/run_until.h"
#include "build/build_config.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/profile_browser_collection.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "chrome/browser/ui/startup/startup_tab.h"
#include "chrome/browser/ui/tabs/tab_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/multi_contents_view.h"
#include "chrome/browser/ui/views/location_bar/location_bar_view.h"
#include "chrome/browser/ui/views/omnibox/omnibox_view_views.h"
#include "chrome/browser/ui/views/toolbar/toolbar_view.h"
#include "compass/browser/sidebar/sidebar_node.h"
#include "compass/browser/sidebar/space_list.h"
#include "compass/browser/sidebar/space_model.h"
#include "compass/browser/ui/compass_command_ids.h"
#include "compass/browser/ui/views/frame/content_frame.h"
#include "compass/browser/ui/views/little_window/little_window_browsertest.h"
#include "compass/browser/window_sync/space_service.h"
#include "compass/browser/window_sync/window_features.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "net/dns/mock_host_resolver.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/base/accelerators/accelerator.h"
#include "ui/base/hit_test.h"
#include "ui/base/page_transition_types.h"
#include "ui/color/color_provider.h"
#include "ui/events/event_constants.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/background.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/widget/widget.h"
#include "ui/views/window/non_client_view.h"
#include "url/gurl.h"

#if !BUILDFLAG(IS_MAC)
#include "chrome/browser/ui/startup/startup_browser_creator.h"  // nogncheck
#endif

#if BUILDFLAG(IS_LINUX)
#include "compass/browser/shortcuts/shortcut_settings.h"
#include "compass/browser/ui/views/little_window/little_window_hot_key.h"
#include "ui/base/accelerators/global_accelerator_listener/global_accelerator_listener.h"
#endif

namespace compass {

void LittleWindowBrowserTest::SetUpOnMainThread() {
  InProcessBrowserTest::SetUpOnMainThread();
  // Any host (github.test...) is the test server.
  host_resolver()->AddRule("*", "127.0.0.1");
  ASSERT_TRUE(embedded_test_server()->Start());
}

#if !BUILDFLAG(IS_MAC)
// As another app does on Windows and Linux: on the command line of a second
// Compass, which the process singleton passes on (StartupBrowserCreator::
// ProcessCommandLineAlreadyRunning()).
void LittleWindowBrowserTest::OpenLinksFromAnotherApp(
    const std::vector<GURL>& urls) {
  base::CommandLine command_line(base::CommandLine::NO_PROGRAM);
  for (const GURL& url : urls) {
    command_line.AppendArg(url.spec());
  }
  StartupBrowserCreator::ProcessCommandLineAlreadyRunning(
      command_line, base::FilePath(),
      {browser()->GetProfile()->GetPath(), StartupProfileMode::kBrowserWindow});
}
#endif  // !BUILDFLAG(IS_MAC)

namespace {

#if !BUILDFLAG(IS_MAC)

// A link from another app shows in a little window, not as a tab of the
// window, and nothing else opens.
IN_PROC_BROWSER_TEST_F(LittleWindowBrowserTest, LinkFromAnotherApp) {
  const GURL url = embedded_test_server()->GetURL("/title1.html");
  OpenLinksFromAnotherApp({url});

  ASSERT_TRUE(base::test::RunUntil([&] { return FindLittleWindow(); }));
  BrowserWindowInterface* little = FindLittleWindow();
  EXPECT_EQ(little->GetType(), BrowserWindowInterface::TYPE_POPUP);
  ASSERT_EQ(little->GetTabStripModel()->count(), 1);
  ASSERT_TRUE(content::WaitForLoadStop(PageOf(little)));
  EXPECT_EQ(PageOf(little)->GetLastCommittedURL(), url);
  EXPECT_EQ(browser()->tab_strip_model()->count(), 1);
}

// Each of several links gets a little window of its own.
IN_PROC_BROWSER_TEST_F(LittleWindowBrowserTest, LinksFromAnotherApp) {
  OpenLinksFromAnotherApp({embedded_test_server()->GetURL("/title1.html"),
                           embedded_test_server()->GetURL("/title2.html")});
  auto count_little_windows = [&] {
    int count = 0;
    ProfileBrowserCollection::GetForProfile(browser()->GetProfile())
        ->ForEach([&](BrowserWindowInterface* window) {
          count += IsLittleWindow(window) ? 1 : 0;
          return true;
        });
    return count;
  };
  EXPECT_TRUE(
      base::test::RunUntil([&] { return count_little_windows() == 2; }));
  EXPECT_EQ(browser()->tab_strip_model()->count(), 1);
}

// Shift+Alt+N, the window's shortcut, opens a little window, as
// Cmd+Option+N does on macOS.
IN_PROC_BROWSER_TEST_F(LittleWindowBrowserTest, ShortcutOpensOne) {
  BrowserView* browser_view =
      BrowserView::GetBrowserViewForBrowser(browser());
  const ui::Accelerator keys(ui::VKEY_N, ui::EF_SHIFT_DOWN | ui::EF_ALT_DOWN);
  ui::Accelerator found;
  ASSERT_TRUE(browser_view->GetAccelerator(kNewLittleWindowCommand, &found));
  EXPECT_EQ(found, keys);
  EXPECT_TRUE(browser_view->AcceleratorPressed(keys));
  ASSERT_TRUE(base::test::RunUntil([&] { return FindLittleWindow(); }));
  EXPECT_EQ(PageOf(FindLittleWindow())->GetVisibleURL().host(),
            "new-tab-page");
}
#endif  // !BUILDFLAG(IS_MAC)

#if BUILDFLAG(IS_LINUX)
// The shortcut is a system hot key too (on X11, a key grab), so it works
// from any app, and not while the settings page records keys. A press opens
// a little window on the new tab page.
IN_PROC_BROWSER_TEST_F(LittleWindowBrowserTest, HotKeyFromAnyApp) {
  // Wayland has no key grabs: its portal takes only extensions' shortcuts.
  ui::GlobalAcceleratorListener* listener =
      ui::GlobalAcceleratorListener::GetInstance();
  if (!listener || listener->IsRegistrationHandledExternally()) {
    GTEST_SKIP() << "No system hot keys here";
  }
  LittleWindowHotKey& hot_key = LittleWindowHotKey::Get();
  const ui::Accelerator keys(ui::VKEY_N, ui::EF_SHIFT_DOWN | ui::EF_ALT_DOWN);
  EXPECT_TRUE(hot_key.listening());
  EXPECT_EQ(hot_key.listening_accelerator(), keys);
  ShortcutSettings::Get().SetRecording(true);
  EXPECT_FALSE(hot_key.listening());
  ShortcutSettings::Get().SetRecording(false);
  EXPECT_TRUE(hot_key.listening());

  ASSERT_FALSE(FindLittleWindow());
  hot_key.OnKeyPressed(keys);
  ASSERT_TRUE(base::test::RunUntil([&] { return FindLittleWindow(); }));
  BrowserWindowInterface* little = FindLittleWindow();
  ASSERT_EQ(little->GetTabStripModel()->count(), 1);
  EXPECT_EQ(PageOf(little)->GetVisibleURL().host(), "new-tab-page");
}
#endif  // BUILDFLAG(IS_LINUX)

// Anything but web pages and files opens as upstream does.
IN_PROC_BROWSER_TEST_F(LittleWindowBrowserTest, OnlyWebPagesAndFiles) {
  std::vector<StartupTab> tabs;
  tabs.emplace_back(embedded_test_server()->GetURL("/title1.html"), false);
  tabs.emplace_back(GURL("chrome://version/"), false);
  EXPECT_FALSE(OpenInLittleWindows(tabs, browser()->GetProfile()));
  EXPECT_FALSE(FindLittleWindow());
}

// Cmd+O (Ctrl+O) moves the page (the same WebContents) into the window as
// the active tab, and the little window closes.
IN_PROC_BROWSER_TEST_F(LittleWindowBrowserTest, OpenInSpaceMovesThePage) {
  BrowserWindowInterface* little = OpenLittleWindow(
      browser()->GetProfile(), embedded_test_server()->GetURL("/title1.html"));
  ASSERT_TRUE(little);
  content::WebContents* page = PageOf(little);
  ASSERT_TRUE(content::WaitForLoadStop(page));
  // Not in the sidebar while it's in the little window.
  SpaceModel& space = WindowFeatures::From(browser())->space_model();
  auto in_today = [&] {
    for (const auto& entry : space.today_root()->children()) {
      if (entry->url() == page->GetLastCommittedURL()) {
        return true;
      }
    }
    return false;
  };
  EXPECT_FALSE(in_today());

  chrome::ExecuteCommand(little, IDC_OPEN_FILE);
  EXPECT_EQ(browser()->tab_strip_model()->count(), 2);
  EXPECT_EQ(browser()->tab_strip_model()->GetActiveWebContents(), page);
  EXPECT_TRUE(base::test::RunUntil(in_today));
  EXPECT_TRUE(base::test::RunUntil([&] { return !FindLittleWindow(); }));
}

// Cmd+Option+N opens a little window on upstream's new tab page (a little
// window has no command bar), in every window (a little one too).
IN_PROC_BROWSER_TEST_F(LittleWindowBrowserTest, NewLittleWindowCommand) {
  EXPECT_TRUE(chrome::ExecuteCommand(browser(), kNewLittleWindowCommand));
  BrowserWindowInterface* little = FindLittleWindow();
  ASSERT_TRUE(little);
  ASSERT_EQ(little->GetTabStripModel()->count(), 1);
  EXPECT_EQ(PageOf(little)->GetVisibleURL().host(), "new-tab-page");
  EXPECT_EQ(browser()->tab_strip_model()->count(), 1);
  EXPECT_TRUE(chrome::ExecuteCommand(little, kNewLittleWindowCommand));
}

// Opening in a space the window doesn't show switches it there, and the
// page lands in that space's Today.
IN_PROC_BROWSER_TEST_F(LittleWindowBrowserTest, OpenInAnotherSpace) {
  SpaceList& spaces =
      SpaceService::Get(browser()->GetProfile())->space_list();
  SpaceModel* work = spaces.AddSpace(spaces.spaces().size(), u"Work");
  ASSERT_TRUE(work);
  WindowFeatures* features = WindowFeatures::From(browser());
  ASSERT_NE(&features->space_model(), work);

  BrowserWindowInterface* little = OpenLittleWindow(
      browser()->GetProfile(), embedded_test_server()->GetURL("/title1.html"));
  ASSERT_TRUE(little);
  content::WebContents* page = PageOf(little);
  ASSERT_TRUE(content::WaitForLoadStop(page));

  EXPECT_EQ(OpenLittleWindowInSpace(little, work), browser());
  EXPECT_EQ(&features->space_model(), work);
  EXPECT_EQ(browser()->tab_strip_model()->GetActiveWebContents(), page);
  EXPECT_TRUE(base::test::RunUntil([&] {
    for (const auto& entry : work->today_root()->children()) {
      if (entry->url() == page->GetLastCommittedURL()) {
        return true;
      }
    }
    return false;
  }));
  EXPECT_TRUE(base::test::RunUntil([&] { return !FindLittleWindow(); }));
}

// Closing the window (its close button, Cmd+W's window close) closes it.
IN_PROC_BROWSER_TEST_F(LittleWindowBrowserTest, Closes) {
  BrowserWindowInterface* little = OpenLittleWindow(
      browser()->GetProfile(), embedded_test_server()->GetURL("/title1.html"));
  ASSERT_TRUE(little);
  ASSERT_TRUE(content::WaitForLoadStop(PageOf(little)));
  BrowserView::GetBrowserViewForBrowser(little)->GetWidget()->Close();
  EXPECT_TRUE(base::test::RunUntil([&] { return !FindLittleWindow(); }));
  EXPECT_EQ(browser()->tab_strip_model()->count(), 1);
}

// A page with beforeunload and unload handlers (that don't ask to stay)
// closes too: the window waits for them, then closes.
IN_PROC_BROWSER_TEST_F(LittleWindowBrowserTest, ClosesWithUnloadHandlers) {
  BrowserWindowInterface* little = OpenLittleWindow(
      browser()->GetProfile(), embedded_test_server()->GetURL("/title1.html"));
  ASSERT_TRUE(little);
  ASSERT_TRUE(content::WaitForLoadStop(PageOf(little)));
  ASSERT_TRUE(content::ExecJs(PageOf(little), R"(
    addEventListener('beforeunload', () => {});
    addEventListener('unload', () => {});
    addEventListener('pagehide', () => {});
  )"));
  BrowserView::GetBrowserViewForBrowser(little)->GetWidget()->Close();
  EXPECT_TRUE(base::test::RunUntil([&] { return !FindLittleWindow(); }));
}

// "Remember Little Window's size and place", off by default: the next one
// opens where the last was left.
IN_PROC_BROWSER_TEST_F(LittleWindowBrowserTest, RemembersItsBounds) {
  Profile* profile = browser()->GetProfile();
  PrefService* prefs = profile->GetPrefs();
  const GURL url = embedded_test_server()->GetURL("/title1.html");
  const auto open = [&] {
    BrowserWindowInterface* little = OpenLittleWindow(profile, url);
    return BrowserView::GetBrowserViewForBrowser(little)->GetWidget();
  };
  views::Widget* little = open();
  const gfx::Rect start = little->GetWindowBoundsInScreen();
  gfx::Rect chosen = start;
  chosen.Inset(gfx::Insets::TLBR(20, 30, 60, 90));
  little->SetBounds(chosen);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return little->GetWindowBoundsInScreen() == chosen; }));
  EXPECT_TRUE(prefs->GetDict(prefs::kLittleWindowBounds).empty());
  little->Close();
  ASSERT_TRUE(base::test::RunUntil([&] { return !FindLittleWindow(); }));

  prefs->SetBoolean(prefs::kLittleWindowRememberBounds, true);
  little = open();
  EXPECT_EQ(little->GetWindowBoundsInScreen(), start);
  // Only opening one saves nothing.
  EXPECT_TRUE(prefs->GetDict(prefs::kLittleWindowBounds).empty());
  little->SetBounds(chosen);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return prefs->GetDict(prefs::kLittleWindowBounds).FindInt("width") ==
           chosen.width();
  }));
  little->Close();
  ASSERT_TRUE(base::test::RunUntil([&] { return !FindLittleWindow(); }));

  EXPECT_EQ(open()->GetWindowBoundsInScreen(), chosen);
}

// Onto another display: the same place on it, inside its work area.
IN_PROC_BROWSER_TEST_F(LittleWindowBrowserTest, FitsAnotherDisplay) {
  const gfx::Rect from(0, 25, 2560, 1400);
  const gfx::Rect to(2560, 25, 1440, 875);
  EXPECT_EQ(FitLittleWindowBounds(gfx::Rect(100, 125, 900, 700), from, to),
            gfx::Rect(2660, 125, 900, 700));
  // Moved to be all visible.
  EXPECT_EQ(FitLittleWindowBounds(gfx::Rect(1600, 700, 900, 700), from, to),
            gfx::Rect(3100, 200, 900, 700));
  // And smaller if it has to be.
  EXPECT_EQ(FitLittleWindowBounds(gfx::Rect(0, 25, 2000, 1300), from, to), to);
}

// The page is a card inside the frame, as in the main window.
IN_PROC_BROWSER_TEST_F(LittleWindowBrowserTest, PageSitsInTheFrame) {
  BrowserWindowInterface* little = OpenLittleWindow(
      browser()->GetProfile(), embedded_test_server()->GetURL("/title1.html"));
  ASSERT_TRUE(little);
  BrowserView* browser_view = BrowserView::GetBrowserViewForBrowser(little);
  browser_view->GetWidget()->LayoutRootViewIfNecessary();
  const gfx::Rect page = browser_view->multi_contents_view()->bounds();
  EXPECT_EQ(page.x(), kDefaultContentFrameInset);
  EXPECT_EQ(browser_view->width() - page.right(), kDefaultContentFrameInset);
  EXPECT_EQ(browser_view->height() - page.bottom(), kDefaultContentFrameInset);
  // Other popups keep upstream's layout.
  EXPECT_TRUE(GetPopupContentFrameInsets(
                  BrowserView::GetBrowserViewForBrowser(browser()))
                  .IsEmpty());
}

// The frame and the bar's empty space drag the window, its controls and the
// page don't.
IN_PROC_BROWSER_TEST_F(LittleWindowBrowserTest, FrameDragsTheWindow) {
  BrowserWindowInterface* little = OpenLittleWindow(
      browser()->GetProfile(), embedded_test_server()->GetURL("/title1.html"));
  ASSERT_TRUE(little);
  BrowserView* browser_view = BrowserView::GetBrowserViewForBrowser(little);
  views::Widget* widget = browser_view->GetWidget();
  widget->LayoutRootViewIfNecessary();
  auto hit_test = [&](gfx::Point point) {
    views::View::ConvertPointToWidget(browser_view, &point);
    return widget->non_client_view()->NonClientHitTest(point);
  };
  const gfx::Rect page = browser_view->multi_contents_view()->bounds();
  // The frame beside and under the page.
  EXPECT_EQ(hit_test(gfx::Point(2, page.CenterPoint().y())), HTCAPTION);
  EXPECT_EQ(hit_test(gfx::Point(page.CenterPoint().x(),
                                browser_view->height() - 2)),
            HTCAPTION);
  // The page.
  EXPECT_EQ(hit_test(page.CenterPoint()), HTCLIENT);
  // The address in the bar.
  views::View* location_bar = browser_view->GetLocationBarView();
  gfx::Point address = location_bar->GetLocalBounds().CenterPoint();
  views::View::ConvertPointToTarget(location_bar, browser_view, &address);
  EXPECT_EQ(hit_test(address), HTCLIENT);
}

// "Open in" lights up while hovered, as the location bar does.
IN_PROC_BROWSER_TEST_F(LittleWindowBrowserTest, OpenInHasAHoverColor) {
  BrowserWindowInterface* little = OpenLittleWindow(
      browser()->GetProfile(), embedded_test_server()->GetURL("/title1.html"));
  ASSERT_TRUE(little);
  BrowserView* browser_view = BrowserView::GetBrowserViewForBrowser(little);
  views::Button* open = nullptr;
  for (views::View* child : browser_view->toolbar()->children()) {
    if (std::string_view(child->GetClassName()) == "LittleWindowButton") {
      open = views::AsViewClass<views::Button>(child);
    }
  }
  ASSERT_TRUE(open);
  auto color = [&] {
    return open->background()->color().ResolveToSkColor(
        open->GetColorProvider());
  };
  const SkColor normal = color();
  open->SetState(views::Button::STATE_HOVERED);
  EXPECT_NE(color(), normal);
  EXPECT_EQ(color(), open->GetColorProvider()->GetColor(
                         kColorLocationBarBackgroundHovered));
  open->SetState(views::Button::STATE_NORMAL);
  EXPECT_EQ(color(), normal);
}

// Back is there, and follows the page's history.
IN_PROC_BROWSER_TEST_F(LittleWindowBrowserTest, BackFollowsHistory) {
  BrowserWindowInterface* little = OpenLittleWindow(
      browser()->GetProfile(), embedded_test_server()->GetURL("/title1.html"));
  ASSERT_TRUE(little);
  content::WebContents* page = PageOf(little);
  ASSERT_TRUE(content::WaitForLoadStop(page));
  EXPECT_FALSE(chrome::IsCommandEnabled(little, IDC_BACK));

  ASSERT_TRUE(content::NavigateToURL(
      page, embedded_test_server()->GetURL("/title2.html")));
  EXPECT_TRUE(chrome::IsCommandEnabled(little, IDC_BACK));
  chrome::ExecuteCommand(little, IDC_BACK);
  ASSERT_TRUE(content::WaitForLoadStop(page));
  EXPECT_EQ(page->GetLastCommittedURL().path(), "/title1.html");
}

// Unlike upstream's popups, the address can be edited.
IN_PROC_BROWSER_TEST_F(LittleWindowBrowserTest, TheAddressCanBeEdited) {
  BrowserWindowInterface* little = OpenLittleWindow(
      browser()->GetProfile(), embedded_test_server()->GetURL("/title1.html"));
  ASSERT_TRUE(little);
  LocationBarView* location_bar =
      BrowserView::GetBrowserViewForBrowser(little)->GetLocationBarView();
  ASSERT_TRUE(location_bar);
  EXPECT_FALSE(location_bar->omnibox_view()->GetReadOnly());
}

// A tab dragged out of the windows (docs/design/sidebar.md, "Drag and drop")
// moves, as it is, into a little window, and leaves the sidebar.
IN_PROC_BROWSER_TEST_F(LittleWindowBrowserTest, DraggedOutTabMovesThere) {
  const GURL url = embedded_test_server()->GetURL("/title1.html");
  ASSERT_TRUE(AddTabAtIndex(1, url, ui::PAGE_TRANSITION_TYPED));
  content::WebContents* page =
      browser()->tab_strip_model()->GetWebContentsAt(1);
  ASSERT_TRUE(content::WaitForLoadStop(page));
  SpaceModel& space = WindowFeatures::From(browser())->space_model();
  auto in_today = [&] {
    for (const auto& entry : space.today_root()->children()) {
      if (entry->url() == url) {
        return true;
      }
    }
    return false;
  };
  ASSERT_TRUE(base::test::RunUntil(in_today));

  std::unique_ptr<tabs::TabModel> released =
      WindowFeatures::From(browser())->tab_strip_bridge().ReleaseTab(
          browser()->tab_strip_model()->GetTabAtIndex(1));
  BrowserWindowInterface* little = OpenTabInLittleWindowAt(
      browser()->GetProfile(), std::move(released), gfx::Point(300, 300));

  ASSERT_TRUE(little);
  EXPECT_TRUE(IsLittleWindow(little));
  EXPECT_EQ(PageOf(little), page);
  EXPECT_EQ(browser()->tab_strip_model()->count(), 1);
  EXPECT_FALSE(in_today());
}

// Link routing (docs/design/link-routing.md) --------------------------------

// Whether |space|'s Today has an entry on |url|.
bool TodayHas(const SpaceModel& space, const GURL& url) {
  for (const auto& entry : space.today_root()->children()) {
    if (entry->url() == url) {
      return true;
    }
  }
  return false;
}

class LinkRoutingBrowserTest : public LittleWindowBrowserTest {
 protected:
  SpaceList& spaces() {
    return SpaceService::Get(browser()->GetProfile())->space_list();
  }
  // A new space "Work" whose rule takes github.test (and its subdomains).
  SpaceModel* AddWorkSpaceWithRule() {
    SpaceModel* work = spaces().AddSpace(spaces().spaces().size(), u"Work");
    EXPECT_TRUE(spaces().SetLinkRule("github.test", work->id()));
    return work;
  }
  GURL GitHubUrl() {
    return embedded_test_server()->GetURL("gist.github.test", "/title1.html");
  }
};

// A link whose domain has a rule opens as a new Today tab of the rule's
// space: here the frontmost window, switched to it, and no little window.
IN_PROC_BROWSER_TEST_F(LinkRoutingBrowserTest, MatchingLinkOpensInTheSpace) {
  SpaceModel* work = AddWorkSpaceWithRule();
  WindowFeatures* features = WindowFeatures::From(browser());
  ASSERT_NE(&features->space_model(), work);
  const GURL url = GitHubUrl();

  OpenLinksFromAnotherApp({url});

  ASSERT_TRUE(base::test::RunUntil([&] { return TodayHas(*work, url); }));
  EXPECT_EQ(&features->space_model(), work);
  content::WebContents* page =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(content::WaitForLoadStop(page));
  EXPECT_EQ(page->GetLastCommittedURL(), url);
  EXPECT_FALSE(FindLittleWindow());
}

// A window already showing the space takes it; the others stay as they are.
IN_PROC_BROWSER_TEST_F(LinkRoutingBrowserTest, WindowShowingTheSpaceTakesIt) {
  SpaceModel* work = AddWorkSpaceWithRule();
  BrowserWindowInterface* second = CreateBrowser(browser()->GetProfile());
  BrowserWindowInterface* showing_work =
      SwitchWindowToSpace(second, browser()->GetProfile(), *work);
  ASSERT_TRUE(showing_work);
  ASSERT_EQ(&WindowFeatures::From(showing_work)->space_model(), work);
  SpaceModel& home = WindowFeatures::From(browser())->space_model();
  ASSERT_NE(&home, work);
  const int browser_tabs = browser()->tab_strip_model()->count();
  const GURL url = GitHubUrl();

  OpenLinksFromAnotherApp({url});

  EXPECT_TRUE(base::test::RunUntil([&] { return TodayHas(*work, url); }));
  content::WebContents* active =
      showing_work->GetTabStripModel()->GetActiveWebContents();
  ASSERT_TRUE(active);
  EXPECT_EQ(active->GetVisibleURL(), url);
  EXPECT_EQ(&WindowFeatures::From(showing_work)->space_model(), work);
  EXPECT_EQ(&WindowFeatures::From(browser())->space_model(), &home);
  EXPECT_EQ(browser()->tab_strip_model()->count(), browser_tabs);
  EXPECT_FALSE(FindLittleWindow());
}

// A link no rule matches opens in a little window, as before.
IN_PROC_BROWSER_TEST_F(LinkRoutingBrowserTest, OtherLinkOpensALittleWindow) {
  SpaceModel* work = AddWorkSpaceWithRule();
  const GURL url =
      embedded_test_server()->GetURL("notgithub.test", "/title1.html");

  OpenLinksFromAnotherApp({url});

  ASSERT_TRUE(base::test::RunUntil([&] { return FindLittleWindow(); }));
  ASSERT_TRUE(content::WaitForLoadStop(PageOf(FindLittleWindow())));
  EXPECT_EQ(PageOf(FindLittleWindow())->GetLastCommittedURL(), url);
  EXPECT_NE(&WindowFeatures::From(browser())->space_model(), work);
  EXPECT_FALSE(TodayHas(*work, url));
  EXPECT_EQ(browser()->tab_strip_model()->count(), 1);
}

// A rule whose space was deleted is ignored (and kept, for settings to show
// as broken): the link opens in a little window.
IN_PROC_BROWSER_TEST_F(LinkRoutingBrowserTest, RuleToDeletedSpaceFallsBack) {
  SpaceModel* work = AddWorkSpaceWithRule();
  spaces().RemoveSpace(*work);
  ASSERT_TRUE(spaces().link_rules().Find("github.test"));
  const GURL url = GitHubUrl();

  OpenLinksFromAnotherApp({url});

  ASSERT_TRUE(base::test::RunUntil([&] { return FindLittleWindow(); }));
  ASSERT_TRUE(content::WaitForLoadStop(PageOf(FindLittleWindow())));
  EXPECT_EQ(PageOf(FindLittleWindow())->GetLastCommittedURL(), url);
  EXPECT_EQ(browser()->tab_strip_model()->count(), 1);
  EXPECT_TRUE(spaces().link_rules().Find("github.test"));
}

// Incognito is never used: with an incognito window in front, a routed link
// goes to a normal window of the profile; off the record nothing is routed.
IN_PROC_BROWSER_TEST_F(LinkRoutingBrowserTest, NeverIncognito) {
  SpaceModel* work = AddWorkSpaceWithRule();
  BrowserWindowInterface* incognito =
      CreateIncognitoBrowser(browser()->GetProfile());
  ASSERT_TRUE(incognito);
  const int incognito_tabs = incognito->tab_strip_model()->count();
  const GURL url = GitHubUrl();

  OpenLinksFromAnotherApp({url});

  ASSERT_TRUE(base::test::RunUntil([&] { return TodayHas(*work, url); }));
  EXPECT_EQ(&WindowFeatures::From(browser())->space_model(), work);
  EXPECT_EQ(incognito->tab_strip_model()->count(), incognito_tabs);

  Profile* off_the_record = incognito->GetProfile();
  EXPECT_FALSE(OpenLinkInSpace(off_the_record, url, *work));
  BrowserWindowInterface* little =
      OpenLinkFromAnotherApp(off_the_record, GitHubUrl());
  ASSERT_TRUE(little);
  EXPECT_TRUE(IsLittleWindow(little));
  EXPECT_EQ(little->GetProfile(), off_the_record);
  EXPECT_EQ(incognito->tab_strip_model()->count(), incognito_tabs);
}

}  // namespace
}  // namespace compass
