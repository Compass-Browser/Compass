// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/views/command_bar/command_bar.h"

#include <string>

#include "base/run_loop.h"
#include "base/strings/string_split.h"
#include "build/build_config.h"
#include "base/test/run_until.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/extensions/chrome_test_extension_loader.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "extensions/browser/disable_reason.h"
#include "extensions/browser/extension_registrar.h"
#include "extensions/common/extension.h"
#include "chrome/browser/ui/browser_command_controller.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "components/input/native_web_keyboard_event.h"
#include "content/public/browser/keyboard_event_processing_result.h"
#include "content/public/browser/web_contents_delegate.h"
#include "third_party/blink/public/common/input/web_input_event.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/vector2d.h"
#include "ui/views/widget/widget.h"
#include "net/dns/mock_host_resolver.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "compass/browser/prefs/compass_prefs.h"
#include "compass/browser/ui/compass_command_ids.h"
#include "components/prefs/pref_service.h"
#include "chrome/browser/profiles/profile.h"
#include "compass/browser/sidebar/space_list.h"
#include "compass/browser/sidebar/space_model.h"
#include "compass/browser/site_search/site_search_service.h"
#include "chrome/browser/history/history_service_factory.h"
#include "components/history/core/browser/history_service.h"
#include "compass/browser/window_sync/empty_tab.h"
#include "compass/browser/window_sync/tab_strip_bridge.h"
#include "compass/browser/ui/new_tab/new_tab_page.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/test/test_future.h"
#include "base/threading/thread_restrictions.h"
#include "components/strings/grit/components_strings.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/gfx/codec/png_codec.h"
#include "compass/browser/window_sync/space_service.h"
#include "compass/browser/window_sync/window_features.h"
#include "chrome/browser/history/history_service_factory.h"
#include "components/history/core/browser/history_service.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/render_widget_host.h"
#include "content/public/test/text_input_test_utils.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/base/page_transition_types.h"
#include "ui/gfx/range/range.h"
#include "url/gurl.h"

namespace compass {
namespace {

// The field's text.
constexpr char kFieldText[] = R"(
  document.querySelector('compass-command-bar-app').shadowRoot
      .querySelector('#input').value)";

// Types $1 into the field, waits until the first result is for it, and
// presses Enter.
constexpr char kTypeAndEnter[] = R"(
  (async (text) => {
    const root = document.querySelector('compass-command-bar-app').shadowRoot;
    const input = root.querySelector('#input');
    input.value = text;
    input.dispatchEvent(new InputEvent('input', {inputType: 'insertText'}));
    const first = () => root.querySelector('.result .title')?.textContent;
    while (!first()?.includes(text)) {
      await new Promise(r => setTimeout(r, 20));
    }
    input.dispatchEvent(new KeyboardEvent('keydown', {key: 'Enter'}));
  })($1))";

// The field's text and the inline completion shown after it, as
// "text|completion" ("text|" without one).
constexpr char kFieldAndCompletion[] = R"(
  (() => {
    const root = document.querySelector('compass-command-bar-app').shadowRoot;
    const ghost = root.querySelector('#ghost .completion');
    return root.querySelector('#input').value + '|' +
        (ghost ? ghost.textContent : '');
  })())";

// Types $1 in the field as the keyboard would (an insertText edit), again
// every half second until the history's inline completion of it shows (the
// history's in-memory index may not have the page yet), and returns
// kFieldAndCompletion's text.
constexpr char kTypeUntilCompleted[] = R"(
  (async (text) => {
    const root = document.querySelector('compass-command-bar-app').shadowRoot;
    const input = root.querySelector('#input');
    input.focus();
    for (let i = 0; i < 250; i++) {
      if (i % 25 === 0) {
        input.select();
        document.execCommand('insertText', false, text);
      }
      const ghost = root.querySelector('#ghost .completion');
      if (ghost && input.value === text) {
        return input.value + '|' + ghost.textContent;
      }
      await new Promise(r => setTimeout(r, 20));
    }
    return input.value + '|';
  })($1))";

// A page typed in the omnibox once, which the omnibox completes inline.
constexpr char kTypedPage[] = "http://www.compass-telex.com/";

