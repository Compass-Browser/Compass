// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/views/peek/peek.h"

#include "base/functional/callback.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/run_loop.h"
#include "base/strings/utf_string_conversions.h"
#include "base/test/bind.h"
#include "base/test/icu_test_util.h"
#include "base/test/run_until.h"
#include "base/time/time.h"
#include "base/values.h"
#include "chrome/browser/extensions/tab_helper.h"
#include "chrome/browser/renderer_context_menu/render_view_context_menu_test_util.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/pdf/pdf_extension_test_util.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/autofill/autofill_popup_view_delegate.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/autofill/popup/popup_base_view.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "compass/browser/prefs/compass_prefs.h"
#include "compass/browser/sidebar/sidebar_node.h"
#include "compass/browser/sidebar/space_model.h"
#include "compass/browser/window_sync/tab_strip_bridge.h"
#include "compass/browser/ui/views/peek/peek_context_menu.h"
#include "compass/browser/window_sync/window_features.h"
#include "components/constrained_window/constrained_window_views.h"
#include "components/input/native_web_keyboard_event.h"
#include "components/prefs/pref_service.h"
#include "components/sessions/content/session_tab_helper.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/context_menu_params.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/hit_test_region_observer.h"
#include "content/public/test/prerender_test_util.h"
#include "net/dns/mock_host_resolver.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/blink/public/common/input/web_input_event.h"
#include "third_party/blink/public/common/input/web_mouse_event.h"
#include "ui/base/clipboard/clipboard.h"
#include "ui/base/clipboard/test/test_clipboard.h"
#include "ui/events/event.h"
#include "ui/events/event_constants.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/events/types/event_type.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/animation/animation_test_api.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/size.h"
#include "ui/gfx/geometry/vector2d.h"
#include "ui/views/widget/widget.h"
#include "ui/views/window/dialog_delegate.h"

namespace compass {
namespace {

// A page that is one big link to /title2.html.
constexpr char kLinkPage[] = R"(
  document.body.innerHTML =
      '<a id="link" href="/title2.html" ' +
      'style="display:block;width:200px;height:200px">Link</a>';
)";

class PeekBrowserTest : public InProcessBrowserTest {
 public:
  explicit PeekBrowserTest(gfx::Animation::RichAnimationRenderMode mode =
                               gfx::Animation::RichAnimationRenderMode::
                                   FORCE_DISABLED)
      : animation_mode_(
            gfx::AnimationTestApi::SetRichAnimationRenderMode(mode)) {}

  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    host_resolver()->AddRule("*", "127.0.0.1");
    ASSERT_TRUE(embedded_test_server()->Start());
  }

 protected:
  Peek* peek() { return Peek::From(browser()); }
  TabStripModel* tabs() { return browser()->tab_strip_model(); }
  content::WebContents* active_contents() {
    return tabs()->GetActiveWebContents();
  }

  // Option+clicks the link on a page of a.test and waits for Peek to show
  // /title2.html.
  void PeekAtLink() {
    ASSERT_TRUE(ui_test_utils::NavigateToURL(
        browser(), embedded_test_server()->GetURL("a.test", "/title1.html")));
    ASSERT_TRUE(content::ExecJs(active_contents(), kLinkPage));
    content::SimulateMouseClickAt(active_contents(),
                                  blink::WebInputEvent::kAltKey,
                                  blink::WebMouseEvent::Button::kLeft,
                                  gfx::Point(50, 50));
    ASSERT_TRUE(base::test::RunUntil(
        [&] { return peek()->IsShowing() && peek()->web_contents(); }));
    ASSERT_TRUE(content::WaitForLoadStop(peek()->web_contents()));
    ASSERT_EQ(peek()->web_contents()->GetLastCommittedURL().path(),
              "/title2.html");
  }

  // The size of the content area, which Peek covers.
  gfx::Size GetContentSize() {
    return BrowserView::GetBrowserViewForBrowser(browser())
        ->contents_container()
        ->size();
  }

  // Presses the mouse at |from| in Peek's widget, drags it by |offset| and
  // lets go. Straight to its root view: the user's mouse stays where it is, and
  // the widget only passes a drag on while the real mouse is pressed.
  void Drag(const gfx::Point& from, const gfx::Vector2d& offset) {
    SendMouse(ui::EventType::kMousePressed, from);
    // Past the drag threshold first, as a mouse would get there.
    SendMouse(ui::EventType::kMouseDragged, from + gfx::Vector2d(1, 1));
    SendMouse(ui::EventType::kMouseDragged, from + offset);
    SendMouse(ui::EventType::kMouseReleased, from + offset);
  }

  void Click(const gfx::Point& point) {
    SendMouse(ui::EventType::kMousePressed, point);
    SendMouse(ui::EventType::kMouseReleased, point);
  }

 private:
  void SendMouse(ui::EventType type, const gfx::Point& point) {
    ui::MouseEvent event(
        type, point, point, base::TimeTicks::Now(), ui::EF_LEFT_MOUSE_BUTTON,
        type == ui::EventType::kMouseDragged ? 0 : ui::EF_LEFT_MOUSE_BUTTON);
    views::View* root = peek()->widget_for_testing()->GetRootView();
    switch (type) {
      case ui::EventType::kMousePressed:
        root->OnMousePressed(event);
        break;
      case ui::EventType::kMouseDragged:
        root->OnMouseDragged(event);
        break;
      default:
        root->OnMouseReleased(event);
    }
  }

  gfx::AnimationTestApi::RenderModeResetter animation_mode_;
};