class CommandBarBrowserTest : public InProcessBrowserTest {
 protected:
  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    ASSERT_TRUE(embedded_test_server()->Start());
  }

  CommandBar* bar() { return CommandBar::From(browser()); }

  // Runs |command| and waits for the bar to show.
  content::WebContents* OpenWith(int command) {
    chrome::ExecuteCommand(browser(), command);
    EXPECT_TRUE(base::test::RunUntil([&] { return bar()->IsShowing(); }));
    return bar()->web_contents_for_testing();
  }

  // Adds |url| to history as typed, so it's completed inline.
  void AddTypedPage(const GURL& url) {
    history::HistoryService* history =
        HistoryServiceFactory::GetForProfile(
            browser()->GetProfile(), ServiceAccessType::EXPLICIT_ACCESS);
    ui_test_utils::WaitForHistoryToLoad(history);
    history->AddPage(url, base::Time::Now(), /*context_id=*/0,
                     /*nav_entry_id=*/0, GURL(), history::RedirectList(),
                     ui::PAGE_TRANSITION_TYPED, history::SOURCE_BROWSED,
                     history::VisitResponseCodeCategory::kNot404,
                     /*did_replace_entry=*/false);
  }
};

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest, NewTabOpensANewEntry) {
  ASSERT_TRUE(bar());
  content::WebContents* contents = OpenWith(IDC_NEW_TAB);
  ASSERT_TRUE(contents);
  // No tab yet: the bar stands in for the new tab page.
  EXPECT_EQ(browser()->tab_strip_model()->count(), 1);
  EXPECT_EQ(content::EvalJs(contents, kFieldText), "");

  const GURL url = embedded_test_server()->GetURL("/title1.html");
  ASSERT_TRUE(content::ExecJs(contents,
                              content::JsReplace(kTypeAndEnter, url.spec())));

  TabStripModel* model = browser()->tab_strip_model();
  ASSERT_TRUE(base::test::RunUntil([&] { return model->count() == 2; }));
  EXPECT_EQ(model->GetActiveWebContents()->GetVisibleURL(), url);
  EXPECT_TRUE(base::test::RunUntil([&] { return !bar()->IsShowing(); }));
  // It's a Today entry.
  const SidebarNode* today =
      WindowFeatures::From(browser())->space_model().today_root();
  EXPECT_TRUE(base::test::RunUntil([&] {
    for (const auto& entry : today->children()) {
      if (entry->url() == url) {
        return true;
      }
    }
    return false;
  }));
}

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest, FocusLocationLoadsInPlace) {
  const GURL first = embedded_test_server()->GetURL("/title1.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), first));

  content::WebContents* contents = OpenWith(IDC_FOCUS_LOCATION);
  ASSERT_TRUE(contents);
  // It starts from the page's URL.
  EXPECT_EQ(content::EvalJs(contents, kFieldText), first.spec());

  const GURL second = embedded_test_server()->GetURL("/title2.html");
  ASSERT_TRUE(content::ExecJs(
      contents, content::JsReplace(kTypeAndEnter, second.spec())));

  TabStripModel* model = browser()->tab_strip_model();
  EXPECT_TRUE(base::test::RunUntil([&] {
    return model->GetActiveWebContents()->GetVisibleURL() == second;
  }));
  EXPECT_EQ(model->count(), 1);
}

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest, OpeningAgainStartsOver) {
  const GURL url = embedded_test_server()->GetURL("/title1.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
  content::WebContents* contents = OpenWith(IDC_NEW_TAB);
  ASSERT_TRUE(contents);
  ASSERT_EQ(content::EvalJs(contents, kFieldText), "");

  // Cmd+L while it's open switches to the current entry.
  chrome::ExecuteCommand(browser(), IDC_FOCUS_LOCATION);
  EXPECT_TRUE(base::test::RunUntil(
      [&] { return content::EvalJs(contents, kFieldText) == url.spec(); }));
  EXPECT_TRUE(bar()->IsShowing());

  // Closed, it opens again.
  bar()->Close();
  EXPECT_FALSE(bar()->IsShowing());
  EXPECT_EQ(OpenWith(IDC_NEW_TAB), contents);
  EXPECT_EQ(content::EvalJs(contents, kFieldText), "");
  EXPECT_EQ(browser()->tab_strip_model()->count(), 1);
}

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest, EscapeCloses) {
  content::WebContents* contents = OpenWith(IDC_NEW_TAB);
  ASSERT_TRUE(contents);

  // As the renderer host does with a key press: the bubble takes Esc before
  // the page sees it.
  input::NativeWebKeyboardEvent escape(
      blink::WebInputEvent::Type::kRawKeyDown,
      blink::WebInputEvent::kNoModifiers, base::TimeTicks::Now());
  escape.windows_key_code = ui::VKEY_ESCAPE;
  EXPECT_EQ(contents->GetDelegate()->PreHandleKeyboardEvent(contents, escape),
            content::KeyboardEventProcessingResult::HANDLED);

  EXPECT_TRUE(base::test::RunUntil([&] { return !bar()->IsShowing(); }));
  // Nothing was opened.
  EXPECT_EQ(browser()->tab_strip_model()->count(), 1);
}

// The space shortcuts work while the bar has the keys: they go to the
// bubble's focus manager, not the window's. The bar closes as the window
// switches.
IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest, SpaceShortcutSwitches) {
  const GURL url = embedded_test_server()->GetURL("/title1.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
  WindowFeatures* features = WindowFeatures::From(browser());
  SpaceModel* home = &features->space_model();
  SpaceModel* work = features->service().space_list().AddSpace(1, u"Work");
  // A page open there, so the switch doesn't open the bar again.
  features->SwitchToSpace(*work);
  bar()->Close();
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), embedded_test_server()->GetURL("/title2.html")));
  features->SwitchToSpace(*home);
  content::WebContents* contents = OpenWith(IDC_NEW_TAB);
  ASSERT_TRUE(contents);

  // As the renderer host does with a key the page didn't take: the second
  // space's shortcut.
#if BUILDFLAG(IS_MAC)
  constexpr int kModifiers = blink::WebInputEvent::kControlKey;
#else
  constexpr int kModifiers =
      blink::WebInputEvent::kControlKey | blink::WebInputEvent::kShiftKey;
#endif
  input::NativeWebKeyboardEvent key(blink::WebInputEvent::Type::kRawKeyDown,
                                    kModifiers, base::TimeTicks::Now());
  key.windows_key_code = ui::VKEY_2;
  EXPECT_TRUE(contents->GetDelegate()->HandleKeyboardEvent(contents, key));

  EXPECT_EQ(&features->space_model(), work);
  EXPECT_FALSE(bar()->IsShowing());
  // It opens again as usual.
  EXPECT_TRUE(OpenWith(IDC_NEW_TAB));
}

// "Browser shortcuts come first" (#9): the listed shortcuts run before the
// page sees their keys, so Ctrl+S opens the sidebar in Notion, which saves on
// it. Back and Forward, and keys the page doesn't list (Esc stops loading),
// stay the page's first.
// "cute cats !w" is a Wikipedia search, whatever the default engine: the
// first result, which Enter opens (docs/design/command-bar.md, "Bangs").
IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest, BangSearchesTheSite) {
  content::WebContents* page = OpenWith(IDC_NEW_TAB);
  EXPECT_EQ(content::EvalJs(page, R"(
      (async () => {
        const root =
            document.querySelector('compass-command-bar-app').shadowRoot;
        const input = root.querySelector('#input');
        input.value = 'cute cats !w';
        input.dispatchEvent(
            new InputEvent('input', {inputType: 'insertText'}));
        const first = () => root.querySelector('.result');
        while (first()?.querySelector('.subtitle')?.textContent !==
               'Wikipedia') {
          await new Promise(r => setTimeout(r, 20));
        }
        const title = first().querySelector('.title').textContent.trim();
        input.dispatchEvent(new KeyboardEvent('keydown', {key: 'Enter'}));
        return title;
      })())"),
            "cute cats");
  EXPECT_TRUE(base::test::RunUntil([&] {
    content::WebContents* active =
        browser()->tab_strip_model()->GetActiveWebContents();
    return active && active->GetVisibleURL() ==
                         GURL("https://en.wikipedia.org/wiki/Special:Search?"
                              "search=cute+cats");
  }));
}

// Tab on a site's name searches the site (docs/design/command-bar.md,
// "Searching a site"): types $1, waits for Tab's hint for $2, presses Tab and
// waits for the chip. Returns the placeholder.
constexpr char kTabToSite[] = R"(
  (async (text, site) => {
    const root = document.querySelector('compass-command-bar-app').shadowRoot;
    const input = root.querySelector('#input');
    const wait = async (ready) => {
      while (!ready()) {
        await new Promise(r => setTimeout(r, 20));
      }
    };
    input.value = text;
    input.dispatchEvent(new InputEvent('input', {inputType: 'insertText'}));
    await wait(() => root.querySelector('#siteHint')?.textContent
                         .includes(site));
    input.dispatchEvent(new KeyboardEvent('keydown', {key: 'Tab'}));
    await wait(() => root.querySelector('#siteChip')?.textContent.trim() ===
                     site);
    return input.value + '|' + input.placeholder;
  })($1, $2))";

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest, TabSearchesASite) {
  content::WebContents* page = OpenWith(IDC_NEW_TAB);
  EXPECT_EQ(content::EvalJs(page, content::JsReplace(kTabToSite, "youtu",
                                                     "YouTube")),
            "|Search YouTube");
  // Backspace in the empty field: the site goes, and the text is back.
  EXPECT_EQ(content::EvalJs(page, R"(
      (async () => {
        const root =
            document.querySelector('compass-command-bar-app').shadowRoot;
        const input = root.querySelector('#input');
        input.dispatchEvent(new KeyboardEvent('keydown', {key: 'Backspace'}));
        while (root.querySelector('#siteChip')) {
          await new Promise(r => setTimeout(r, 20));
        }
        return input.value;
      })())"),
            "youtu");
  EXPECT_EQ(content::EvalJs(page, content::JsReplace(kTabToSite, "youtu",
                                                     "YouTube")),
            "|Search YouTube");
  EXPECT_TRUE(content::ExecJs(page, content::JsReplace(kTypeAndEnter,
                                                       "cute cats")));
  EXPECT_TRUE(base::test::RunUntil([&] {
    content::WebContents* active =
        browser()->tab_strip_model()->GetActiveWebContents();
    return active &&
           active->GetVisibleURL() ==
               GURL("https://www.youtube.com/results?search_query=cute+cats");
  }));
}

// Sites on other hosts than 127.0.0.1, all served by the test server.
class CommandBarSiteSearchBrowserTest : public CommandBarBrowserTest {
 protected:
  void SetUpOnMainThread() override {
    host_resolver()->AddRule("*", "127.0.0.1");
    CommandBarBrowserTest::SetUpOnMainThread();
  }
};

// A site searched before is learned from history, and forgotten with it.
IN_PROC_BROWSER_TEST_F(CommandBarSiteSearchBrowserTest, SiteFromHistory) {
  const GURL results = embedded_test_server()->GetURL(
      "app.plex.test", "/title1.html#!/search?query=fox");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), results));
  site_search::SiteSearchService* sites =
      site_search::SiteSearchServiceFactory::GetForProfile(
          browser()->GetProfile());
  EXPECT_TRUE(base::test::RunUntil(
      [&] { return sites->FindSite(u"plex", {}).has_value(); }));

  content::WebContents* page = OpenWith(IDC_NEW_TAB);
  EXPECT_EQ(content::EvalJs(page, content::JsReplace(kTabToSite, "ple",
                                                     "Plex")),
            "|Search Plex");
  EXPECT_TRUE(content::ExecJs(page, content::JsReplace(kTypeAndEnter,
                                                       "red owl")));
  const GURL owl = embedded_test_server()->GetURL(
      "app.plex.test", "/title1.html#!/search?query=red%20owl");
  EXPECT_TRUE(base::test::RunUntil([&] {
    content::WebContents* active =
        browser()->tab_strip_model()->GetActiveWebContents();
    return active && active->GetVisibleURL() == owl;
  }));

  history::HistoryService* history = HistoryServiceFactory::GetForProfile(
      browser()->GetProfile(), ServiceAccessType::EXPLICIT_ACCESS);
  history->DeleteURLs({results, owl});
  EXPECT_TRUE(base::test::RunUntil(
      [&] { return !sites->FindSite(u"plex", {}).has_value(); }));
}

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest, BrowserShortcutsFirst) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), embedded_test_server()->GetURL("/title1.html")));
  chrome::BrowserCommandController* controller =
      chrome::BrowserCommandController::From(browser());
  input::NativeWebKeyboardEvent key(blink::WebInputEvent::Type::kRawKeyDown,
                                    blink::WebInputEvent::kControlKey,
                                    base::TimeTicks::Now());
  key.windows_key_code = ui::VKEY_S;
  auto reserved = [&](int command) {
    return controller->IsReservedCommandOrKey(command, key);
  };

  // Off by default, as upstream.
  EXPECT_FALSE(reserved(IDC_TOGGLE_VERTICAL_TABS_COLLAPSE));
  EXPECT_FALSE(reserved(IDC_FIND));
  // Upstream's own reserved keys stay reserved.
  EXPECT_TRUE(reserved(IDC_NEW_WINDOW));

  browser()->GetProfile()->GetPrefs()->SetBoolean(
      prefs::kBrowserShortcutsFirst, true);
  EXPECT_TRUE(reserved(IDC_TOGGLE_VERTICAL_TABS_COLLAPSE));
  EXPECT_TRUE(reserved(IDC_COPY_URL));
  EXPECT_TRUE(reserved(IDC_FIND));
  EXPECT_TRUE(reserved(kToggleClaudeCommand));
  EXPECT_FALSE(reserved(IDC_BACK));
  EXPECT_FALSE(reserved(IDC_FORWARD));
  EXPECT_FALSE(reserved(IDC_STOP));