IN_PROC_BROWSER_TEST_F(PeekBrowserTest, OptionClickPeeksInsteadOfDownloading) {
  ASSERT_NO_FATAL_FAILURE(PeekAtLink());
  // No tab, no entry, and the page underneath stays.
  EXPECT_EQ(tabs()->count(), 1);
  EXPECT_EQ(active_contents()->GetLastCommittedURL().path(), "/title1.html");
  EXPECT_NE(peek()->web_contents(), active_contents());
  // Over the content area.
  EXPECT_TRUE(peek()->widget_for_testing()->IsVisible());
}

// "Open Link in Peek" in a link's context menu, after upstream's items: only
// for web pages.
IN_PROC_BROWSER_TEST_F(PeekBrowserTest, OpensFromTheContextMenu) {
  const GURL page = embedded_test_server()->GetURL("a.test", "/title1.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), page));
  const auto open_menu = [&](const GURL& link) {
    content::ContextMenuParams params;
    params.page_url = page;
    params.frame_url = page;
    params.link_url = link;
    params.unfiltered_link_url = link;
    auto menu = std::make_unique<TestRenderViewContextMenu>(
        *active_contents()->GetPrimaryMainFrame(), params);
    menu->Init();
    return menu;
  };
  EXPECT_FALSE(open_menu(GURL("mailto:a@example.com"))
                   ->IsItemPresent(peek::kOpenLinkInPeekContextCommand));

  const GURL link = embedded_test_server()->GetURL("a.test", "/title2.html");
  std::unique_ptr<TestRenderViewContextMenu> menu = open_menu(link);
  const auto item =
      menu->GetMenuModelAndItemIndex(peek::kOpenLinkInPeekContextCommand);
  const auto new_tab =
      menu->GetMenuModelAndItemIndex(IDC_CONTENT_CONTEXT_OPENLINKNEWTAB);
  ASSERT_TRUE(item);
  ASSERT_TRUE(new_tab);
  EXPECT_GT(item->second, new_tab->second);
  EXPECT_FALSE(item->first->GetIconAt(item->second).IsEmpty());
  ASSERT_TRUE(menu->IsCommandIdEnabled(peek::kOpenLinkInPeekContextCommand));
  menu->ExecuteCommand(peek::kOpenLinkInPeekContextCommand, 0);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return peek()->IsShowing() && peek()->web_contents(); }));
  ASSERT_TRUE(content::WaitForLoadStop(peek()->web_contents()));
  EXPECT_EQ(peek()->web_contents()->GetLastCommittedURL(), link);
  EXPECT_EQ(tabs()->count(), 1);
}

// A PDF shows in the card, in the PDF viewer (issue #22: an empty viewer).
IN_PROC_BROWSER_TEST_F(PeekBrowserTest, PdfLoads) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), embedded_test_server()->GetURL("a.test", "/title1.html")));
  ASSERT_TRUE(content::ExecJs(
      active_contents(),
      "document.body.innerHTML = '<a id=\"link\" href=\"/pdf/test.pdf\" ' +"
      "    'style=\"display:block;width:200px;height:200px\">PDF</a>';"));
  content::SimulateMouseClickAt(active_contents(),
                                blink::WebInputEvent::kAltKey,
                                blink::WebMouseEvent::Button::kLeft,
                                gfx::Point(50, 50));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return peek()->IsShowing() && peek()->web_contents(); }));
  ASSERT_TRUE(content::WaitForLoadStop(peek()->web_contents()));
  EXPECT_TRUE(pdf_extension_test_util::EnsurePDFHasLoaded(
      peek()->web_contents()));
}

// A tab-modal dialog from the page (a passkey's, HTTP auth, a client
// certificate) shows instead of crashing the browser (issue #24).
IN_PROC_BROWSER_TEST_F(PeekBrowserTest, WebModalDialogShows) {
  ASSERT_NO_FATAL_FAILURE(PeekAtLink());
  auto dialog = std::make_unique<views::DialogDelegate>();
  dialog->SetModalType(ui::mojom::ModalType::kChild);
  views::Widget* widget = constrained_window::ShowWebModalDialogViews(
      dialog.get(), peek()->web_contents());
  ASSERT_TRUE(widget);
  EXPECT_TRUE(widget->IsVisible());
  widget->CloseNow();
}

// The window getting the focus back from another app or a system dialog
// (Windows Hello after a passkey) keeps Peek (issue #24); the window taking it
// from the card, a click on the rest of the window, closes it.
IN_PROC_BROWSER_TEST_F(PeekBrowserTest, FocusBackFromOutsideKeepsPeek) {
  ASSERT_NO_FATAL_FAILURE(PeekAtLink());
  views::Widget* card = peek()->widget_for_testing();
  views::Widget* window =
      BrowserView::GetBrowserViewForBrowser(browser())->GetWidget();

  // Another app takes the focus from the card, then the window gets it.
  peek()->OnWidgetActivationChanged(card, true);
  peek()->OnWidgetActivationChanged(card, false);
  base::RunLoop().RunUntilIdle();
  peek()->OnWidgetActivationChanged(window, true);
  base::RunLoop().RunUntilIdle();
  EXPECT_TRUE(peek()->IsShowing());

  // The window takes it from the card, in the same event.
  peek()->OnWidgetActivationChanged(card, true);
  peek()->OnWidgetActivationChanged(card, false);
  peek()->OnWidgetActivationChanged(window, true);
  EXPECT_TRUE(base::test::RunUntil([&] { return !peek()->IsShowing(); }));
}

IN_PROC_BROWSER_TEST_F(PeekBrowserTest, EscapeCloses) {
  ASSERT_NO_FATAL_FAILURE(PeekAtLink());
  // As the renderer host does with a key the page didn't handle (synthetic
  // key presses don't come back to the delegate in tests).
  content::WebContents* page = peek()->web_contents();
  input::NativeWebKeyboardEvent escape(blink::WebInputEvent::Type::kRawKeyDown,
                                       blink::WebInputEvent::kNoModifiers,
                                       base::TimeTicks::Now());
  escape.windows_key_code = ui::VKEY_ESCAPE;
  EXPECT_TRUE(page->GetDelegate()->HandleKeyboardEvent(page, escape));
  EXPECT_TRUE(base::test::RunUntil([&] { return !peek()->IsShowing(); }));
  EXPECT_FALSE(peek()->web_contents());
  EXPECT_EQ(tabs()->count(), 1);
}

// Cmd+W closes Peek, not the tab under it.
IN_PROC_BROWSER_TEST_F(PeekBrowserTest, CloseTabClosesPeek) {
  ASSERT_NO_FATAL_FAILURE(PeekAtLink());
  chrome::ExecuteCommand(browser(), IDC_CLOSE_TAB);
  EXPECT_FALSE(peek()->IsShowing());
  EXPECT_EQ(tabs()->count(), 1);
}

// Cmd+O keeps the page: the same WebContents becomes the active tab.
IN_PROC_BROWSER_TEST_F(PeekBrowserTest, OpenFileOpensItAsATab) {
  ASSERT_NO_FATAL_FAILURE(PeekAtLink());
  content::WebContents* page = peek()->web_contents();
  chrome::ExecuteCommand(browser(), IDC_OPEN_FILE);
  EXPECT_FALSE(peek()->IsShowing());
  EXPECT_EQ(tabs()->count(), 2);
  EXPECT_EQ(active_contents(), page);
  EXPECT_EQ(page->GetLastCommittedURL().path(), "/title2.html");
}

// Beside the card, as Arc's Peek (issue #32): Back and Forward follow the
// page's history, Copy Link copies its link, Open in Split View puts it
// beside the tab underneath.
IN_PROC_BROWSER_TEST_F(PeekBrowserTest, BackAndForward) {
  ASSERT_NO_FATAL_FAILURE(PeekAtLink());
  content::WebContents* page = peek()->web_contents();
  EXPECT_FALSE(peek()->CanGoBackForTesting());
  EXPECT_FALSE(peek()->CanGoForwardForTesting());

  ASSERT_TRUE(content::NavigateToURL(
      page, embedded_test_server()->GetURL("a.test", "/title3.html")));
  EXPECT_TRUE(peek()->CanGoBackForTesting());
  EXPECT_FALSE(peek()->CanGoForwardForTesting());

  peek()->GoBack();
  ASSERT_TRUE(content::WaitForLoadStop(page));
  EXPECT_EQ(page->GetLastCommittedURL().path(), "/title2.html");
  ASSERT_TRUE(base::test::RunUntil([&] {
    return !peek()->CanGoBackForTesting() && peek()->CanGoForwardForTesting();
  }));

  peek()->GoForward();
  ASSERT_TRUE(content::WaitForLoadStop(page));
  EXPECT_EQ(page->GetLastCommittedURL().path(), "/title3.html");
  EXPECT_TRUE(peek()->IsShowing());
}

IN_PROC_BROWSER_TEST_F(PeekBrowserTest, CopyLink) {
  // Not the user's clipboard.
  ui::TestClipboard::CreateForCurrentThread();
  ASSERT_NO_FATAL_FAILURE(PeekAtLink());
  peek()->CopyLink();
  std::u16string copied;
  ui::Clipboard::GetForCurrentThread()->ReadText(
      ui::ClipboardBuffer::kCopyPaste, std::nullopt,
      base::BindLambdaForTesting(
          [&](std::u16string result) { copied = std::move(result); }));
  const std::u16string link = base::UTF8ToUTF16(
      peek()->web_contents()->GetLastCommittedURL().spec());
  EXPECT_EQ(copied, link);
  EXPECT_TRUE(peek()->IsShowing());

  // The Copy Link shortcut copies the peeked page's too, not the tab's under it
  // (issue #102).
  ui::Clipboard::GetForCurrentThread()->Clear(ui::ClipboardBuffer::kCopyPaste);
  chrome::ExecuteCommand(browser(), IDC_COPY_URL);
  ui::Clipboard::GetForCurrentThread()->ReadText(
      ui::ClipboardBuffer::kCopyPaste, std::nullopt,
      base::BindLambdaForTesting(
          [&](std::u16string result) { copied = std::move(result); }));
  EXPECT_EQ(copied, link);
  EXPECT_NE(copied, base::UTF8ToUTF16(
                        active_contents()->GetLastCommittedURL().spec()));
  EXPECT_TRUE(peek()->IsShowing());
  ui::Clipboard::DestroyClipboardForCurrentThread();
}