#if !BUILDFLAG(IS_MAC)
  // As the renderer host does with a key press, before the page: the window
  // runs Ctrl+S itself instead of handing it to the page first.
  content::WebContents* contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  EXPECT_EQ(contents->GetDelegate()->PreHandleKeyboardEvent(contents, key),
            content::KeyboardEventProcessingResult::HANDLED);
  browser()->GetProfile()->GetPrefs()->SetBoolean(
      prefs::kBrowserShortcutsFirst, false);
  EXPECT_EQ(contents->GetDelegate()->PreHandleKeyboardEvent(contents, key),
            content::KeyboardEventProcessingResult::NOT_HANDLED_IS_SHORTCUT);
#endif
}

// A press elsewhere in the window closes the bar even when the bubble never
// got the activation (shown while the window was still coming forward), and
// one on the bar doesn't.
// Centered on the page by default, or on the whole window, sidebar
// included, as the user chooses (prefs::kCommandBarCentering, #12). The
// anchor, not the bubble: a test screen can be too narrow for the bubble to
// be centered without leaving it.
IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest, CentersOnThePageOrTheWindow) {
  BrowserView* browser_view = BrowserView::GetBrowserViewForBrowser(browser());
  const gfx::Rect window = browser_view->GetBoundsInScreen();
  const gfx::Rect page =
      browser_view->contents_container()->GetBoundsInScreen();
  // They differ by the sidebar, so the test tells them apart.
  ASSERT_NE(window.CenterPoint().x(), page.CenterPoint().x());

  EXPECT_EQ(bar()->GetAnchorPoint().x(), page.CenterPoint().x());
  browser()->GetProfile()->GetPrefs()->SetInteger(
      prefs::kCommandBarCentering,
      static_cast<int>(prefs::CommandBarCentering::kWindow));
  EXPECT_EQ(bar()->GetAnchorPoint().x(), window.CenterPoint().x());
  // Vertically, its tallest (556) would be centered, unless that's closer
  // than 48 to the top.
  EXPECT_EQ(bar()->GetAnchorPoint().y(),
            window.y() + std::max(48, (window.height() - 556) / 2));
  // It still opens.
  ASSERT_TRUE(OpenWith(IDC_NEW_TAB));
}

// Compact (prefs::kCommandBarCompact, #12): a 44 field instead of 59 and
// 32 rows, which CommandBar's anchor follows (its tallest is 533, not 556).
// Read each time the bar opens.
IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest, Compact) {
  constexpr char kFieldHeight[] = R"(
    document.querySelector('compass-command-bar-app').shadowRoot
        .querySelector('#field').getBoundingClientRect().height)";
  constexpr char kRowHeights[] = R"(
    (async () => {
      const root =
          document.querySelector('compass-command-bar-app').shadowRoot;
      while (!root.querySelector('.result')) {
        await new Promise(r => setTimeout(r, 20));
      }
      return [...root.querySelectorAll('.result')].map(
          r => r.getBoundingClientRect().height).join(',');
    })())";
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), embedded_test_server()->GetURL("/title1.html")));
  BrowserView* browser_view = BrowserView::GetBrowserViewForBrowser(browser());
  const gfx::Rect page =
      browser_view->contents_container()->GetBoundsInScreen();

  content::WebContents* contents = OpenWith(IDC_NEW_TAB);
  ASSERT_TRUE(contents);
  EXPECT_EQ(content::EvalJs(contents, kFieldHeight), 59);
  EXPECT_EQ(bar()->GetAnchorPoint().y(),
            page.y() + std::max(48, (page.height() - 556) / 2));
  bar()->Close();

  browser()->GetProfile()->GetPrefs()->SetBoolean(prefs::kCommandBarCompact,
                                                  true);
  contents = OpenWith(IDC_NEW_TAB);
  ASSERT_TRUE(contents);
  EXPECT_EQ(content::EvalJs(contents, kFieldHeight), 44);
  // Every row is the compact height (an empty query lists recent entries).
  const std::string rows =
      content::EvalJs(contents, kRowHeights).ExtractString();
  EXPECT_FALSE(rows.empty());
  for (const std::string_view height :
       base::SplitStringPiece(rows, ",", base::TRIM_WHITESPACE,
                              base::SPLIT_WANT_NONEMPTY)) {
    EXPECT_EQ(height, "32");
  }
  EXPECT_EQ(bar()->GetAnchorPoint().y(),
            page.y() + std::max(48, (page.height() - 533) / 2));
}

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest, PressOutsideCloses) {
  ASSERT_TRUE(OpenWith(IDC_NEW_TAB));
  BrowserView* browser_view = BrowserView::GetBrowserViewForBrowser(browser());
  const gfx::Rect window = browser_view->GetWidget()->GetWindowBoundsInScreen();

  // On the bar: it stays. The bubble's own bounds: the page's container
  // bounds aren't in screen coordinates on macOS.
  views::Widget* bubble = views::Widget::GetWidgetForNativeWindow(
      bar()->web_contents_for_testing()->GetTopLevelNativeWindow());
  ASSERT_TRUE(bubble);
  ASSERT_NE(bubble, browser_view->GetWidget());
  bar()->OnWindowPress(bubble->GetWindowBoundsInScreen().CenterPoint());
  base::RunLoop().RunUntilIdle();
  EXPECT_TRUE(bar()->IsShowing());

  // At the window's bottom left corner, well away from the bar: it closes.
  bar()->OnWindowPress(window.bottom_left() + gfx::Vector2d(4, -4));
  EXPECT_TRUE(base::test::RunUntil([&] { return !bar()->IsShowing(); }));
  // Nothing was opened.
  EXPECT_EQ(browser()->tab_strip_model()->count(), 1);
}

// Whether |window|'s Today section has an entry for |url|.
bool HasTodayEntry(BrowserWindowInterface* window, const GURL& url) {
  const SidebarNode* today =
      WindowFeatures::From(window)->space_model().today_root();
  for (const auto& entry : today->children()) {
    if (entry->url() == url) {
      return true;
    }
  }
  return false;
}

// Whether |window| shows only an empty tab, with its command bar open.
bool ShowsEmptyTab(BrowserWindowInterface* window) {
  TabStripModel* model = window->GetTabStripModel();
  return model->count() == 1 && IsEmptyTab(model->GetActiveTab()) &&
         CommandBar::From(window)->IsShowing();
}

// No new tab page (docs/design/command-bar.md, "No new tab page"): a new tab
// is the empty page, with the command bar over it, and no entry.
IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest, NewTabPageIsTheEmptyPage) {
  const GURL url = embedded_test_server()->GetURL("/title1.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  TabStripModel* model = browser()->tab_strip_model();
  ASSERT_EQ(model->count(), 2);
  content::WebContents* empty = model->GetActiveWebContents();
  ASSERT_TRUE(content::WaitForLoadStop(empty));
  // The empty page's own title: no new tab page loaded.
  EXPECT_EQ(empty->GetTitle(), u"Compass");
  EXPECT_TRUE(IsEmptyTab(empty));
  EXPECT_TRUE(base::test::RunUntil([&] { return bar()->IsShowing(); }));
  EXPECT_EQ(
      WindowFeatures::From(browser())->tab_strip_bridge().GetNode(
          model->GetActiveTab()),
      nullptr);

  // Going back to the page closes it.
  bar()->Close();
  model->ActivateTabAt(0);
  EXPECT_TRUE(base::test::RunUntil([&] { return model->count() == 1; }));
  EXPECT_EQ(model->GetActiveWebContents()->GetVisibleURL(), url);
}

// With the toolbar shown ("Show the toolbar"), the empty pane opens no
// command bar, neither as it comes into view (as at startup) nor on a
// click: the address field is where the bar opens. New Tab still opens it.
IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest, EmptyPaneWithToolbar) {
  browser()->GetProfile()->GetPrefs()->SetBoolean(prefs::kShowToolbar, true);
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), embedded_test_server()->GetURL("/title1.html")));
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  content::WebContents* empty =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(content::WaitForLoadStop(empty));
  ASSERT_TRUE(IsEmptyTab(empty));
  // Its hint points at the address field, not at the pane.
  EXPECT_TRUE(base::test::RunUntil([&] {
    return content::EvalJs(empty,
                           "document.getElementById('hint').hidden && "
                           "!document.getElementById('toolbarHint').hidden")
        .ExtractBool();
  }));

  ASSERT_TRUE(content::ExecJs(empty, "document.body.click()"));
  // A round trip to the page, so its messages to the browser have come.
  ASSERT_TRUE(content::ExecJs(empty, "true"));
  base::RunLoop().RunUntilIdle();
  EXPECT_FALSE(bar()->IsShowing());

  chrome::ExecuteCommand(browser(), IDC_NEW_TAB);
  EXPECT_TRUE(base::test::RunUntil([&] { return bar()->IsShowing(); }));
}

// "New Tab opens a tab" (docs/design/command-bar.md, "Start page"): New Tab
// opens a New Tab entry on the empty page, with the bar over it; what's typed
// loads in that tab, and the entry stays when the window shows another tab.
IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest, StartPageNewTabOpensAnEntry) {
  browser()->GetProfile()->GetPrefs()->SetBoolean(prefs::kNewTabOpensTab,
                                                  true);
  const GURL url = embedded_test_server()->GetURL("/title1.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
  TabStripBridge& bridge = WindowFeatures::From(browser())->tab_strip_bridge();
  TabStripModel* model = browser()->tab_strip_model();

  content::WebContents* contents = OpenWith(IDC_NEW_TAB);
  ASSERT_EQ(model->count(), 2);
  content::WebContents* empty = model->GetActiveWebContents();
  ASSERT_TRUE(content::WaitForLoadStop(empty));
  EXPECT_TRUE(IsEmptyTab(empty));
  SidebarNode* node = bridge.GetNode(model->GetActiveTab());
  ASSERT_TRUE(node);
  EXPECT_EQ(node->parent(),
            WindowFeatures::From(browser())->space_model().today_root());
  EXPECT_EQ(node->title(), l10n_util::GetStringUTF16(IDS_NEW_TAB_TITLE));
  EXPECT_TRUE(node->url().is_empty());
  EXPECT_TRUE(base::test::RunUntil([&] {
    return empty->GetTitle() == l10n_util::GetStringUTF16(IDS_NEW_TAB_TITLE);
  }));

  // Away and back: the entry stays, and coming into view opens no bar.
  bar()->Close();
  model->ActivateTabAt(0);
  base::RunLoop().RunUntilIdle();
  ASSERT_EQ(model->count(), 2);
  model->ActivateTabAt(1);
  ASSERT_TRUE(content::ExecJs(empty, "true"));
  base::RunLoop().RunUntilIdle();
  EXPECT_FALSE(bar()->IsShowing());
  EXPECT_EQ(bridge.GetNode(model->GetActiveTab()), node);

  // A click opens it; what's typed loads in place.
  ASSERT_TRUE(content::ExecJs(empty, "document.body.click()"));
  EXPECT_TRUE(base::test::RunUntil([&] { return bar()->IsShowing(); }));
  contents = bar()->web_contents_for_testing();
  const GURL next = embedded_test_server()->GetURL("/title2.html");
  ASSERT_TRUE(content::ExecJs(contents,
                              content::JsReplace(kTypeAndEnter, next.spec())));
  EXPECT_TRUE(base::test::RunUntil([&] { return node->url() == next; }));
  EXPECT_EQ(model->count(), 2);
  EXPECT_EQ(model->GetActiveWebContents(), empty);
}

// From a window's own empty tab, a New Tab entry takes its place.
IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest,
                       StartPageEntryReplacesTheEmptyTab) {
  browser()->GetProfile()->GetPrefs()->SetBoolean(prefs::kNewTabOpensTab,
                                                  true);
  TabStripModel* model = browser()->tab_strip_model();
  // The window's own empty tab: its last tab closed.
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), embedded_test_server()->GetURL("/title1.html")));
  chrome::CloseTab(browser());
  ASSERT_TRUE(base::test::RunUntil([&] { return ShowsEmptyTab(browser()); }));
  ASSERT_FALSE(WindowFeatures::From(browser())->tab_strip_bridge().GetNode(
      model->GetActiveTab()));
  bar()->Close();
  OpenWith(IDC_NEW_TAB);
  EXPECT_TRUE(base::test::RunUntil([&] { return model->count() == 1; }));
  EXPECT_TRUE(WindowFeatures::From(browser())->tab_strip_bridge().GetNode(
      model->GetActiveTab()));
}