IN_PROC_BROWSER_TEST_F(PeekBrowserTest, OpenInSplitView) {
  ASSERT_NO_FATAL_FAILURE(PeekAtLink());
  content::WebContents* under = active_contents();
  content::WebContents* page = peek()->web_contents();
  peek()->OpenInSplit();
  EXPECT_FALSE(peek()->IsShowing());
  ASSERT_EQ(tabs()->count(), 2);
  EXPECT_EQ(active_contents(), page);

  // Their entries are a split's panes.
  TabStripBridge& bridge =
      WindowFeatures::From(browser())->tab_strip_bridge();
  const SidebarNode* page_node =
      bridge.GetNode(tabs::TabInterface::GetFromContents(page));
  const SidebarNode* under_node =
      bridge.GetNode(tabs::TabInterface::GetFromContents(under));
  ASSERT_TRUE(page_node);
  ASSERT_TRUE(under_node);
  EXPECT_EQ(page_node->parent(), under_node->parent());
  EXPECT_EQ(page_node->parent()->type(), SidebarNode::Type::kSplit);
}

IN_PROC_BROWSER_TEST_F(PeekBrowserTest, SwitchingTabsCloses) {
  ASSERT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
      browser(), GURL("about:blank"), WindowOpenDisposition::kNewBackgroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));
  ASSERT_NO_FATAL_FAILURE(PeekAtLink());
  tabs()->ActivateTabAt(tabs()->active_index() == 0 ? 1 : 0);
  EXPECT_TRUE(base::test::RunUntil([&] { return !peek()->IsShowing(); }));
}

// Links in the peeked page load in Peek; new tabs open in the window.
IN_PROC_BROWSER_TEST_F(PeekBrowserTest, LinksInThePage) {
  ASSERT_NO_FATAL_FAILURE(PeekAtLink());
  content::WebContents* page = peek()->web_contents();
  ASSERT_TRUE(content::ExecJs(page, "location.href = '/title3.html'"));
  ASSERT_TRUE(content::WaitForLoadStop(page));
  EXPECT_EQ(page->GetLastCommittedURL().path(), "/title3.html");
  EXPECT_EQ(tabs()->count(), 1);

  // A new tab shows over Peek, which closes.
  ui_test_utils::TabAddedWaiter tab_added(browser());
  content::ExecuteScriptAsync(page, "window.open('/title1.html')");
  tab_added.Wait();
  EXPECT_EQ(tabs()->count(), 2);
  EXPECT_TRUE(base::test::RunUntil([&] { return !peek()->IsShowing(); }));
}

// The page's title and host show above the card, and follow its navigations.
IN_PROC_BROWSER_TEST_F(PeekBrowserTest, TitleAndHostAboveTheCard) {
  ASSERT_NO_FATAL_FAILURE(PeekAtLink());
  EXPECT_TRUE(base::test::RunUntil([&] {
    return peek()->GetTitleForTesting() == u"Title Of Awesomeness";
  }));
  EXPECT_EQ(peek()->GetHostForTesting(), u"a.test");

  content::WebContents* page = peek()->web_contents();
  ASSERT_TRUE(content::ExecJs(page, "document.title = 'Renamed'"));
  EXPECT_TRUE(base::test::RunUntil(
      [&] { return peek()->GetTitleForTesting() == u"Renamed"; }));
}

// The card moves by its title and resizes by its edges, and stays in the
// content area (issue #78).
IN_PROC_BROWSER_TEST_F(PeekBrowserTest, DraggingMovesAndResizes) {
  ASSERT_NO_FATAL_FAILURE(PeekAtLink());
  const gfx::Rect start = peek()->GetCardBoundsForTesting();

  // A corner first, for room to move. Not by much: a test's window is small,
  // and the card stops at 280 px.
  Drag(start.bottom_right() + gfx::Vector2d(2, 2), gfx::Vector2d(-60, -80));
  gfx::Rect expected = start;
  expected.set_size(start.size() - gfx::Size(60, 80));
  EXPECT_EQ(peek()->GetCardBoundsForTesting(), expected);

  // One edge.
  Drag(gfx::Point(expected.x() - 3, expected.CenterPoint().y()),
       gfx::Vector2d(20, 50));
  expected.Inset(gfx::Insets::TLBR(0, 20, 0, 0));
  EXPECT_EQ(peek()->GetCardBoundsForTesting(), expected);

  // The title moves it; the title goes along.
  const gfx::Rect title = peek()->GetTitleBoundsForTesting();
  Drag(title.CenterPoint(), gfx::Vector2d(30, 40));
  expected.Offset(30, 40);
  EXPECT_EQ(peek()->GetCardBoundsForTesting(), expected);
  EXPECT_EQ(peek()->GetTitleBoundsForTesting(), title + gfx::Vector2d(30, 40));

  // Far out, it stops with its title and buttons inside.
  Drag(peek()->GetTitleBoundsForTesting().CenterPoint(),
       gfx::Vector2d(5000, 5000));
  const gfx::Rect area(peek()->widget_for_testing()->GetSize());
  EXPECT_TRUE(area.Contains(peek()->GetCardBoundsForTesting()));
  EXPECT_LT(peek()->GetCardBoundsForTesting().right(), area.right() - 28);
  EXPECT_EQ(peek()->GetCardBoundsForTesting().size(), expected.size());

  // And it doesn't get smaller than what can be used.
  const gfx::Rect moved = peek()->GetCardBoundsForTesting();
  Drag(moved.origin() - gfx::Vector2d(2, 2), gfx::Vector2d(5000, 5000));
  gfx::Size smallest(280, 240);
  smallest.SetToMin(moved.size());
  EXPECT_EQ(peek()->GetCardBoundsForTesting().size(), smallest);
  EXPECT_EQ(peek()->GetCardBoundsForTesting().bottom_right(),
            moved.bottom_right());

  // None of it closed Peek. A click beside the card still does.
  EXPECT_TRUE(peek()->IsShowing());
  Click(gfx::Point(2, area.height() / 2));
  EXPECT_TRUE(base::test::RunUntil([&] { return !peek()->IsShowing(); }));
}