// The start page's picture: copied into the profile, shown over the empty
// page instead of the tint, and gone with the start page set back to empty.
IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest, StartPageImage) {
  Profile* profile = browser()->GetProfile();
  profile->GetPrefs()->SetBoolean(prefs::kNewTabOpensTab, true);
  base::ScopedAllowBlockingForTesting allow_blocking;
  base::ScopedTempDir temp;
  ASSERT_TRUE(temp.CreateUniqueTempDir());
  const base::FilePath source = temp.GetPath().AppendASCII("picture.png");
  SkBitmap bitmap;
  bitmap.allocN32Pixels(4, 3);
  bitmap.eraseColor(SK_ColorRED);
  ASSERT_TRUE(base::WriteFile(source, gfx::PNGCodec::EncodeBGRASkBitmap(
                                          bitmap, /*discard_transparency=*/false)
                                          .value()));
  base::test::TestFuture<bool> set;
  SetNewTabImage(profile, source, set.GetCallback());
  ASSERT_TRUE(set.Get());
  const base::FilePath copy = GetNewTabImagePath(profile);
  ASSERT_FALSE(copy.empty());
  EXPECT_EQ(copy.DirName(), profile->GetPath());
  EXPECT_TRUE(base::PathExists(copy));
  EXPECT_EQ(prefs::NewTabPage::kImage, GetNewTabPage(profile));

  OpenWith(IDC_NEW_TAB);
  content::WebContents* page =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(content::WaitForLoadStop(page));
  EXPECT_TRUE(base::test::RunUntil([&] {
    return content::EvalJs(page, "document.documentElement.hasAttribute("
                                 "'has-image')")
        .ExtractBool();
  }));
  // The page can load it: 4 wide.
  EXPECT_EQ(4, content::EvalJs(page, R"(new Promise(resolve => {
    const image = new Image();
    image.onload = () => resolve(image.naturalWidth);
    image.onerror = () => resolve(-1);
    image.src = getComputedStyle(document.documentElement)
        .getPropertyValue('--image').trim().slice(5, -2);
  }))"));

  // Another picture replaces the file.
  base::test::TestFuture<bool> again;
  SetNewTabImage(profile, source, again.GetCallback());
  ASSERT_TRUE(again.Get());
  EXPECT_NE(GetNewTabImagePath(profile), copy);
  EXPECT_FALSE(base::PathExists(copy));

  profile->GetPrefs()->SetInteger(prefs::kNewTabPage,
                                  static_cast<int>(prefs::NewTabPage::kEmpty));
  EXPECT_TRUE(base::test::RunUntil([&] {
    return !content::EvalJs(page, "document.documentElement.hasAttribute("
                                  "'has-image')")
                .ExtractBool();
  }));

  // Not a picture: refused.
  base::test::TestFuture<bool> refused;
  SetNewTabImage(profile, temp.GetPath().AppendASCII("notes.txt"),
                 refused.GetCallback());
  EXPECT_FALSE(refused.Get());
}

// The start page's website: New Tab loads it, as a Today entry.
IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest, StartPageWebsite) {
  EXPECT_EQ(FixupNewTabURL("example.com"), GURL("https://example.com/"));
  EXPECT_EQ(FixupNewTabURL(" http://example.com/a "),
            GURL("http://example.com/a"));
  EXPECT_FALSE(FixupNewTabURL("javascript:alert(1)"));
  EXPECT_FALSE(FixupNewTabURL("chrome://settings"));
  EXPECT_FALSE(FixupNewTabURL(""));

  PrefService* prefs = browser()->GetProfile()->GetPrefs();
  const GURL url = embedded_test_server()->GetURL("/title2.html");
  prefs->SetString(prefs::kNewTabURL, url.spec());
  prefs->SetInteger(prefs::kNewTabPage,
                    static_cast<int>(prefs::NewTabPage::kWebsite));
  // Off, New Tab still opens the bar alone.
  OpenWith(IDC_NEW_TAB);
  EXPECT_EQ(browser()->tab_strip_model()->count(), 1);
  bar()->Close();

  prefs->SetBoolean(prefs::kNewTabOpensTab, true);
  chrome::ExecuteCommand(browser(), IDC_NEW_TAB);
  TabStripModel* model = browser()->tab_strip_model();
  ASSERT_EQ(model->count(), 2);
  ASSERT_TRUE(content::WaitForLoadStop(model->GetActiveWebContents()));
  EXPECT_EQ(model->GetActiveWebContents()->GetLastCommittedURL(), url);
  EXPECT_TRUE(base::test::RunUntil([&] { return HasTodayEntry(browser(), url); }));
  EXPECT_FALSE(bar()->IsShowing());
}

// The start page can be an extension's new tab page; with the extension off,
// it's the empty page.
IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest, StartPageExtension) {
  Profile* profile = browser()->GetProfile();
  EXPECT_TRUE(GetNewTabExtensions(profile).empty());
  base::ScopedTempDir dir;
  scoped_refptr<const extensions::Extension> extension;
  {
    base::ScopedAllowBlockingForTesting allow_blocking;
    ASSERT_TRUE(dir.CreateUniqueTempDir());
    ASSERT_TRUE(base::WriteFile(dir.GetPath().AppendASCII("manifest.json"),
                                R"({
      "name": "Tabby", "version": "1", "manifest_version": 3,
      "chrome_url_overrides": {"newtab": "tab.html"}
    })"));
    ASSERT_TRUE(base::WriteFile(dir.GetPath().AppendASCII("tab.html"),
                                "<title>Tabby</title>"));
    extension = extensions::ChromeTestExtensionLoader(profile).LoadExtension(
        dir.GetPath());
  }
  ASSERT_TRUE(extension);
  const std::vector<NewTabExtension> found = GetNewTabExtensions(profile);
  ASSERT_EQ(found.size(), 1u);
  EXPECT_EQ(found[0].id, extension->id());
  EXPECT_EQ(found[0].name, "Tabby");

  PrefService* prefs = profile->GetPrefs();
  prefs->SetBoolean(prefs::kNewTabOpensTab, true);
  prefs->SetInteger(prefs::kNewTabPage,
                    static_cast<int>(prefs::NewTabPage::kExtension));
  // None chosen.
  EXPECT_EQ(GetNewTabPage(profile), prefs::NewTabPage::kEmpty);
  prefs->SetString(prefs::kNewTabExtension, extension->id());
  EXPECT_EQ(GetNewTabPage(profile), prefs::NewTabPage::kExtension);
  chrome::ExecuteCommand(browser(), IDC_NEW_TAB);
  TabStripModel* model = browser()->tab_strip_model();
  ASSERT_EQ(model->count(), 2);
  ASSERT_TRUE(content::WaitForLoadStop(model->GetActiveWebContents()));
  EXPECT_EQ(model->GetActiveWebContents()->GetLastCommittedURL(),
            extension->GetResourceURL("tab.html"));
  EXPECT_FALSE(bar()->IsShowing());

  extensions::ExtensionRegistrar::Get(profile)->DisableExtension(
      extension->id(), {extensions::disable_reason::DISABLE_USER_ACTION});
  EXPECT_EQ(GetNewTabPage(profile), prefs::NewTabPage::kEmpty);
}

// Switching to a space with nothing open doesn't load one of its entries:
// the window shows the empty page, with the command bar up.
IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest,
                       SwitchingToASpaceWithNothingOpenAsks) {
  const GURL url = embedded_test_server()->GetURL("/title1.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
  WindowFeatures* features = WindowFeatures::From(browser());
  SpaceModel* work = features->service().space_list().AddSpace(1, u"Work");
  SidebarNode* pinned =
      work->AddTab(work->pinned_root(), 0,
                   embedded_test_server()->GetURL("/title2.html"), u"Pinned");

  features->SwitchToSpace(*work);

  TabStripModel* model = browser()->tab_strip_model();
  ASSERT_EQ(model->count(), 1);
  EXPECT_TRUE(IsEmptyTab(model->GetActiveWebContents()));
  EXPECT_FALSE(features->registry().GetTab(pinned));
  EXPECT_TRUE(base::test::RunUntil([&] { return bar()->IsShowing(); }));
}

// The empty pane paints the space's tint, as Arc does, and follows its
// changes (docs/design/spaces.md, "Empty pane").
IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest, EmptyPaneTakesTheSpaceTint) {
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  content::WebContents* empty =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(content::WaitForLoadStop(empty));
  ASSERT_TRUE(IsEmptyTab(empty));
  constexpr char kTinted[] =
      "document.documentElement.hasAttribute('tinted')";
  constexpr char kGrain[] =
      "getComputedStyle(document.documentElement)"
      ".getPropertyValue('--grain-opacity').trim()";
  // A grey space: the page's own background.
  EXPECT_EQ(false, content::EvalJs(empty, kTinted));

  SpaceModel& space = WindowFeatures::From(browser())->space_model();
  space.SetColor(SpaceColor::FromRGB(108, 186, 217));
  space.SetIntensity(1);
  space.SetGrain(1);
  EXPECT_TRUE(base::test::RunUntil(
      [&] { return content::EvalJs(empty, kTinted).ExtractBool(); }));
  EXPECT_TRUE(base::test::RunUntil([&] {
    return content::EvalJs(empty, kGrain).ExtractString() != "0";
  }));
  // Arc's pane color for #6cbad9, opaque at full intensity.
  EXPECT_TRUE(base::test::RunUntil([&] {
    return content::EvalJs(empty,
                           "getComputedStyle(document.documentElement)"
                           ".getPropertyValue('--tint')")
               .ExtractString()
               .find("rgba(130, 182, 203, 1.000)") != std::string::npos;
  }));

  space.SetColor(SpaceColor::kGrey);
  EXPECT_TRUE(base::test::RunUntil(
      [&] { return !content::EvalJs(empty, kTinted).ExtractBool(); }));
}