// In a right-to-left language the card, its title and its buttons are laid out
// mirrored, and go where the mouse does.
IN_PROC_BROWSER_TEST_F(PeekBrowserTest, DraggingRightToLeft) {
  base::test::ScopedRestoreICUDefaultLocale locale("he");
  ASSERT_NO_FATAL_FAILURE(PeekAtLink());
  const int width = peek()->widget_for_testing()->GetSize().width();
  // From a child's bounds to where it is on screen, and back.
  auto mirrored = [&](gfx::Rect bounds) {
    bounds.set_x(width - bounds.right());
    return bounds;
  };
  gfx::Rect card = mirrored(peek()->GetCardBoundsForTesting());

  // The bottom left corner, on screen.
  Drag(card.bottom_left() + gfx::Vector2d(-2, 2), gfx::Vector2d(60, -80));
  card.Inset(gfx::Insets::TLBR(0, 60, 80, 0));
  EXPECT_EQ(mirrored(peek()->GetCardBoundsForTesting()), card);

  Drag(mirrored(peek()->GetTitleBoundsForTesting()).CenterPoint(),
       gfx::Vector2d(-30, 40));
  card.Offset(-30, 40);
  EXPECT_EQ(mirrored(peek()->GetCardBoundsForTesting()), card);
  EXPECT_TRUE(peek()->IsShowing());
}

// Off, as at first: the next card opens in the middle again.
IN_PROC_BROWSER_TEST_F(PeekBrowserTest, ForgetsItsBounds) {
  ASSERT_NO_FATAL_FAILURE(PeekAtLink());
  const gfx::Rect start = peek()->GetCardBoundsForTesting();
  Drag(start.bottom_right() + gfx::Vector2d(2, 2), gfx::Vector2d(-100, -80));
  ASSERT_NE(peek()->GetCardBoundsForTesting(), start);
  peek()->Close();
  ASSERT_TRUE(base::test::RunUntil([&] { return !peek()->web_contents(); }));

  ASSERT_NO_FATAL_FAILURE(PeekAtLink());
  EXPECT_EQ(peek()->GetCardBoundsForTesting(), start);
  EXPECT_TRUE(
      browser()->GetProfile()->GetPrefs()->GetDict(prefs::kPeekBounds).empty());
}

// "Remember Peek size and position": the next card opens there, moved
// and made smaller only as the window needs, which isn't saved.
IN_PROC_BROWSER_TEST_F(PeekBrowserTest, RemembersItsBounds) {
  PrefService* prefs = browser()->GetProfile()->GetPrefs();
  prefs->SetBoolean(prefs::kPeekRememberBounds, true);
  ASSERT_NO_FATAL_FAILURE(PeekAtLink());
  const gfx::Rect start = peek()->GetCardBoundsForTesting();
  Drag(start.origin() - gfx::Vector2d(2, 2), gfx::Vector2d(120, 60));
  const gfx::Rect chosen = peek()->GetCardBoundsForTesting();
  ASSERT_EQ(chosen.bottom_right(), start.bottom_right());
  ASSERT_NE(chosen, start);
  peek()->Close();
  ASSERT_TRUE(base::test::RunUntil([&] { return !peek()->web_contents(); }));

  ASSERT_NO_FATAL_FAILURE(PeekAtLink());
  EXPECT_EQ(peek()->GetCardBoundsForTesting(), chosen);
  peek()->Close();
  ASSERT_TRUE(base::test::RunUntil([&] { return !peek()->web_contents(); }));

  // As if chosen in a larger window: it moves to fit, at its size.
  const gfx::Size window = GetContentSize();
  const base::DictValue farther = base::DictValue()
                                      .Set("x", window.width())
                                      .Set("y", window.height())
                                      .Set("width", 300)
                                      .Set("height", 260);
  prefs->SetDict(prefs::kPeekBounds, farther.Clone());
  ASSERT_NO_FATAL_FAILURE(PeekAtLink());
  EXPECT_EQ(peek()->GetCardBoundsForTesting().size(), gfx::Size(300, 260));
  EXPECT_TRUE(gfx::Rect(window).Contains(peek()->GetCardBoundsForTesting()));
  EXPECT_EQ(prefs->GetDict(prefs::kPeekBounds), farther);
  peek()->Close();
  ASSERT_TRUE(base::test::RunUntil([&] { return !peek()->web_contents(); }));

  // Too large for it, it's smaller too.
  prefs->SetDict(prefs::kPeekBounds, base::DictValue()
                                         .Set("x", 0)
                                         .Set("y", 0)
                                         .Set("width", 9000)
                                         .Set("height", 9000));
  ASSERT_NO_FATAL_FAILURE(PeekAtLink());
  EXPECT_TRUE(gfx::Rect(window).Contains(peek()->GetCardBoundsForTesting()));
  EXPECT_EQ(prefs->GetDict(prefs::kPeekBounds).FindInt("width"), 9000);
}

class PeekAnimatedBrowserTest : public PeekBrowserTest {
 public:
  PeekAnimatedBrowserTest()
      : PeekBrowserTest(
            gfx::Animation::RichAnimationRenderMode::FORCE_ENABLED) {}
};

// Closing fades the card out before it goes; Peek counts as closed at once,
// so Cmd+W closes the tab again.
IN_PROC_BROWSER_TEST_F(PeekAnimatedBrowserTest, ClosingFadesOut) {
  ASSERT_NO_FATAL_FAILURE(PeekAtLink());
  views::Widget* widget = peek()->widget_for_testing();
  peek()->Close();
  EXPECT_FALSE(peek()->IsShowing());
  // Still on screen while it fades.
  EXPECT_EQ(peek()->widget_for_testing(), widget);
  EXPECT_TRUE(peek()->web_contents());
  EXPECT_TRUE(base::test::RunUntil([&] { return !peek()->web_contents(); }));
  EXPECT_FALSE(peek()->widget_for_testing());
  EXPECT_EQ(tabs()->count(), 1);
}

// Another Option+click while the card fades out shows the new page.
IN_PROC_BROWSER_TEST_F(PeekAnimatedBrowserTest, PeekingAgainWhileClosing) {
  ASSERT_NO_FATAL_FAILURE(PeekAtLink());
  peek()->Close();
  content::SimulateMouseClickAt(active_contents(),
                                blink::WebInputEvent::kAltKey,
                                blink::WebMouseEvent::Button::kLeft,
                                gfx::Point(50, 50));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return peek()->IsShowing() && peek()->web_contents(); }));
  ASSERT_TRUE(content::WaitForLoadStop(peek()->web_contents()));
  EXPECT_EQ(peek()->web_contents()->GetLastCommittedURL().path(),
            "/title2.html");
}

// A target=_blank link from a pinned tab peeks instead of opening a tab;
// the same link from a Today entry opens a tab.
IN_PROC_BROWSER_TEST_F(PeekBrowserTest, PinnedTabLinksToNewTabsPeek) {
  constexpr char kBlankLink[] = R"(
    document.body.innerHTML =
        '<a id="link" href="/title2.html" target="_blank" ' +
        'style="display:block;width:200px;height:200px">Link</a>';
  )";
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), embedded_test_server()->GetURL("a.test", "/title1.html")));
  ASSERT_TRUE(content::ExecJs(active_contents(), kBlankLink));

  // From Today: a new tab.
  {
    ui_test_utils::TabAddedWaiter tab_added(browser());
    content::SimulateMouseClickAt(active_contents(), 0,
                                  blink::WebMouseEvent::Button::kLeft,
                                  gfx::Point(50, 50));
    tab_added.Wait();
  }
  EXPECT_FALSE(peek()->IsShowing());
  ASSERT_EQ(tabs()->count(), 2);
  tabs()->CloseWebContentsAt(tabs()->active_index(),
                             TabCloseTypes::CLOSE_NONE);
  ASSERT_EQ(tabs()->count(), 1);

  // Pinned: Peek.
  WindowFeatures* features = WindowFeatures::From(browser());
  SpaceModel& model = features->space_model();
  SidebarNode* node = features->tab_strip_bridge().GetNode(
      tabs::TabInterface::GetFromContents(active_contents()));
  ASSERT_TRUE(node);
  model.Move(node, model.pinned_root(), 0);
  content::WebContents* pinned = active_contents();

  content::SimulateMouseClickAt(pinned, 0, blink::WebMouseEvent::Button::kLeft,
                                gfx::Point(50, 50));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return peek()->IsShowing() && peek()->web_contents(); }));
  ASSERT_TRUE(content::WaitForLoadStop(peek()->web_contents()));
  EXPECT_EQ(peek()->web_contents()->GetLastCommittedURL().path(),
            "/title2.html");
  EXPECT_EQ(tabs()->count(), 1);
  EXPECT_EQ(active_contents(), pinned);

  // Kept, it becomes a Today entry.
  chrome::ExecuteCommand(browser(), IDC_OPEN_FILE);
  EXPECT_EQ(tabs()->count(), 2);
  EXPECT_EQ(active_contents()->GetLastCommittedURL().path(), "/title2.html");
}

// A PDF from a target=_blank link of a pinned tab loads too (issue #22).
// Unlike an Option+clicked page, the page comes with a SessionTabHelper, made
// when the window created it: its tab id made the viewer look for the tab with
// chrome.tabs and never load the PDF.
IN_PROC_BROWSER_TEST_F(PeekBrowserTest, PinnedTabPdfLoads) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), embedded_test_server()->GetURL("a.test", "/title1.html")));
  ASSERT_TRUE(content::ExecJs(
      active_contents(),
      "document.body.innerHTML = '<a id=\"link\" href=\"/pdf/test.pdf\" ' +"
      "    'target=\"_blank\" ' +"
      "    'style=\"display:block;width:200px;height:200px\">PDF</a>';"));
  WindowFeatures* features = WindowFeatures::From(browser());
  SpaceModel& model = features->space_model();
  SidebarNode* node = features->tab_strip_bridge().GetNode(
      tabs::TabInterface::GetFromContents(active_contents()));
  ASSERT_TRUE(node);
  model.Move(node, model.pinned_root(), 0);

  content::SimulateMouseClickAt(active_contents(), 0,
                                blink::WebMouseEvent::Button::kLeft,
                                gfx::Point(50, 50));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return peek()->IsShowing() && peek()->web_contents(); }));
  ASSERT_TRUE(content::WaitForLoadStop(peek()->web_contents()));
  EXPECT_EQ(tabs()->count(), 1);
  EXPECT_TRUE(pdf_extension_test_util::EnsurePDFHasLoaded(
      peek()->web_contents()));
}

// A target=_blank link of a pinned tab to a page its site had prerendered for
// a new tab: the page comes with the extensions' tab helper, which needs the
// tab id Peek removes, and the next navigation crashed.
class PeekPrerenderBrowserTest : public PeekBrowserTest {
 protected:
  content::test::PrerenderTestHelper prerender_helper_{base::BindRepeating(
      &PeekPrerenderBrowserTest::active_contents, base::Unretained(this))};
};