// Closing the last tab leaves the window open on the empty page; what the
// command bar opens then takes its place.
IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest, ClosingTheLastTabKeepsTheWindow) {
  const GURL first = embedded_test_server()->GetURL("/title1.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), first));
  chrome::CloseTab(browser());
  ASSERT_TRUE(base::test::RunUntil([&] { return ShowsEmptyTab(browser()); }));
  EXPECT_FALSE(browser()->IsDeleteScheduled());
  EXPECT_FALSE(HasTodayEntry(browser(), first));

  const GURL second = embedded_test_server()->GetURL("/title2.html");
  ASSERT_TRUE(content::ExecJs(bar()->web_contents_for_testing(),
                              content::JsReplace(kTypeAndEnter, second.spec())));
  TabStripModel* model = browser()->tab_strip_model();
  EXPECT_TRUE(base::test::RunUntil([&] {
    return model->count() == 1 &&
           model->GetActiveWebContents()->GetVisibleURL() == second;
  }));
  EXPECT_TRUE(base::test::RunUntil(
      [&] { return HasTodayEntry(browser(), second); }));
}

// Closing the empty tab closes the window, as closing the window does.
IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest, ClosingTheEmptyTabClosesTheWindow) {
  BrowserWindowInterface* second = CreateBrowser(browser()->GetProfile());
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      second, embedded_test_server()->GetURL("/title1.html")));
  chrome::CloseTab(second);
  ASSERT_TRUE(base::test::RunUntil([&] { return ShowsEmptyTab(second); }));

  chrome::CloseTab(second);
  ui_test_utils::WaitForBrowserToClose(second);
}

// Sends a pointermove at screen position ($2, $3), moved by $4 pixels, to
// the $1th row, and returns the selected row's index.
constexpr char kPointerMove[] = R"(
  (async (index, x, y, movement) => {
    const root = document.querySelector('compass-command-bar-app').shadowRoot;
    while (root.querySelectorAll('.result').length <= index) {
      await new Promise(r => setTimeout(r, 20));
    }
    root.querySelectorAll('.result')[index].dispatchEvent(
        new PointerEvent('pointermove', {
          screenX: x, screenY: y, movementX: movement,
          bubbles: true, composed: true,
        }));
    await new Promise(r => setTimeout(r, 0));
    return Number(root.querySelector('.result[selected]').dataset.index);
  })($1, $2, $3, $4))";

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest, HoverNeedsRealMovement) {
  content::WebContents* contents = OpenWith(IDC_NEW_TAB);
  ASSERT_TRUE(contents);

  // Rows appearing under a resting pointer: no movement, no selection.
  EXPECT_EQ(0, content::EvalJs(contents, content::JsReplace(
                                             kPointerMove, 2, 100, 100, 0)));
  EXPECT_EQ(0, content::EvalJs(contents, content::JsReplace(
                                             kPointerMove, 2, 120, 100, 0)));
  // The pointer moves.
  EXPECT_EQ(2, content::EvalJs(contents, content::JsReplace(
                                             kPointerMove, 2, 140, 100, 20)));
}

// The inline completion is drawn after the typed text, not put in the field,
// so a keyboard that edits by Backspace and retyping (EVKey's Telex turning
// "oo" into "ô") deletes what was typed, not the completion (#16).
IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest, CompletionStaysOutOfTheField) {
  AddTypedPage(GURL(kTypedPage));
  content::WebContents* contents = OpenWith(IDC_NEW_TAB);
  ASSERT_TRUE(contents);

  EXPECT_EQ(content::EvalJs(contents,
                            content::JsReplace(kTypeUntilCompleted, "co")),
            "co|mpass-telex.com");
  // Backspace, then "ô". With the completion selected in the field, the
  // Backspace deleted it and left "coô".
  EXPECT_EQ(content::EvalJs(contents, R"(
    document.execCommand('delete');
    document.execCommand('insertText', false, 'ô');
    document.querySelector('compass-command-bar-app').shadowRoot
        .querySelector('#input').value)"),
            "cô");

  // Right takes the completion as typed text.
  EXPECT_EQ(content::EvalJs(contents,
                            content::JsReplace(kTypeUntilCompleted, "co")),
            "co|mpass-telex.com");
  ASSERT_TRUE(content::ExecJs(contents, R"(
    document.querySelector('compass-command-bar-app').shadowRoot
        .querySelector('#input').dispatchEvent(
            new KeyboardEvent('keydown', {key: 'ArrowRight'})))"));
  EXPECT_EQ(content::EvalJs(contents, kFieldAndCompletion),
            "compass-telex.com|");
}

// Results arriving while an IME composes (Windows' Vietnamese Telex) leave
// the field to it: the completion shows after the composition, and the
// IME's own replacement and commit land where it expects (#16).
IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest, CompletionDuringComposition) {
  AddTypedPage(GURL(kTypedPage));
  content::WebContents* contents = OpenWith(IDC_NEW_TAB);
  ASSERT_TRUE(contents);
  // The history's index has the page once a typed "co" completes.
  ASSERT_EQ(content::EvalJs(contents,
                            content::JsReplace(kTypeUntilCompleted, "co")),
            "co|mpass-telex.com");
  ASSERT_TRUE(content::ExecJs(contents, R"(
    const input = document.querySelector('compass-command-bar-app')
        .shadowRoot.querySelector('#input');
    input.value = '';
    input.dispatchEvent(new InputEvent('input', {inputType: 'deleteContent'}));
    input.focus();)"));

  content::RenderWidgetHost* widget =
      contents->GetPrimaryMainFrame()->GetRenderWidgetHost();
  content::SendImeSetCompositionTextToWidget(widget, u"co", {},
                                             gfx::Range::InvalidRange(), 2, 2);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return content::EvalJs(contents, kFieldAndCompletion) ==
           "co|mpass-telex.com";
  }));
  // Telex: the second "o" makes the composition "cô".
  content::SendImeSetCompositionTextToWidget(widget, u"cô", {},
                                             gfx::Range::InvalidRange(), 2, 2);
  content::SendImeCommitTextToWidget(widget, u"cô", {},
                                     gfx::Range::InvalidRange(), 0);
  EXPECT_TRUE(base::test::RunUntil([&] {
    return content::EvalJs(contents, kFieldAndCompletion)
               .ExtractString()
               .starts_with("cô|");
  }));
}

}  // namespace
}  // namespace compass