IN_PROC_BROWSER_TEST_F(PeekPrerenderBrowserTest, PinnedTabPrerenderedLink) {
  // Pages are prerendered from secure origins only; not localhost, where
  // developer mode's network log (dev_mode::NetworkLog) turns that off.
  net::EmbeddedTestServer server(net::EmbeddedTestServer::TYPE_HTTPS);
  server.SetSSLConfig(net::EmbeddedTestServer::CERT_TEST_NAMES);
  server.AddDefaultHandlers(GetChromeTestDataDir());
  ASSERT_TRUE(server.Start());
  const GURL page = server.GetURL("a.test", "/title1.html");
  const GURL target = server.GetURL("a.test", "/title2.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), page));
  ASSERT_TRUE(content::ExecJs(
      active_contents(),
      "document.body.innerHTML = '<a id=\"link\" href=\"/title2.html\" ' +"
      "    'target=\"_blank\" ' +"
      "    'style=\"display:block;width:200px;height:200px\">Link</a>';"));
  WindowFeatures* features = WindowFeatures::From(browser());
  SpaceModel& model = features->space_model();
  SidebarNode* node = features->tab_strip_bridge().GetNode(
      tabs::TabInterface::GetFromContents(active_contents()));
  ASSERT_TRUE(node);
  model.Move(node, model.pinned_root(), 0);

  ASSERT_TRUE(prerender_helper_.AddPrerender(
      target, /*eagerness=*/std::nullopt, "_blank"));

  content::SimulateMouseClickAt(active_contents(), 0,
                                blink::WebMouseEvent::Button::kLeft,
                                gfx::Point(50, 50));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return peek()->IsShowing() && peek()->web_contents(); }));
  content::WebContents* peeked = peek()->web_contents();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return peeked->GetLastCommittedURL() == target; }));
  ASSERT_TRUE(content::WaitForLoadStop(peeked));
  EXPECT_EQ(true, content::EvalJs(
                      peeked,
                      "performance.getEntriesByType('navigation')[0]"
                      "    .activationStart > 0"));
  EXPECT_FALSE(sessions::SessionTabHelper::IdForTab(peeked).is_valid());
  EXPECT_FALSE(extensions::TabHelper::FromWebContents(peeked));
  // To another site, in a new frame.
  const GURL other = embedded_test_server()->GetURL("b.test", "/title3.html");
  ASSERT_TRUE(content::NavigateToURL(peeked, other));
  // As a tab it gets the helpers back.
  peek()->OpenAsEntry();
  ASSERT_TRUE(base::test::RunUntil([&] { return tabs()->count() == 2; }));
  EXPECT_EQ(active_contents(), peeked);
  EXPECT_TRUE(sessions::SessionTabHelper::IdForTab(peeked).is_valid());
  EXPECT_TRUE(extensions::TabHelper::FromWebContents(peeked));
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), page));
}

// The autofill popup of a card that closes: the popup hides, and its window,
// which closes in a task of its own, can outlive the card's.
class TestAutofillPopup : public autofill::PopupBaseView {
 public:
  using PopupBaseView::DoHide;
  using PopupBaseView::DoShow;
  TestAutofillPopup(base::WeakPtr<autofill::AutofillPopupViewDelegate> delegate,
                    views::Widget* parent,
                    base::OnceClosure destroyed)
      : PopupBaseView(std::move(delegate), parent),
        destroyed_(std::move(destroyed)) {}
  ~TestAutofillPopup() override = default;

 private:
  // autofill::PopupBaseView:
  bool DoUpdateBoundsAndRedrawPopup() override {
    GetWidget()->SetBounds(gfx::Rect(100, 100, 100, 40));
    return true;
  }

  // Quits the test's loop once the task that deletes the popup is done.
  base::ScopedClosureRunner destroyed_;
};

class TestAutofillPopupDelegate : public autofill::AutofillPopupViewDelegate {
 public:
  explicit TestAutofillPopupDelegate(content::WebContents* contents)
      : contents_(contents), element_(contents->GetViewBounds()) {
    element_.set_size(gfx::SizeF(100, 20));
    element_.Offset(100, 150);
  }
  void Hide(autofill::SuggestionHidingReason reason) override {}
  void ViewDestroyed() override {}
  gfx::NativeView container_view() const override {
    return contents_->GetNativeView();
  }
  content::WebContents* GetWebContents() const override { return contents_; }
  const gfx::RectF& element_bounds() const override { return element_; }
  autofill::PopupAnchorType anchor_type() const override {
    return autofill::PopupAnchorType::kField;
  }
  base::i18n::TextDirection GetElementTextDirection() const override {
    return base::i18n::LEFT_TO_RIGHT;
  }
  base::WeakPtr<autofill::AutofillPopupViewDelegate> GetWeakPtr() {
    return weak_factory_.GetWeakPtr();
  }

 private:
  raw_ptr<content::WebContents> contents_;
  gfx::RectF element_;
  base::WeakPtrFactory<TestAutofillPopupDelegate> weak_factory_{this};
};

IN_PROC_BROWSER_TEST_F(PeekBrowserTest, AutofillPopupOutlivesItsWindow) {
  TestAutofillPopupDelegate delegate(active_contents());
  views::Widget* browser_widget =
      BrowserView::GetBrowserViewForBrowser(browser())->GetWidget();
  // Not the popup's native parent, so that it doesn't take the popup along.
  views::Widget::InitParams params(
      views::Widget::InitParams::CLIENT_OWNS_WIDGET,
      views::Widget::InitParams::TYPE_WINDOW_FRAMELESS);
  params.context = browser_widget->GetNativeWindow();
  params.bounds = gfx::Rect(100, 100, 400, 400);
  auto parent = std::make_unique<views::Widget>();
  parent->Init(std::move(params));

  base::RunLoop destroyed;
  auto* popup = new TestAutofillPopup(delegate.GetWeakPtr(), parent.get(),
                                      destroyed.QuitClosure());
  ASSERT_TRUE(popup->DoShow());
  views::Widget* popup_widget = popup->GetWidget();
  ASSERT_TRUE(popup_widget);
  views::Widget::ReparentNativeView(popup_widget->GetNativeView(),
                                    browser_widget->GetNativeView());
  popup->DoHide();
  parent.reset();
  destroyed.Run();
}

// "Keep pinned tabs on their site" (#39): a link to another site clicked in a
// pinned tab opens a new tab. Off, on the same site, from a script or away
// from the pinned site, it navigates the pinned tab.
IN_PROC_BROWSER_TEST_F(PeekBrowserTest, PinnedTabLinksToOtherSites) {
  const auto url = [&](const char* host, const char* path) {
    return embedded_test_server()->GetURL(host, path);
  };
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(),
                                           url("a.test", "/title1.html")));
  WindowFeatures* features = WindowFeatures::From(browser());
  SpaceModel& model = features->space_model();
  SidebarNode* node = features->tab_strip_bridge().GetNode(
      tabs::TabInterface::GetFromContents(active_contents()));
  ASSERT_TRUE(node);
  model.Move(node, model.pinned_root(), 0);
  content::WebContents* pinned = active_contents();
  ASSERT_EQ(node->saved_url(), url("a.test", "/title1.html"));

  const auto click_link_to = [&](const GURL& target) {
    ASSERT_TRUE(content::ExecJs(
        pinned, content::JsReplace(
                    "document.body.innerHTML = '<a id=\"link\" "
                    "style=\"display:block;width:200px;height:200px\">Link"
                    "</a>'; document.getElementById('link').href = $1;",
                    target)));
    // A click before the new page paints is dropped.
    content::SimulateEndOfPaintHoldingOnPrimaryMainFrame(pinned);
    content::WaitForHitTestData(pinned->GetPrimaryMainFrame());
    content::SimulateMouseClickAt(pinned, 0,
                                  blink::WebMouseEvent::Button::kLeft,
                                  gfx::Point(50, 50));
  };
  const auto navigates_pinned =
      [&](const GURL& target) -> testing::AssertionResult {
    // A new tab ends the wait too, as a failure.
    if (base::test::RunUntil([&] {
          return tabs()->count() != 1 ||
                 (pinned->GetLastCommittedURL() == target &&
                  !pinned->IsLoading());
        }) &&
        tabs()->count() == 1) {
      return testing::AssertionSuccess();
    }
    return testing::AssertionFailure()
           << "The pinned tab is at " << pinned->GetLastCommittedURL() << ", "
           << tabs()->count() << " tabs";
  };

  // Off, the default.
  ASSERT_NO_FATAL_FAILURE(click_link_to(url("b.test", "/title2.html")));
  EXPECT_TRUE(navigates_pinned(url("b.test", "/title2.html")));

  browser()->GetProfile()->GetPrefs()->SetBoolean(prefs::kPinnedLinksInNewTab,
                                                  true);
  // Away from its site already: links go on in it, and back.
  ASSERT_NO_FATAL_FAILURE(click_link_to(url("c.test", "/title2.html")));
  EXPECT_TRUE(navigates_pinned(url("c.test", "/title2.html")));
  ASSERT_NO_FATAL_FAILURE(click_link_to(url("a.test", "/title1.html")));
  EXPECT_TRUE(navigates_pinned(url("a.test", "/title1.html")));

  // The same site, a subdomain included.
  ASSERT_NO_FATAL_FAILURE(click_link_to(url("www.a.test", "/title2.html")));
  EXPECT_TRUE(navigates_pinned(url("www.a.test", "/title2.html")));

  // Another site: a new tab in front, and the pinned tab stays.
  ASSERT_NO_FATAL_FAILURE(click_link_to(url("b.test", "/title3.html")));
  ASSERT_TRUE(base::test::RunUntil([&] { return tabs()->count() == 2; }));
  EXPECT_NE(active_contents(), pinned);
  ASSERT_TRUE(content::WaitForLoadStop(active_contents()));
  EXPECT_EQ(active_contents()->GetLastCommittedURL(),
            url("b.test", "/title3.html"));
  EXPECT_EQ(pinned->GetLastCommittedURL(), url("www.a.test", "/title2.html"));
  const SidebarNode* opened = features->tab_strip_bridge().GetNode(
      tabs::TabInterface::GetFromContents(active_contents()));
  ASSERT_TRUE(opened);
  EXPECT_FALSE(features->tab_strip_bridge().IsPinned(opened));
  tabs()->CloseWebContentsAt(tabs()->active_index(),
                             TabCloseTypes::CLOSE_NONE);
  ASSERT_EQ(tabs()->count(), 1);

  // A script, as sign-in buttons do.
  ASSERT_TRUE(content::ExecJs(
      pinned, content::JsReplace("location.href = $1",
                                 url("b.test", "/title2.html"))));
  EXPECT_TRUE(navigates_pinned(url("b.test", "/title2.html")));
}

}  // namespace
}  // namespace compass
