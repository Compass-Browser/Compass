// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/shortcuts/shortcut_settings.h"
#include "compass/browser/ui/views/corner_radius.h"
#include "compass/browser/ui/views/sidebar/sidebar_header.h"

#include <algorithm>
#include <optional>
#include <set>
#include <string>

#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/functional/function_ref.h"
#include "base/threading/thread_restrictions.h"
#include "base/strings/stringprintf.h"
#include "base/strings/utf_string_conversions.h"
#include "base/test/bind.h"
#include "base/test/run_until.h"
#include "chrome/browser/autocomplete/chrome_autocomplete_scheme_classifier.h"
#include "chrome/browser/extensions/chrome_test_extension_loader.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/actions/chrome_action_id.h"
#include "chrome/browser/ui/animation/browser_animation_controller.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_element_identifiers.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/vertical_tab_strip_state_controller.h"
#include "chrome/browser/ui/toolbar/pinned_toolbar/pinned_toolbar_actions_model.h"
#include "chrome/browser/ui/toolbar/toolbar_actions_model.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/browser/ui/view_ids.h"
#include "chrome/browser/ui/views/animations/tab_strip_animations.h"
#include "chrome/browser/ui/views/bubble_anchor_util_views.h"
#include "chrome/browser/ui/views/extensions/extension_popup.h"
#include "chrome/browser/ui/views/frame/top_container_view.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/multi_contents_view.h"
#include "chrome/browser/ui/views/frame/contents_web_view.h"
#include "chrome/browser/ui/views/location_bar/location_bar_bubble_delegate_view.h"
#include "chrome/browser/ui/views/location_bar/location_bar_view.h"
#include "chrome/browser/ui/views/omnibox/omnibox_view_views.h"
#include "compass/browser/ui/views/sidebar/toolbar_address.h"
#include "net/base/host_port_pair.h"
#include "ui/gfx/text_constants.h"
#include "chrome/browser/ui/views/omnibox/omnibox_view_views.h"
#include "chrome/browser/ui/omnibox/omnibox_controller.h"
#include "chrome/browser/ui/views/location_bar/location_icon_view.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "chrome/browser/ui/views/controls/rich_hover_button.h"
#include "chrome/browser/ui/views/extensions/extensions_menu_view.h"
#include "chrome/browser/ui/views/controls/hover_button.h"
#include "chrome/browser/ui/views/extensions/extensions_menu_item_view.h"
#include "chrome/browser/ui/views/extensions/extensions_toolbar_button.h"
#include "chrome/browser/ui/views/extensions/extensions_toolbar_desktop.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/mojom/menu_source_type.mojom.h"
#include "ui/compositor/layer.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/codec/png_codec.h"
#include "ui/gfx/image/image_skia.h"
#include "ui/gfx/image/image_unittest_util.h"
#include "ui/views/controls/menu/menu_controller.h"
#include "ui/views/controls/scroll_view.h"
#include "ui/views/controls/separator.h"
#include "chrome/browser/ui/views/page_info/page_info_bubble_view_base.h"
#include "chrome/browser/ui/views/page_info/page_info_view_factory.h"
#include "chrome/browser/ui/views/profiles/avatar_toolbar_button.h"
#include "chrome/browser/ui/tabs/vertical_tab_strip_state.h"
#include "chrome/browser/ui/views/frame/vertical_tab_strip_region_view.h"
#include "chrome/browser/ui/views/tabs/shared/tab_strip_combo_button.h"
#include "chrome/browser/ui/views/tabs/shared/tab_strip_flat_edge_button.h"
#include "chrome/browser/ui/views/toolbar/back_forward_button.h"
#include "chrome/browser/ui/views/toolbar/toolbar_action_view.h"
#include "chrome/browser/ui/views/toolbar/pinned_toolbar_actions_container.h"
#include "third_party/skia/include/core/SkRRect.h"
#include "ui/views/controls/highlight_path_generator.h"
#include "chrome/browser/ui/views/toolbar/pinned_action_toolbar_button.h"
#include "chrome/browser/ui/views/toolbar/reload_button.h"
#include "chrome/browser/ui/views/toolbar/toolbar_button.h"
#include "chrome/browser/ui/views/toolbar/toolbar_ink_drop_util.h"
#include "chrome/browser/ui/views/frame/toolbar_button_provider.h"
#include "chrome/browser/ui/views/toolbar/toolbar_view.h"
#include "chrome/browser/ui/views/location_bar/content_setting_image_view.h"
#include "chrome/browser/ui/views/web_apps/frame_toolbar/web_app_content_settings_container.h"
#include "chrome/common/pref_names.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "components/prefs/pref_service.h"
#include "chrome/test/base/ui_test_utils.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/test_navigation_observer.h"
#include "extensions/common/extension.h"
#include "net/dns/mock_host_resolver.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "compass/browser/prefs/compass_prefs.h"
#include "compass/browser/sidebar/sidebar_node.h"
#include "compass/browser/ui/views/adblock/compass_shield.h"
#include "compass/browser/sidebar/space_model.h"
#include "compass/browser/ui/views/bubble_look.h"
#include "compass/browser/ui/views/command_bar/command_bar.h"
#include "compass/browser/ui/views/frame/content_frame.h"
#include "compass/browser/ui/views/frame/window_frame.h"
#include "compass/browser/ui/views/settings_window/settings_window.h"
#include "compass/browser/dark_mode/dark_mode.h"
#include "compass/browser/ui/views/site_actions/address_actions.h"
#include "compass/browser/ui/views/site_actions/site_actions_view.h"
#include "compass/browser/window_sync/tab_strip_bridge.h"
#include "compass/browser/window_sync/window_features.h"
#include "compass/strings/grit/compass_strings.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/metrics_proto/omnibox_input_type.pb.h"
#include "ui/base/clipboard/clipboard.h"
#include "ui/base/clipboard/test/test_clipboard.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/animation/animation_container.h"
#include "ui/gfx/animation/animation_test_api.h"
#include "ui/events/base_event_utils.h"
#include "ui/events/event.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/bubble/bubble_border.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/button/image_button.h"
#include "ui/views/controls/button/label_button.h"
#include "ui/views/controls/image_view.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/views/view_class_properties.h"
#include "ui/views/test/button_test_api.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/widget/widget.h"
#include "url/gurl.h"

namespace compass {
namespace {

template <typename T>
T* FindDescendant(views::View* root) {
  if (auto* match = views::AsViewClass<T>(root)) {
    return match;
  }
  for (views::View* child : root->children()) {
    if (T* match = FindDescendant<T>(child)) {
      return match;
    }
  }
  return nullptr;
}

// The first button under |root|, or null.
views::Button* FindButton(views::View* root) {
  if (auto* button = views::Button::AsButton(root)) {
    return button;
  }
  for (views::View* child : root->children()) {
    if (views::Button* match = FindButton(child)) {
      return match;
    }
  }
  return nullptr;
}

// A page action bubble, as upstream's derive from LocationBarBubbleDelegateView.
class TestLocationBarBubble : public LocationBarBubbleDelegateView {
 public:
  TestLocationBarBubble(views::View* anchor, content::WebContents* contents)
      : LocationBarBubbleDelegateView(anchor, contents) {}
};

// A bubble built without LocationBarBubbleDelegateView, as upstream's
// extension popups, downloads bubble and others are, and its widget.
struct TestBubble {
  TestBubble(views::View* anchor, views::BubbleBorder::Arrow arrow)
      : delegate(std::make_unique<views::BubbleDialogDelegate>(anchor, arrow)) {
    delegate->SetContentsView(std::make_unique<views::View>());
    // Bubbles go through ChromeViewsDelegate when their widget is created.
    widget = views::BubbleDialogDelegate::CreateBubble(delegate.get());
  }
  ~TestBubble() { widget.reset(); }

  std::unique_ptr<views::BubbleDialogDelegate> delegate;
  std::unique_ptr<views::Widget> widget;
};

views::View* FindByElementId(views::View* root, ui::ElementIdentifier id) {
  if (root->GetProperty(views::kElementIdentifierKey) == id) {
    return root;
  }
  for (views::View* child : root->children()) {
    if (views::View* match = FindByElementId(child, id)) {
      return match;
    }
  }
  return nullptr;
}

// Like base::test::RunUntil(), but lays the window out first each time:
// layout waits for a frame, and an occluded window (a locked screen, say)
// gets none.
bool RunUntilLaidOut(views::View* view, base::FunctionRef<bool()> condition) {
  return base::test::RunUntil([&] {
    view->GetWidget()->LayoutRootViewIfNecessary();
    return condition();
  });
}

void Click(views::Button* button) {
  views::test::ButtonTestApi(button).NotifyClick(ui::MouseEvent(
      ui::EventType::kMousePressed, gfx::Point(), gfx::Point(),
      ui::EventTimeForNow(), ui::EF_LEFT_MOUSE_BUTTON, 0));
}

class SidebarHeaderBrowserTest : public InProcessBrowserTest {
 protected:
  // Motions end as they start. With frames (an unlocked screen), Reset()
  // would end a running motion without stopping its animator, whose next
  // frame then fails a CHECK.
  explicit SidebarHeaderBrowserTest(
      gfx::Animation::RichAnimationRenderMode animation_mode =
          gfx::Animation::RichAnimationRenderMode::FORCE_DISABLED)
      : animation_mode_(
            gfx::AnimationTestApi::SetRichAnimationRenderMode(animation_mode)) {}

  gfx::AnimationTestApi::RenderModeResetter animation_mode_;

  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    host_resolver()->AddRule("*", "127.0.0.1");
    ASSERT_TRUE(embedded_test_server()->Start());
    // The extensions and downloads in their row under the pill, as profiles
    // from before the setting have them. SidebarHeaderSiteActionsBrowserTest
    // puts them in site info.
    browser()->GetProfile()->GetPrefs()->SetBoolean(
        prefs::kToolbarActionsInSiteInfo, ToolbarActionsInSiteInfo());
  }

  virtual bool ToolbarActionsInSiteInfo() const { return false; }

  views::View* browser_view() {
    return BrowserView::GetBrowserViewForBrowser(browser());
  }
  SidebarHeader* header() {
    return FindDescendant<SidebarHeader>(browser_view());
  }
  std::u16string pill_text() {
    return std::u16string(header()->pill_for_testing()->GetText());
  }
  BrowserView* browser_view_impl() {
    return BrowserView::GetBrowserViewForBrowser(browser());
  }
  // The toolbar controls the header takes.
  std::vector<views::View*> toolbar_controls() {
    return {FindByElementId(browser_view(),
                            kToolbarExtensionsContainerElementId),
            FindByElementId(browser_view(),
                            kPinnedToolbarActionsContainerElementId),
            browser_view()->GetViewByID(VIEW_ID_APP_MENU)};
  }
  // Collapses or expands the sidebar at once: the animation runs on the
  // compositor, and an occluded window (a locked screen, say) gets no frames.
  void Collapse(VerticalTabStripRegionView* region, bool collapse) {
    region->RequestCollapse(collapse);
    BrowserAnimationController::From(browser())->Reset(
        TabStripAnimations::kVerticalTabStrip,
        collapse ? TabStripAnimations::kCollapse : TabStripAnimations::kExpand);
  }
};

IN_PROC_BROWSER_TEST_F(SidebarHeaderBrowserTest, ShowsNavButtonsAndPill) {
  ASSERT_TRUE(header());
  views::View* back = header()->back_button_for_testing();
  views::View* forward = header()->forward_button_for_testing();
  views::View* reload = header()->reload_button_for_testing();
  views::View* pill = header()->pill_for_testing();
  ASSERT_TRUE(RunUntilLaidOut(browser_view(), [&] { return !pill->bounds().IsEmpty(); }));

  for (views::View* view : {back, forward, reload, pill}) {
    EXPECT_TRUE(view->GetVisible());
    EXPECT_FALSE(view->bounds().IsEmpty());
  }
  // One row, in order, on the collapse button's line: back, forward and
  // reload; the pill under it, the header's width.
  const int row_center =
      header()->GetCollapseButton()->bounds().CenterPoint().y();
  EXPECT_EQ(back->bounds().CenterPoint().y(), row_center);
  EXPECT_LT(back->bounds().right(), forward->bounds().x());
  EXPECT_LT(forward->bounds().right(), reload->bounds().x());
  EXPECT_EQ(reload->bounds().CenterPoint().y(), row_center);
  // At the default width, with room to spare (window-frame.md, "Width").
  EXPECT_GE(back->GetBoundsInScreen().x() -
                header()->GetCollapseButton()->GetBoundsInScreen().right(),
            12);
  EXPECT_GE(pill->y(), forward->bounds().bottom());
  EXPECT_EQ(pill->x(), 0);
  EXPECT_EQ(pill->bounds().right(), header()->width());
  // Upstream's combo button is unpinned by default.
  EXPECT_TRUE(header()->GetComboButton()->bounds().IsEmpty() ||
              !header()->GetComboButton()->GetVisible());
}

// Tab search and the tab groups menu, pinned before the profile loads (from
// an older Compass, or Chrome), are unpinned as it loads: the combo button
// doesn't show at the sidebar's edge (GitHub #57).
IN_PROC_BROWSER_TEST_F(SidebarHeaderBrowserTest, PRE_NoComboButton) {
  PrefService* prefs = browser()->GetProfile()->GetPrefs();
  prefs->SetBoolean(::prefs::kTabSearchPinnedToTabstrip, true);
  prefs->SetBoolean(::prefs::kEverythingMenuPinnedToTabstrip, true);
}

IN_PROC_BROWSER_TEST_F(SidebarHeaderBrowserTest, NoComboButton) {
  PrefService* prefs = browser()->GetProfile()->GetPrefs();
  EXPECT_FALSE(prefs->GetBoolean(::prefs::kTabSearchPinnedToTabstrip));
  EXPECT_FALSE(prefs->GetBoolean(::prefs::kEverythingMenuPinnedToTabstrip));
  ASSERT_TRUE(RunUntilLaidOut(browser_view(), [&] {
    return header()->GetComboButton()->bounds().IsEmpty() ||
           !header()->GetComboButton()->IsDrawn();
  }));
  auto* combo = views::AsViewClass<TabStripComboButton>(
      header()->GetComboButton());
  ASSERT_TRUE(combo);
  for (views::View* part : {static_cast<views::View*>(combo->start_button()),
                            static_cast<views::View*>(combo->end_button())}) {
    EXPECT_TRUE(!part || !part->GetVisible());
  }
}

// Nor while the profile is open, whatever pins it (GitHub #108).
IN_PROC_BROWSER_TEST_F(SidebarHeaderBrowserTest, NoComboButtonPinnedLater) {
  EXPECT_FALSE(chrome::SupportsCommand(browser(), IDC_TAB_SEARCH_TOGGLE_PIN));
  PrefService* prefs = browser()->GetProfile()->GetPrefs();
  prefs->SetBoolean(::prefs::kTabSearchPinnedToTabstrip, true);
  for (const bool toolbar : {true, false}) {
    prefs->SetBoolean(prefs::kShowToolbar, toolbar);
    header()->InvalidateLayout();
    browser_view()->GetWidget()->LayoutRootViewIfNecessary();
    EXPECT_FALSE(header()->GetComboButton()->IsDrawn());
  }
}

// At the narrowest width (#35), the header's controls stay inside it, apart:
// the top row's buttons shrink to fit, on macOS after the traffic lights.
IN_PROC_BROWSER_TEST_F(SidebarHeaderBrowserTest, FitsAtTheMinimumWidth) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), embedded_test_server()->GetURL("a.test", "/title1.html")));
  auto* region = FindDescendant<VerticalTabStripRegionView>(browser_view());
  ASSERT_TRUE(region);
  region->OnResize(tabs::kVerticalTabStripUncollapsedMinWidth -
                       region->width(),
                   /*done_resizing=*/true);
  views::View* pill = header()->pill_for_testing();
  ASSERT_TRUE(RunUntilLaidOut(browser_view(), [&] {
    return region->width() == tabs::kVerticalTabStripUncollapsedMinWidth &&
           !pill->bounds().IsEmpty();
  }));
  // The address needs the room: Copy Link stays in site info, and Compass
  // Shield's switch in page info.
  EXPECT_FALSE(header()->copy_link_button_for_testing()->GetVisible());
  EXPECT_FALSE(header()->shield_button_for_testing()->GetVisible());
  // Reload fits in the row only without the traffic lights.
#if BUILDFLAG(IS_MAC)
  EXPECT_FALSE(header()->reload_button_for_testing()->GetVisible());
#else
  EXPECT_TRUE(header()->reload_button_for_testing()->GetVisible());
#endif
  // The trailing column overhangs the header's edge by the rest of its
  // buttons' hover (CalculateProposedLayout()). Off macOS the top row is
  // upstream's, 2 less tall than the buttons.
  gfx::Rect allowed = header()->GetLocalBounds();
  allowed.Inset(gfx::Insets::TLBR(0, 0, 0, -2));
#if !BUILDFLAG(IS_MAC)
  allowed.Inset(gfx::Insets::TLBR(-1, 0, 0, 0));
#endif
  std::vector<views::View*> shown;
  views::View* app_menu = browser_view()->GetViewByID(VIEW_ID_APP_MENU);
  for (views::View* child : header()->children()) {
    // The app menu's is over the page, by the spaces.
    if (child->GetVisible() && !child->bounds().IsEmpty() &&
        !child->Contains(app_menu)) {
      EXPECT_TRUE(allowed.Contains(child->bounds()))
          << child->GetClassName() << " " << child->bounds().ToString()
          << " in " << header()->GetLocalBounds().ToString();
      shown.push_back(child);
    }
  }
  for (size_t i = 0; i < shown.size(); ++i) {
    for (size_t j = i + 1; j < shown.size(); ++j) {
      // The pill's own buttons are drawn over it.
      if (shown[i] == pill || shown[j] == pill) {
        continue;
      }
      EXPECT_FALSE(shown[i]->bounds().Intersects(shown[j]->bounds()))
          << shown[i]->GetClassName() << " " << shown[i]->bounds().ToString()
          << " and " << shown[j]->GetClassName() << " "
          << shown[j]->bounds().ToString();
    }
  }
  // The pill keeps room for some of the address.
  EXPECT_GE(pill->GetContentsBounds().width(), 40);
}

// As the sidebar narrows, the top row's buttons shrink instead of wrapping:
// one line, in order, apart, their icons whole, and back at their full size
// when there's room again.
IN_PROC_BROWSER_TEST_F(SidebarHeaderBrowserTest, TopRowShrinksInsteadOfWrapping) {
  auto* region = FindDescendant<VerticalTabStripRegionView>(browser_view());
  ASSERT_TRUE(region);
  views::View* collapse = header()->GetCollapseButton();
  views::View* back = header()->back_button_for_testing();
  views::View* forward = header()->forward_button_for_testing();
  views::View* reload = header()->reload_button_for_testing();
  const int full_width = back->width();
  int last_width = full_width;
  for (int width : {280, 260, 240, 220, 200, 180, 172, 160,
                    tabs::kVerticalTabStripUncollapsedMinWidth, 280}) {
    SCOPED_TRACE(width);
    region->OnResize(width - region->width(), /*done_resizing=*/true);
    ASSERT_TRUE(RunUntilLaidOut(browser_view(),
                                [&] { return region->width() == width; }));
    std::vector<views::View*> row = {collapse, back, forward};
    if (reload->GetVisible()) {
      row.push_back(reload);
    }
#if BUILDFLAG(IS_MAC)
    EXPECT_EQ(reload->GetVisible(), width >= 172);
#endif
    int right = 0;
    for (views::View* view : row) {
      EXPECT_EQ(view->bounds().CenterPoint().y(),
                collapse->bounds().CenterPoint().y());
      EXPECT_GE(view->x(), right);
      EXPECT_GE(view->width(), 19);
      right = view->bounds().right();
      auto* icon = FindDescendant<views::ImageView>(view);
      ASSERT_TRUE(icon);
      const gfx::Rect image = icon->GetBoundsInScreen();
      EXPECT_GE(image.width(), 16);
      EXPECT_TRUE(view->GetBoundsInScreen().Contains(image))
          << view->GetClassName() << " " << view->bounds().ToString() << " "
          << image.ToString();
      EXPECT_NEAR(image.CenterPoint().x(),
                  view->GetBoundsInScreen().CenterPoint().x(), 1);
      // Not squeezed: drawn at its own size.
      const std::optional<ui::ImageModel> model =
          views::AsViewClass<views::LabelButton>(view)->GetImageModel(
              views::Button::STATE_NORMAL);
      ASSERT_TRUE(model && model->IsVectorIcon());
      EXPECT_EQ(model->GetVectorIcon().icon_size(), image.width());
    }
    EXPECT_LE(right, header()->width() + 2);
    EXPECT_GE(header()->pill_for_testing()->y(), back->bounds().bottom());
    if (reload->GetVisible() && width != 280) {
      EXPECT_LE(back->width(), last_width);
    }
    last_width = back->width();
  }
  EXPECT_EQ(back->width(), full_width);
}

#if BUILDFLAG(IS_MAC)
// The top row and the traffic lights are centered on one line: macOS centers
// the lights in the title bar height the window reports.
IN_PROC_BROWSER_TEST_F(SidebarHeaderBrowserTest, RowLinesUpWithTrafficLights) {
  ASSERT_TRUE(header());
  views::View* collapse = header()->GetCollapseButton();
  views::View* back = header()->back_button_for_testing();
  ASSERT_TRUE(RunUntilLaidOut(browser_view(),
                              [&] { return !back->bounds().IsEmpty(); }));
  for (views::View* view : {collapse, back}) {
    gfx::Point center = view->GetLocalBounds().CenterPoint();
    views::View::ConvertPointToWidget(view, &center);
    EXPECT_EQ(center.y(), kCaptionButtonsCenterY);
  }
  EXPECT_EQ(GetWindowTitlebarHeight(browser_view()),
            2 * kCaptionButtonsCenterY);
  EXPECT_GE(header()->pill_for_testing()->y(), back->bounds().bottom());
}
#endif  // BUILDFLAG(IS_MAC)

IN_PROC_BROWSER_TEST_F(SidebarHeaderBrowserTest, BackAndForward) {
  const GURL first = embedded_test_server()->GetURL("/title1.html");
  const GURL second = embedded_test_server()->GetURL("/title2.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), first));
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), second));
  views::Button* back = header()->back_button_for_testing();
  views::Button* forward = header()->forward_button_for_testing();
  EXPECT_TRUE(back->GetEnabled());
  EXPECT_FALSE(forward->GetEnabled());

  content::WebContents* contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  content::TestNavigationObserver back_observer(contents);
  Click(back);
  back_observer.Wait();
  EXPECT_EQ(contents->GetLastCommittedURL(), first);
  EXPECT_TRUE(RunUntilLaidOut(browser_view(), [&] { return forward->GetEnabled(); }));

  content::TestNavigationObserver forward_observer(contents);
  Click(forward);
  forward_observer.Wait();
  EXPECT_EQ(contents->GetLastCommittedURL(), second);
}

IN_PROC_BROWSER_TEST_F(SidebarHeaderBrowserTest, PillFollowsTheActiveTab) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), embedded_test_server()->GetURL("www.a.test", "/title1.html")));
  EXPECT_EQ(pill_text(), u"a.test");

  ASSERT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
      browser(), GURL("about:blank"), WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));
  EXPECT_EQ(pill_text(), u"Search or enter URL");

  browser()->tab_strip_model()->ActivateTabAt(0);
  EXPECT_EQ(pill_text(), u"a.test");
}

IN_PROC_BROWSER_TEST_F(SidebarHeaderBrowserTest, PillOpensTheCommandBar) {
  const GURL url = embedded_test_server()->GetURL("/title1.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
  CommandBar* bar = CommandBar::From(browser());
  ASSERT_TRUE(bar);

  Click(header()->pill_for_testing());

  ASSERT_TRUE(RunUntilLaidOut(browser_view(), [&] { return bar->IsShowing(); }));
  EXPECT_EQ(content::EvalJs(bar->web_contents_for_testing(), R"(
      document.querySelector('compass-command-bar-app').shadowRoot
          .querySelector('#input').value)"),
            url.spec());
}

// compass://x loads chrome://x. Once it commits the tab's URL is the
// chrome:// one (upstream checks it), and the pill and Copy URL say
// compass://. The omnibox takes a typed compass:// URL as a URL.
IN_PROC_BROWSER_TEST_F(SidebarHeaderBrowserTest,
                       CompassSchemeOpensChromePages) {
  // Not the user's clipboard.
  ui::TestClipboard::CreateForCurrentThread();

  ASSERT_TRUE(
      ui_test_utils::NavigateToURL(browser(), GURL("compass://version/")));
  content::WebContents* contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  EXPECT_EQ(contents->GetLastCommittedURL(), GURL("chrome://version/"));
  EXPECT_EQ(contents->GetVisibleURL(), GURL("chrome://version/"));
  EXPECT_EQ(pill_text(), u"compass://version/");

  chrome::ExecuteCommand(browser(), IDC_COPY_URL);
  std::u16string copied;
  ui::Clipboard::GetForCurrentThread()->ReadText(
      ui::ClipboardBuffer::kCopyPaste, std::nullopt,
      base::BindLambdaForTesting(
          [&](std::u16string result) { copied = std::move(result); }));
  EXPECT_EQ(copied, u"compass://version/");

  EXPECT_EQ(ChromeAutocompleteSchemeClassifier(browser()->GetProfile())
                .GetInputTypeForScheme("compass"),
            metrics::OmniboxInputType::URL);

  // A typed compass://newtab still gets upstream's new tab page rewrite.
  ASSERT_TRUE(
      ui_test_utils::NavigateToURL(browser(), GURL("compass://newtab/")));
  EXPECT_FALSE(contents->GetVisibleURL().SchemeIs("compass"));
  EXPECT_EQ(pill_text(), u"Search or enter URL");

  ui::Clipboard::DestroyClipboardForCurrentThread();
}

// Web pages can't reach chrome:// pages through compass://: compass is a
// handled scheme, so a renderer may not request it (link or window.open).
IN_PROC_BROWSER_TEST_F(SidebarHeaderBrowserTest,
                       WebPagesCantOpenCompassURLs) {
  const GURL page = embedded_test_server()->GetURL("a.test", "/title1.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), page));
  content::WebContents* contents =
      browser()->tab_strip_model()->GetActiveWebContents();

  ui_test_utils::TabAddedWaiter tab_added(browser());
  ASSERT_TRUE(content::ExecJs(contents, "window.open('compass://version/')"));
  content::WebContents* popup = tab_added.Wait();
  ASSERT_TRUE(content::WaitForLoadStop(popup));
  EXPECT_FALSE(popup->GetLastCommittedURL().SchemeIs("chrome"));
  EXPECT_FALSE(popup->GetVisibleURL().SchemeIs("chrome"));

  ASSERT_TRUE(content::ExecJs(contents, "location.href = 'compass://version/'"));
  ASSERT_TRUE(content::WaitForLoadStop(contents));
  EXPECT_FALSE(contents->GetLastCommittedURL().SchemeIs("chrome"));
  EXPECT_FALSE(contents->GetVisibleURL().SchemeIs("chrome"));
}

IN_PROC_BROWSER_TEST_F(SidebarHeaderBrowserTest, CollapsingHidesTheHeader) {
  auto* region = FindDescendant<VerticalTabStripRegionView>(browser_view());
  ASSERT_TRUE(region);
  views::View* pill = header()->pill_for_testing();
  ASSERT_TRUE(RunUntilLaidOut(browser_view(), [&] { return pill->GetVisible(); }));

  // Collapsed, the region hides the whole header.
  Collapse(region, true);
  EXPECT_TRUE(RunUntilLaidOut(browser_view(), [&] {
    return !header()->GetVisible() &&
           !header()->back_button_for_testing()->IsDrawn();
  }));

  Collapse(region, false);
  EXPECT_TRUE(RunUntilLaidOut(browser_view(), [&] { return pill->IsDrawn(); }));
}

// The collapse button says what it does to the sidebar, with the shortcut
// that does it: Compass's, then the user's.
IN_PROC_BROWSER_TEST_F(SidebarHeaderBrowserTest, CollapseButtonTooltip) {
  views::View* button = header()->collapse_button_for_testing();
  ASSERT_TRUE(button);
  auto with_keys = [](std::u16string text, ui::KeyboardCode key,
                      int modifiers) {
    return text + u" (" + ui::Accelerator(key, modifiers).GetShortcutText() +
           u")";
  };
  auto tooltip = [&] {
    return button->GetRenderedTooltipText(gfx::Point());
  };
  EXPECT_EQ(tooltip(), with_keys(u"Collapse sidebar", ui::VKEY_S,
                                 ui::EF_PLATFORM_ACCELERATOR));
  // Read out as shown.
  EXPECT_EQ(button->GetViewAccessibility().GetCachedName(), tooltip());

  ShortcutSettings& settings = ShortcutSettings::Get();
  settings.SetCustom(
      "toggle-sidebar",
      ui::Accelerator(ui::VKEY_K,
                      ui::EF_SHIFT_DOWN | ui::EF_PLATFORM_ACCELERATOR));
  EXPECT_EQ(tooltip(),
            with_keys(u"Collapse sidebar", ui::VKEY_K,
                      ui::EF_SHIFT_DOWN | ui::EF_PLATFORM_ACCELERATOR));
  // No shortcut.
  settings.SetCustom("toggle-sidebar", ui::Accelerator());
  EXPECT_EQ(tooltip(), u"Collapse sidebar");
  settings.SetCustom("toggle-sidebar", std::nullopt);

  chrome::ExecuteCommand(browser(), IDC_TOGGLE_VERTICAL_TABS_COLLAPSE);
  EXPECT_EQ(tooltip(), with_keys(u"Expand sidebar", ui::VKEY_S,
                                 ui::EF_PLATFORM_ACCELERATOR));
  chrome::ExecuteCommand(browser(), IDC_TOGGLE_VERTICAL_TABS_COLLAPSE);
  EXPECT_EQ(tooltip(), with_keys(u"Collapse sidebar", ui::VKEY_S,
                                 ui::EF_PLATFORM_ACCELERATOR));
}

IN_PROC_BROWSER_TEST_F(SidebarHeaderBrowserTest, HoldsTheToolbarControls) {
  ToolbarView* toolbar = browser_view_impl()->toolbar();
  EXPECT_FALSE(browser_view_impl()->IsToolbarVisible());
  ASSERT_TRUE(RunUntilLaidOut(browser_view(), [&] { return !toolbar->GetVisible(); }));
  EXPECT_EQ(toolbar->height(), 0);

  views::View* app_menu = browser_view()->GetViewByID(VIEW_ID_APP_MENU);
  ASSERT_TRUE(app_menu);
  ASSERT_TRUE(RunUntilLaidOut(browser_view(), [&] { return app_menu->IsDrawn(); }));
  for (views::View* view : toolbar_controls()) {
    ASSERT_TRUE(view);
    EXPECT_TRUE(header()->Contains(view));
    EXPECT_FALSE(toolbar->Contains(view));
  }
  // A container upstream hides leaves no gap.
  for (views::View* view : toolbar_controls()) {
    if (!view->GetVisible()) {
      EXPECT_TRUE(!view->parent()->GetVisible() ||
                  view->parent()->bounds().IsEmpty());
    }
  }
  // Under the header, by the spaces (CompassSidebarBrowserTest.AppMenu*).
  views::View* pill = header()->pill_for_testing();
  EXPECT_TRUE(RunUntilLaidOut(browser_view(), [&] {
    return app_menu->GetBoundsInScreen().y() >
           header()->GetBoundsInScreen().bottom();
  }));
  // The extensions and pinned actions in a row under the pill, however wide
  // the sidebar is.
  for (views::View* view : {toolbar_controls()[0], toolbar_controls()[1]}) {
    if (view->IsDrawn()) {
      EXPECT_GE(view->GetBoundsInScreen().y(),
                pill->GetBoundsInScreen().bottom());
    }
  }
  // No divider after the pinned actions: it takes no room.
  views::View* divider = FindByElementId(
      browser_view(), kPinnedToolbarActionsContainerDividerElementId);
  ASSERT_TRUE(divider);
  EXPECT_TRUE(divider->GetPreferredSize().IsEmpty());
  EXPECT_EQ(*divider->GetProperty(views::kMarginsKey), gfx::Insets());
  // Bubbles that ask for the app menu anchor in the sidebar.
  EXPECT_EQ(browser_view_impl()
                ->toolbar_button_provider()
                ->GetAppMenuControl()
                ->GetAnchor()
                .GetIfView(),
            app_menu);
}

// "Compact toolbar" (#50): 36 DIP instead of 46 (at least the window's
// buttons' height when they're in it), its buttons and address field 28; and "Toolbar color" Page makes the address field a veil over the
// page's color.
IN_PROC_BROWSER_TEST_F(SidebarHeaderBrowserTest, CompactToolbarAndColor) {
  PrefService* prefs = browser()->GetProfile()->GetPrefs();
  prefs->SetBoolean(prefs::kShowToolbar, true);
  ToolbarView* toolbar =
      BrowserView::GetBrowserViewForBrowser(browser())->toolbar();
  ASSERT_TRUE(
      RunUntilLaidOut(browser_view(), [&] { return toolbar->IsDrawn(); }));
  const int normal = toolbar->height();
  EXPECT_EQ(normal, 46);

  prefs->SetBoolean(prefs::kCompactToolbar, true);
  ASSERT_TRUE(RunUntilLaidOut(browser_view(),
                              [&] { return toolbar->height() < normal; }));
  // 36, or as tall as the window's buttons when they're in it (macOS, the
  // sidebar collapsed).
  EXPECT_EQ(toolbar->GetPreferredSize().height(), 36);
  EXPECT_LE(toolbar->height(), 38);
  EXPECT_EQ(toolbar->location_bar_view()->height(), 28);
  EXPECT_EQ(toolbar->reload_button()->height(), 28);

  const std::optional<SkColor> space =
      GetToolbarLocationBarColor(toolbar->location_bar_view());
  ASSERT_TRUE(space);
  EXPECT_EQ(SkColorGetA(*space), SK_AlphaOPAQUE);
  prefs->SetInteger(prefs::kToolbarColor, 1);
  const std::optional<SkColor> page =
      GetToolbarLocationBarColor(toolbar->location_bar_view());
  ASSERT_TRUE(page);
  EXPECT_LT(SkColorGetA(*page), SK_AlphaOPAQUE);

  prefs->SetBoolean(prefs::kCompactToolbar, false);
  ASSERT_TRUE(RunUntilLaidOut(browser_view(),
                              [&] { return toolbar->height() == normal; }));
}

// "Show only the site's name" and "Center the address", in the toolbar: both
// off by default.
IN_PROC_BROWSER_TEST_F(SidebarHeaderBrowserTest, SiteNameOnlyAndCentered) {
  PrefService* prefs = browser()->GetProfile()->GetPrefs();
  prefs->SetBoolean(prefs::kShowToolbar, true);
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), embedded_test_server()->GetURL("a.test", "/title1.html")));
  LocationBarView* location_bar =
      BrowserView::GetBrowserViewForBrowser(browser())
          ->toolbar()
          ->location_bar_view();
  OmniboxViewViews* field = location_bar->omnibox_view();
  ASSERT_TRUE(
      RunUntilLaidOut(browser_view(), [&] { return field->IsDrawn(); }));
  const std::u16string host = base::UTF8ToUTF16(
      net::HostPortPair::FromURL(
          embedded_test_server()->GetURL("a.test", "/title1.html"))
          .ToString());
  EXPECT_EQ(field->GetText(), host + u"/title1.html");
  EXPECT_NE(field->GetHorizontalAlignment(), gfx::ALIGN_CENTER);

  prefs->SetBoolean(prefs::kToolbarSiteNameOnly, true);
  EXPECT_EQ(field->GetText(), host);
  prefs->SetBoolean(prefs::kToolbarCenterAddress, true);
  ASSERT_TRUE(RunUntilLaidOut(browser_view(), [&] {
    return field->GetHorizontalAlignment() == gfx::ALIGN_CENTER;
  }));
  EXPECT_NEAR(field->bounds().CenterPoint().x(), location_bar->width() / 2, 1);

  // Too long to fit in the middle, it takes all the room, from its start.
  prefs->SetBoolean(prefs::kToolbarSiteNameOnly, false);
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), embedded_test_server()->GetURL(
                     "a.test", "/title1.html?" + std::string(600, 'a'))));
  EXPECT_TRUE(RunUntilLaidOut(browser_view(), [&] {
    return field->GetHorizontalAlignment() != gfx::ALIGN_CENTER;
  }));

  // Without the toolbar's look there's nothing to change.
  prefs->SetBoolean(prefs::kToolbarSiteNameOnly, true);
  prefs->SetBoolean(prefs::kShowToolbar, false);
  EXPECT_FALSE(
      ShowsOnlySiteName(browser()->tab_strip_model()->GetActiveWebContents()));
}

// "Toolbar color" Page: the theme color, unless it can't be read under the
// toolbar's icons and the page's background can (#62).
IN_PROC_BROWSER_TEST_F(SidebarHeaderBrowserTest, PageToolbarColor) {
  constexpr SkColor kDarkIcons = SkColorSetRGB(0x20, 0x20, 0x20);
  constexpr SkColor kGitHub = SkColorSetRGB(0x1E, 0x23, 0x27);
  constexpr SkColor kPaleBlue = SkColorSetRGB(0xDD, 0xEE, 0xFF);
  // A light page with a dark theme color, as GitHub and Reddit.
  EXPECT_EQ(PickPageToolbarColor(kGitHub, SK_ColorWHITE, kDarkIcons),
            SK_ColorWHITE);
  // Under light icons the dark theme color is fine.
  EXPECT_EQ(PickPageToolbarColor(kGitHub, SK_ColorBLACK, SK_ColorWHITE),
            kGitHub);
  EXPECT_EQ(PickPageToolbarColor(kPaleBlue, SK_ColorWHITE, kDarkIcons),
            kPaleBlue);
  EXPECT_EQ(PickPageToolbarColor(std::nullopt, kPaleBlue, kDarkIcons),
            kPaleBlue);
  // Neither is readable: the theme color, made so.
  const std::optional<SkColor> blended =
      PickPageToolbarColor(kGitHub, SK_ColorBLACK, kDarkIcons);
  ASSERT_TRUE(blended);
  EXPECT_GE(color_utils::GetContrastRatio(*blended, kDarkIcons), 4.5f);
  EXPECT_FALSE(PickPageToolbarColor(std::nullopt, std::nullopt, kDarkIcons));
}

// "Show the toolbar" (prefs::kShowToolbar): the toolbar keeps its controls
// across the top beside the sidebar, the header only its top row, and
// Ctrl+L focuses the address field instead of opening the command bar.
// Turning it off takes them back.
// The toolbar spans the card (no room kept for caption buttons beside or
// above it), and collapsed, the sidebar comes back from a button at its
// start, after the caption buttons if they're beside it (macOS).
IN_PROC_BROWSER_TEST_F(SidebarHeaderBrowserTest, ToolbarSpansTheCard) {
  ToolbarView* toolbar = browser_view_impl()->toolbar();
  browser()->GetProfile()->GetPrefs()->SetBoolean(prefs::kShowToolbar, true);
  ASSERT_TRUE(RunUntilLaidOut(browser_view(), [&] {
    return toolbar->IsDrawn() && toolbar->height() > 0;
  }));
  views::View* card = browser_view_impl()->multi_contents_view();
  auto check_spans = [&] {
    ASSERT_TRUE(RunUntilLaidOut(browser_view(), [&] {
      return toolbar->GetBoundsInScreen().x() ==
                 card->GetBoundsInScreen().x() &&
             toolbar->GetBoundsInScreen().right() ==
                 card->GetBoundsInScreen().right();
    })) << toolbar->GetBoundsInScreen().ToString() << " "
        << card->GetBoundsInScreen().ToString();
  };
  check_spans();
  views::LabelButton* expand = header()->toolbar_expand_button_for_testing();
  ASSERT_TRUE(expand);
  EXPECT_FALSE(expand->IsDrawn());

  auto* region = FindDescendant<VerticalTabStripRegionView>(browser_view());
  ASSERT_TRUE(region);
  Collapse(region, true);
  check_spans();
  ASSERT_TRUE(RunUntilLaidOut(browser_view(), [&] {
    return expand->IsDrawn() && !expand->size().IsEmpty();
  }));
  // Before back, clear of the caption buttons.
  views::View* back =
      browser_view_impl()->toolbar_button_provider()->GetBackButton();
  EXPECT_LT(expand->GetBoundsInScreen().x(), back->GetBoundsInScreen().x());
  EXPECT_FALSE(expand->GetTooltipText().empty());
  // Where the sidebar's collapse button is: the same button, in place.
  const gfx::Point expand_center = expand->GetBoundsInScreen().CenterPoint();
#if BUILDFLAG(IS_MAC)
  // The traffic lights, moved clear of the card's edge, and room for them.
  const int shift = compass::GetCaptionButtonsShift(browser_view());
  EXPECT_GT(shift, 0);
  EXPECT_GT(expand->GetBoundsInScreen().x() -
                browser_view()->GetWidget()->GetWindowBoundsInScreen().x(),
            compass::GetSystemCaptionButtonsInset() + shift + 54);
  EXPECT_EQ(compass::GetCaptionButtonBoundsForTesting(browser_view()->GetWidget()).x(),
            compass::GetSystemCaptionButtonsInset() + shift);
#endif

  views::test::ButtonTestApi(expand).NotifyClick(ui::MouseEvent(
      ui::EventType::kMousePressed, gfx::Point(), gfx::Point(),
      base::TimeTicks::Now(), 0, 0));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return !tabs::VerticalTabStripStateController::From(browser())
                ->IsCollapsed();
  }));
  BrowserAnimationController::From(browser())->Reset(
      TabStripAnimations::kVerticalTabStrip, TabStripAnimations::kExpand);
  ASSERT_TRUE(RunUntilLaidOut(browser_view(), [&] {
    return !expand->IsDrawn();
  }));
  EXPECT_EQ(compass::GetToolbarLeadingInset(toolbar), 0);
#if BUILDFLAG(IS_MAC)
  EXPECT_EQ(header()->collapse_button_for_testing()
                ->GetBoundsInScreen()
                .CenterPoint()
                .ToString(),
            expand_center.ToString());
  // Padded still, open or not, with the header's row after them.
  EXPECT_EQ(compass::GetCaptionButtonsShift(browser_view()), shift);
  EXPECT_EQ(compass::GetCaptionButtonBoundsForTesting(browser_view()->GetWidget()).x(),
            compass::GetSystemCaptionButtonsInset() + shift);
  views::View* collapse = header()->collapse_button_for_testing();
  EXPECT_GT(collapse->GetBoundsInScreen().x() -
                browser_view()->GetWidget()->GetWindowBoundsInScreen().x(),
            compass::GetSystemCaptionButtonsInset() + shift + 54);
#endif

  // Collapsed again, after expanding: in place still, clear of the caption
  // buttons, and back after it.
  Collapse(region, true);
  ASSERT_TRUE(RunUntilLaidOut(browser_view(), [&] {
    return expand->IsDrawn() && !expand->size().IsEmpty();
  }));
  EXPECT_EQ(expand->GetBoundsInScreen().CenterPoint().ToString(),
            expand_center.ToString());
  EXPECT_GE(back->GetBoundsInScreen().x(), expand->GetBoundsInScreen().right());
#if BUILDFLAG(IS_MAC)
  EXPECT_GT(expand->GetBoundsInScreen().x() -
                browser_view()->GetWidget()->GetWindowBoundsInScreen().x(),
            compass::GetSystemCaptionButtonsInset() + shift + 54);
#endif
}

IN_PROC_BROWSER_TEST_F(SidebarHeaderBrowserTest, ShowToolbar) {
  ToolbarView* toolbar = browser_view_impl()->toolbar();
  PrefService* prefs = browser()->GetProfile()->GetPrefs();
  ASSERT_TRUE(RunUntilLaidOut(browser_view(),
                              [&] { return header()->HoldsToolbarControls(); }));
  const int full_height = header()->height();

  prefs->SetBoolean(prefs::kShowToolbar, true);
  EXPECT_FALSE(header()->HoldsToolbarControls());
  EXPECT_TRUE(browser_view_impl()->IsToolbarVisible());
  ASSERT_TRUE(RunUntilLaidOut(browser_view(), [&] {
    return toolbar->IsDrawn() && toolbar->height() > 0;
  }));
  for (views::View* view : toolbar_controls()) {
    ASSERT_TRUE(view);
    EXPECT_TRUE(toolbar->Contains(view));
    EXPECT_FALSE(header()->Contains(view));
  }
  EXPECT_TRUE(browser_view()->GetViewByID(VIEW_ID_APP_MENU)->IsDrawn());
  // Only upstream's row: no back, forward, reload or pill.
  EXPECT_FALSE(header()->back_button_for_testing()->IsDrawn());
  EXPECT_FALSE(header()->pill_for_testing()->IsDrawn());
  EXPECT_LT(header()->height(), full_height);
  // The toolbar is beside the sidebar, not over it.
  EXPECT_GE(toolbar->GetBoundsInScreen().x(),
            header()->GetBoundsInScreen().right());
  // Compass's look: no profile button, the header's rounded hovers, and the
  // sidebar's row level with the toolbar.
  EXPECT_TRUE(header()->StylesToolbar());
  if (views::View* avatar = toolbar->avatar_toolbar_button()) {
    EXPECT_FALSE(avatar->GetVisible());
  }
  EXPECT_EQ(compass::GetSidebarHeaderButtonCornerRadius(browser_view_impl()->toolbar_button_provider()->GetBackButton()),
            8);
  // Pinned actions (downloads) too: rounded rectangles, not circles.
  for (views::View* button : toolbar_controls()[1]->children()) {
    if (!views::IsViewClass<PinnedActionToolbarButton>(button) ||
        !button->GetVisible() || button->size().IsEmpty()) {
      continue;
    }
    SkRRect rrect;
    views::HighlightPathGenerator* generator =
        button->GetProperty(views::kHighlightPathGeneratorKey);
    ASSERT_TRUE(generator);
    ASSERT_TRUE(generator->GetHighlightPath(button).isRRect(&rrect));
    EXPECT_EQ(rrect.getSimpleRadii().x(), 8) << rrect.width();
  }
  views::View* collapse = header()->children().front();
  EXPECT_NEAR(collapse->GetBoundsInScreen().CenterPoint().y(),
              toolbar->GetBoundsInScreen().CenterPoint().y(), 1);

  // Page info from the toolbar's site button fits its cards: none is cut
  // off (compass::InstallPageInfoLook() sizes it again).
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), embedded_test_server()->GetURL("a.test", "/title1.html")));
  LocationIconView* site_chip =
      browser_view_impl()->GetLocationBarView()->location_icon_view();
  ASSERT_TRUE(
      RunUntilLaidOut(browser_view(), [&] { return site_chip->IsDrawn(); }));
  Click(site_chip);
  content::WebContents* contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(RunUntilLaidOut(browser_view(), [&] {
    return PageInfoBubbleViewBase::GetPageInfoBubbleForTesting(contents);
  }));
  views::BubbleDialogDelegateView* page_info =
      PageInfoBubbleViewBase::GetPageInfoBubbleForTesting(contents);
  EXPECT_TRUE(RunUntilLaidOut(browser_view(), [&] {
    return page_info->height() >= page_info->GetPreferredSize().height();
  })) << page_info->height() << " < "
      << page_info->GetPreferredSize().height();
  // Its rows have the same padding on every side, and a card of one row
  // (the connection, Site settings) is that row, so its hover fills it.
  int rows = 0;
  std::vector<views::View*> pending = {page_info};
  while (!pending.empty()) {
    views::View* view = pending.back();
    pending.pop_back();
    for (views::View* child : view->children()) {
      pending.push_back(child);
    }
    if (!views::IsViewClass<RichHoverButton>(view) || !view->GetVisible()) {
      continue;
    }
    ++rows;
    const gfx::Insets insets = view->GetInsets();
    EXPECT_EQ(insets.top(), insets.left()) << insets.ToString();
    EXPECT_EQ(insets.top(), insets.bottom()) << insets.ToString();
    EXPECT_EQ(insets.left(), insets.right()) << insets.ToString();
    if (view->parent()->GetBackground() &&
        view->parent()->children().size() == 1) {
      EXPECT_EQ(view->bounds(), view->parent()->GetLocalBounds());
    }
    // Its trailing icon (Site settings' "open in new") fits the 16 wide
    // column upstream gives it, whole.
    const ui::ImageModel action =
        views::AsViewClass<RichHoverButton>(view)->GetActionIcon();
    if (action.IsVectorIcon()) {
      EXPECT_LE(action.GetVectorIcon().icon_size(), 16);
    }
  }
  EXPECT_GE(rows, 2);
  page_info->GetWidget()->CloseNow();

  // Ctrl+L, and a press on the address field, open the command bar over the
  // field, at its width; New Tab, centered.
  CommandBar* bar = CommandBar::From(browser());
  ASSERT_TRUE(bar);
  LocationBarView* location_bar = browser_view_impl()->GetLocationBarView();
  const gfx::Rect field = location_bar->GetBoundsInScreen();
  auto expect_over_field = [&] {
    ASSERT_TRUE(base::test::RunUntil([&] { return bar->IsShowing(); }));
    EXPECT_EQ(bar->GetAddressFieldBounds(), field);
    EXPECT_TRUE(base::test::RunUntil([&] {
      return content::EvalJs(bar->web_contents_for_testing(),
                             "document.body.getBoundingClientRect().width")
                 .ExtractDouble() == field.width();
    }));
    bar->Close();
    ASSERT_TRUE(base::test::RunUntil([&] { return !bar->IsShowing(); }));
  };
  // The field itself never takes focus, so upstream's suggestions never
  // open over the bar.
  EXPECT_FALSE(location_bar->omnibox_view()->IsFocusable());
  chrome::ExecuteCommand(browser(), IDC_FOCUS_LOCATION);
  expect_over_field();
  EXPECT_FALSE(location_bar->omnibox_view()->HasFocus());
  // As a press on it: the field, not a button.
  EXPECT_TRUE(location_bar->omnibox_view()->OnMousePressed(ui::MouseEvent(
      ui::EventType::kMousePressed, gfx::Point(4, 4), gfx::Point(4, 4),
      ui::EventTimeForNow(), ui::EF_LEFT_MOUSE_BUTTON,
      ui::EF_LEFT_MOUSE_BUTTON)));
  // Its release asks upstream for no suggestions (they opened over the bar
  // on an empty field).
  location_bar->omnibox_view()->OnMouseReleased(ui::MouseEvent(
      ui::EventType::kMouseReleased, gfx::Point(4, 4), gfx::Point(4, 4),
      ui::EventTimeForNow(), ui::EF_LEFT_MOUSE_BUTTON,
      ui::EF_LEFT_MOUSE_BUTTON));
  EXPECT_FALSE(location_bar->GetOmniboxController()->IsPopupOpen());
  expect_over_field();
  chrome::ExecuteCommand(browser(), IDC_NEW_TAB);
  ASSERT_TRUE(base::test::RunUntil([&] { return bar->IsShowing(); }));
  EXPECT_TRUE(bar->GetAddressFieldBounds().IsEmpty());
  bar->Close();
  ASSERT_TRUE(base::test::RunUntil([&] { return !bar->IsShowing(); }));

  prefs->SetBoolean(prefs::kShowToolbar, false);
  EXPECT_TRUE(header()->HoldsToolbarControls());
  EXPECT_FALSE(header()->StylesToolbar());
  EXPECT_FALSE(browser_view_impl()->IsToolbarVisible());
  ASSERT_TRUE(RunUntilLaidOut(browser_view(),
                              [&] { return !toolbar->GetVisible(); }));
  for (views::View* view : toolbar_controls()) {
    EXPECT_TRUE(header()->Contains(view));
  }
  ASSERT_TRUE(RunUntilLaidOut(browser_view(), [&] {
    return header()->pill_for_testing()->IsDrawn();
  }));
  EXPECT_TRUE(RunUntilLaidOut(
      browser_view(), [&] { return header()->height() == full_height; }))
      << "height " << header()->height() << ", was " << full_height;
#if BUILDFLAG(IS_MAC)
  // The traffic lights back on the header's row, at the system's spot.
  ASSERT_TRUE(base::test::RunUntil([&] {
    const gfx::Rect lights = compass::GetCaptionButtonBoundsForTesting(
        browser_view()->GetWidget());
    return lights.x() == compass::GetSystemCaptionButtonsInset() &&
           std::abs(lights.CenterPoint().y() - compass::kCaptionButtonsCenterY) <= 1;
  })) << compass::GetCaptionButtonBoundsForTesting(browser_view()->GetWidget())
             .ToString();
#endif
}

// "Show the toolbar" on at startup: the toolbar is styled while the window
// is still being built, the address field included (its site button's
// corners, and it never takes focus).
IN_PROC_BROWSER_TEST_F(SidebarHeaderBrowserTest, PRE_ShowToolbarAtStartup) {
  browser()->GetProfile()->GetPrefs()->SetBoolean(prefs::kShowToolbar, true);
}

IN_PROC_BROWSER_TEST_F(SidebarHeaderBrowserTest, ShowToolbarAtStartup) {
  ASSERT_TRUE(header()->StylesToolbar());
  net::EmbeddedTestServer https(net::EmbeddedTestServer::TYPE_HTTPS);
  https.ServeFilesFromSourceDirectory("chrome/test/data");
  ASSERT_TRUE(https.Start());
  ASSERT_TRUE(
      ui_test_utils::NavigateToURL(browser(), https.GetURL("/title1.html")));
  LocationBarView* location_bar = browser_view_impl()->GetLocationBarView();
  // A secure page's button is the icon alone: a rounded square, not a
  // circle (xs, as the buttons inside the pill).
  EXPECT_EQ(location_bar->location_icon_view()->GetCornerRadii().upper_left(),
            radius::kXs);
  EXPECT_FALSE(location_bar->omnibox_view()->IsFocusable());
}

// The row's last button lines up with reload, at the top row's end:
// pinned, or shown for a while (downloads, after a download).
class SidebarHeaderRowAlignmentBrowserTest
    : public SidebarHeaderBrowserTest,
      public testing::WithParamInterface<bool> {};

IN_PROC_BROWSER_TEST_P(SidebarHeaderRowAlignmentBrowserTest,
                       LastButtonLinesUpWithReload) {
  // Reload ends the top row, at the trailing column.
  views::View* app_menu = header()->reload_button_for_testing();
  auto* pinned = views::AsViewClass<PinnedToolbarActionsContainer>(
      toolbar_controls()[1]);
  ASSERT_TRUE(pinned);
  if (GetParam()) {
    pinned->ShowActionEphemerallyInToolbar(kActionShowDownloads, true);
  } else {
    PinnedToolbarActionsModel::Get(browser()->GetProfile())
        ->UpdatePinnedState(kActionShowDownloads, true);
  }
  views::LabelButton* button = nullptr;
  ASSERT_TRUE(RunUntilLaidOut(browser_view(), [&] {
    button = nullptr;
    for (views::View* child : pinned->children()) {
      if (views::Button::AsButton(child) && child->GetVisible() &&
          !child->bounds().IsEmpty()) {
        button = views::AsViewClass<views::LabelButton>(child);
      }
    }
    return app_menu->IsDrawn() && button && button->IsDrawn();
  }));
  auto* menu_button = views::AsViewClass<views::LabelButton>(app_menu);
  ASSERT_TRUE(menu_button);
  const gfx::Rect menu_icon =
      FindDescendant<views::ImageView>(menu_button)->GetBoundsInScreen();
  const gfx::Rect button_icon =
      FindDescendant<views::ImageView>(button)->GetBoundsInScreen();
  EXPECT_EQ(button_icon.CenterPoint().x(), menu_icon.CenterPoint().x())
      << "menu " << app_menu->GetBoundsInScreen().ToString() << " icon "
      << menu_icon.ToString() << " / button "
      << button->GetBoundsInScreen().ToString() << " icon "
      << button_icon.ToString() << " / slot "
      << pinned->parent()->GetBoundsInScreen().ToString() << " container "
      << pinned->GetBoundsInScreen().ToString();
  // Both end where the sidebar page's tabs do (inset by 8), not at the
  // region's padding (12): the dots' gap after the pill matches the one
  // after them.
  EXPECT_EQ(header()->bounds().right(), header()->parent()->width() - 8);
  // And start where they do, so the pill lines up with the rows (#12).
  EXPECT_EQ(header()->bounds().x(), 8);
}

INSTANTIATE_TEST_SUITE_P(, SidebarHeaderRowAlignmentBrowserTest,
                         testing::Bool(),
                         [](const testing::TestParamInfo<bool>& info) {
                           return info.param ? "PoppedOut" : "Pinned";
                         });

// Reload is a nav button again, after forward, and the header's buttons
// hover as rounded rectangles, as the sidebar's rows, not upstream's
// circles.
IN_PROC_BROWSER_TEST_F(SidebarHeaderBrowserTest,
                       ReloadIsANavButtonAndButtonsAreRoundedRects) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), embedded_test_server()->GetURL("a.test", "/title1.html")));
  ReloadButton* reload = header()->reload_button_for_testing();
  views::View* pill = header()->pill_for_testing();
  ASSERT_TRUE(RunUntilLaidOut(browser_view(), [&] {
    return reload->IsDrawn();
  }));
  // Not in the pill: above it, the size of back and forward.
  EXPECT_FALSE(
      pill->GetBoundsInScreen().Intersects(reload->GetBoundsInScreen()));
  EXPECT_EQ(reload->size(), header()->back_button_for_testing()->size());

  auto* back = views::AsViewClass<ToolbarButton>(
      header()->back_button_for_testing());
  ASSERT_TRUE(back);
  for (ToolbarButton* button :
       std::initializer_list<ToolbarButton*>{back, reload}) {
    const float radius =
        button->GetCornerRadiusFor(ToolbarButton::Edge::kTopLeft);
    EXPECT_GT(radius, 0);
    EXPECT_LT(radius, button->height() / 2.f);
    // The hover is as tall as the pill, and square.
    gfx::Rect hover(button->size());
    hover.Inset(GetToolbarInkDropInsets(button));
    EXPECT_EQ(hover.height(), header()->pill_for_testing()->height());
    EXPECT_EQ(hover.width(), hover.height());
  }
}

IN_PROC_BROWSER_TEST_F(SidebarHeaderBrowserTest, SiteInfoOpensPageInfo) {
  views::ImageButton* site_info = header()->site_info_button_for_testing();
  // The new tab page has no page info.
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), GURL("about:blank")));
  ASSERT_TRUE(RunUntilLaidOut(browser_view(), [&] { return !site_info->GetVisible(); }));

  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), embedded_test_server()->GetURL("a.test", "/title1.html")));
  ASSERT_TRUE(RunUntilLaidOut(browser_view(), [&] { return site_info->IsDrawn(); }));
  EXPECT_TRUE(header()->pill_for_testing()->GetBoundsInScreen().Contains(
      site_info->GetBoundsInScreen()));

  Click(site_info);
  ASSERT_TRUE(RunUntilLaidOut(browser_view(), [&] {
    return PageInfoBubbleViewBase::GetPageInfoBubbleForTesting(
          browser()->tab_strip_model()->GetActiveWebContents());
  }));
  views::BubbleDialogDelegateView* bubble =
      PageInfoBubbleViewBase::GetPageInfoBubbleForTesting(
          browser()->tab_strip_model()->GetActiveWebContents());
  EXPECT_EQ(bubble->GetAnchorView(), site_info);

  // The downloads bubble's look (compass::InstallPageInfoLook()): the
  // space's tint, and the main page's sections as cards under its header.
  EXPECT_EQ(bubble->background_color(),
            ComputeBubbleLook(bubble->GetColorProvider(),
                              GetBubbleTint(browser()))
                .background);
  views::View* page = bubble->GetViewByID(
      PageInfoViewFactory::VIEW_ID_PAGE_INFO_CURRENT_VIEW);
  ASSERT_TRUE(page);
  ASSERT_TRUE(RunUntilLaidOut(browser_view(), [&] {
    return std::ranges::any_of(page->children(), [](views::View* section) {
      return section->GetVisible() && section->GetBackground();
    });
  }));
  EXPECT_FALSE(page->children()[0]->GetBackground());
}

// The popup's Site settings row shows the site in the settings window, and
// nothing else: chrome::ShowSiteSettings() used to open a tab for the
// navigation throttle to cancel and close, which stayed behind when the
// window was already open.
IN_PROC_BROWSER_TEST_F(SidebarHeaderBrowserTest, PageInfoSiteSettings) {
  Profile* profile = browser()->GetProfile();
  SettingsWindow::Show(profile, "general");
  ASSERT_TRUE(
      content::WaitForLoadStop(SettingsWindow::FromProfile(profile)->web_contents()));

  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), embedded_test_server()->GetURL("a.test", "/title1.html")));
  views::ImageButton* site_info = header()->site_info_button_for_testing();
  ASSERT_TRUE(RunUntilLaidOut(browser_view(), [&] { return site_info->IsDrawn(); }));
  Click(site_info);
  ASSERT_TRUE(RunUntilLaidOut(browser_view(), [&] {
    return PageInfoBubbleViewBase::GetPageInfoBubbleForTesting(
          browser()->tab_strip_model()->GetActiveWebContents());
  }));
  views::View* row =
      PageInfoBubbleViewBase::GetPageInfoBubbleForTesting(
          browser()->tab_strip_model()->GetActiveWebContents())->GetViewByID(
          PageInfoViewFactory::VIEW_ID_PAGE_INFO_LINK_OR_BUTTON_SITE_SETTINGS);
  ASSERT_TRUE(row);
  auto count_windows = [] {
    int count = 0;
    GlobalBrowserCollection::GetInstance()->ForEach(
        [&](BrowserWindowInterface*) {
          ++count;
          return true;
        });
    return count;
  };
  const int windows = count_windows();
  const int tabs = browser()->tab_strip_model()->count();
  Click(views::AsViewClass<views::Button>(row));
  EXPECT_EQ(browser()->tab_strip_model()->count(), tabs);
  EXPECT_EQ(count_windows(), windows);

  // The site's permissions (privacy_pane.ts's site view).
  content::WebContents* window =
      SettingsWindow::FromProfile(profile)->web_contents();
  EXPECT_EQ(true, content::EvalJs(window, R"(
    (async () => {
      const find = (root) => {
        for (const element of root.querySelectorAll('*')) {
          if (element.matches('select[data-type="media-stream-camera"]')) {
            return element;
          }
          const found = element.shadowRoot && find(element.shadowRoot);
          if (found) return found;
        }
        return null;
      };
      while (!find(document)) await new Promise(r => setTimeout(r, 20));
      return location.search.startsWith('?site=');
    })())"));
  EXPECT_EQ(browser()->tab_strip_model()->count(), tabs);
  EXPECT_EQ(count_windows(), windows);
}

// A space's color tints the site information popup.
IN_PROC_BROWSER_TEST_F(SidebarHeaderBrowserTest, PageInfoTakesTheSpaceTint) {
  WindowFeatures::From(browser())->space_model().SetColor(SpaceColor::kBlue);
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), embedded_test_server()->GetURL("a.test", "/title1.html")));
  views::ImageButton* site_info = header()->site_info_button_for_testing();
  ASSERT_TRUE(RunUntilLaidOut(browser_view(), [&] { return site_info->IsDrawn(); }));
  Click(site_info);
  ASSERT_TRUE(RunUntilLaidOut(browser_view(), [&] {
    return PageInfoBubbleViewBase::GetPageInfoBubbleForTesting(
          browser()->tab_strip_model()->GetActiveWebContents());
  }));
  views::BubbleDialogDelegateView* bubble =
      PageInfoBubbleViewBase::GetPageInfoBubbleForTesting(
          browser()->tab_strip_model()->GetActiveWebContents());
  ASSERT_TRUE(GetBubbleTint(browser()));
  const BubbleLook tinted =
      ComputeBubbleLook(bubble->GetColorProvider(), GetBubbleTint(browser()));
  EXPECT_EQ(bubble->background_color(), tinted.background);
  EXPECT_NE(tinted.background,
            ComputeBubbleLook(bubble->GetColorProvider(), std::nullopt)
                .background);
}

IN_PROC_BROWSER_TEST_F(SidebarHeaderBrowserTest, CollapsedDrawsNoControls) {
  auto* region = FindDescendant<VerticalTabStripRegionView>(browser_view());
  ASSERT_TRUE(region);
  const std::vector<views::View*> controls = toolbar_controls();
  ASSERT_TRUE(RunUntilLaidOut(browser_view(), [&] { return controls[2]->IsDrawn(); }));

  // Collapsed, the sidebar is only the window frame's edge.
  Collapse(region, true);
  ASSERT_TRUE(RunUntilLaidOut(browser_view(), 
      [&] { return !header()->GetVisible(); }));
  for (views::View* view : controls) {
    EXPECT_FALSE(view->IsDrawn()) << view->GetClassName();
  }
  EXPECT_FALSE(header()->site_info_button_for_testing()->IsDrawn());
  // Still hidden, and its controls still here.
  EXPECT_FALSE(browser_view_impl()->IsToolbarVisible());
  EXPECT_TRUE(header()->Contains(controls[0]));

  Collapse(region, false);
  ASSERT_TRUE(RunUntilLaidOut(browser_view(), 
      [&] { return header()->pill_for_testing()->GetVisible(); }));
  // Drawn again wherever upstream shows them with some width (without
  // extensions or pinned actions, as in a test profile, the containers hide
  // or shrink to nothing).
  for (views::View* view : controls) {
    EXPECT_EQ(view->IsDrawn(),
              view->GetVisible() && !view->GetPreferredSize().IsEmpty())
        << view->GetClassName();
  }
  EXPECT_TRUE(controls[2]->IsDrawn());
}

IN_PROC_BROWSER_TEST_F(SidebarHeaderBrowserTest,
                       AnchoredBubbleExpandsTheCollapsedSidebar) {
  auto* region = FindDescendant<VerticalTabStripRegionView>(browser_view());
  ASSERT_TRUE(region);
  // The extensions container holds a button even without extensions.
  views::Button* button = FindButton(toolbar_controls()[0]);
  ASSERT_TRUE(button);
  Collapse(region, true);
  ASSERT_TRUE(RunUntilLaidOut(browser_view(), [&] {
    return !header()->GetVisible();
  }));
  ASSERT_FALSE(region->is_expanded_on_hover());

  // As a bubble anchoring to it does (the downloads bubble, an extension's
  // popup).
  std::optional<views::Button::ScopedAnchorHighlight> highlight(
      button->AddAnchorHighlight());
  EXPECT_TRUE(region->is_expanded_on_hover());
  // Laid out as expanded, so the button's slot shows again.
  EXPECT_TRUE(RunUntilLaidOut(browser_view(), [&] {
    return header()->pill_for_testing()->IsDrawn();
  }));

  highlight.reset();
  EXPECT_FALSE(region->is_expanded_on_hover());
  EXPECT_TRUE(RunUntilLaidOut(browser_view(), [&] {
    return !header()->GetVisible();
  }));

  // So does a bubble that upstream anchors to the hidden toolbar, which goes
  // to the pill.
  views::View* anchor =
      GetToolbarBubbleAnchor(
          views::BubbleAnchor(browser_view_impl()->top_container()))
          .GetIfView();
  ASSERT_EQ(anchor, header()->pill_for_testing());
  highlight.emplace(header()->pill_for_testing()->AddAnchorHighlight());
  EXPECT_TRUE(region->is_expanded_on_hover());
  EXPECT_TRUE(RunUntilLaidOut(browser_view(), [&] {
    return header()->pill_for_testing()->IsDrawn();
  }));
  highlight.reset();
  EXPECT_FALSE(region->is_expanded_on_hover());
}

// Shown on hover, the collapsed sidebar's collapse button sits where it does
// expanded, after the traffic lights, not under them.
IN_PROC_BROWSER_TEST_F(SidebarHeaderBrowserTest,
                       ShownOnHoverCollapseButtonIsBesideTrafficLights) {
  auto* region = FindDescendant<VerticalTabStripRegionView>(browser_view());
  ASSERT_TRUE(region);
  views::View* collapse = header()->GetCollapseButton();
  views::View* pill = header()->pill_for_testing();
  ASSERT_TRUE(RunUntilLaidOut(browser_view(), [&] { return pill->IsDrawn(); }));
  auto bounds_in_widget = [&] {
    return collapse->ConvertRectToWidget(collapse->GetLocalBounds());
  };
  const gfx::Rect expanded = bounds_in_widget();
  EXPECT_GT(expanded.x(), 0);

  Collapse(region, true);
  ASSERT_TRUE(RunUntilLaidOut(browser_view(), [&] {
    return !header()->GetVisible();
  }));
  // Shown as a bubble anchored in it shows it.
  views::Button* button = FindButton(toolbar_controls()[0]);
  ASSERT_TRUE(button);
  std::optional<views::Button::ScopedAnchorHighlight> highlight(
      button->AddAnchorHighlight());
  ASSERT_TRUE(region->is_expanded_on_hover());
  ASSERT_TRUE(RunUntilLaidOut(browser_view(), [&] {
    return pill->IsDrawn() && bounds_in_widget() == expanded;
  })) << bounds_in_widget().ToString() << " vs " << expanded.ToString();
  EXPECT_LT(collapse->bounds().right(),
            header()->back_button_for_testing()->bounds().x());
}

// Shown on hover, the collapsed sidebar is as wide as it was last set while
// expanded, not the default width (issue #42).
IN_PROC_BROWSER_TEST_F(SidebarHeaderBrowserTest,
                       ShownOnHoverKeepsTheExpandedWidth) {
  auto* region = FindDescendant<VerticalTabStripRegionView>(browser_view());
  ASSERT_TRUE(region);
  const int wide = tabs::kVerticalTabStripDefaultUncollapsedWidth + 80;
  ASSERT_LE(wide, tabs::kVerticalTabStripUncollapsedMaxWidth);
  region->OnResize(wide - region->width(), /*done_resizing=*/true);
  ASSERT_TRUE(RunUntilLaidOut(browser_view(), [&] {
    return region->width() == wide;
  })) << region->width();

  Collapse(region, true);
  ASSERT_TRUE(RunUntilLaidOut(browser_view(), [&] {
    return !header()->GetVisible();
  }));
  views::Button* button = FindButton(toolbar_controls()[0]);
  ASSERT_TRUE(button);
  std::optional<views::Button::ScopedAnchorHighlight> highlight(
      button->AddAnchorHighlight());
  ASSERT_TRUE(region->is_expanded_on_hover());
  EXPECT_TRUE(RunUntilLaidOut(browser_view(), [&] {
    return region->width() == wide;
  })) << region->width();
}

IN_PROC_BROWSER_TEST_F(SidebarHeaderBrowserTest,
                       PermissionPromptsAnchorToSiteInfo) {
  auto* region = FindDescendant<VerticalTabStripRegionView>(browser_view());
  ASSERT_TRUE(region);
  views::ImageButton* site_info = header()->site_info_button_for_testing();
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), embedded_test_server()->GetURL("a.test", "/title1.html")));
  ASSERT_TRUE(RunUntilLaidOut(browser_view(), [&] { return site_info->IsDrawn(); }));

  bubble_anchor_util::AnchorConfiguration config =
      bubble_anchor_util::GetPageInfoAnchorConfiguration(browser());
  EXPECT_EQ(config.anchor.GetIfView(), site_info);
  EXPECT_EQ(config.highlighted_element,
            SidebarHeader::kSiteInfoButtonElementId);
  EXPECT_EQ(config.bubble_arrow, views::BubbleBorder::TOP_LEFT);

  // Collapsed, nothing of the header is drawn: upstream's fallback, a
  // corner of the page, as in fullscreen.
  Collapse(region, true);
  ASSERT_TRUE(RunUntilLaidOut(browser_view(), [&] { return !site_info->IsDrawn(); }));
  config = bubble_anchor_util::GetPageInfoAnchorConfiguration(browser());
  EXPECT_TRUE(config.anchor.IsNull());
}

IN_PROC_BROWSER_TEST_F(SidebarHeaderBrowserTest,
                       PageActionBubblesAnchorToThePill) {
  views::View* pill = header()->pill_for_testing();
  ToolbarButtonProvider* toolbar = browser_view_impl()->toolbar_button_provider();
  ASSERT_TRUE(RunUntilLaidOut(browser_view(), [&] { return pill->IsDrawn(); }));

  // Upstream's fallback for a location bar that isn't drawn.
  EXPECT_EQ(toolbar->GetBubbleAnchor(std::nullopt).GetIfView(), pill);
  // A location bar icon.
  EXPECT_EQ(toolbar->GetPageActionBubbleAnchor(kActionBookmarkThisTab)
                .GetIfView(),
            pill);
  // A page action bubble anchored in the hidden location bar.
  TestLocationBarBubble bubble(browser_view_impl()->GetLocationBarView(),
                               browser()->tab_strip_model()->GetActiveWebContents());
  EXPECT_EQ(bubble.GetAnchorView(), pill);
  EXPECT_EQ(bubble.arrow(), views::BubbleBorder::TOP_LEFT);

  // Pinned toolbar actions are drawn in the header: theirs stay.
  views::View* app_menu = browser_view()->GetViewByID(VIEW_ID_APP_MENU);
  EXPECT_EQ(GetToolbarBubbleAnchor(views::BubbleAnchor(app_menu)).GetIfView(),
            app_menu);
}

IN_PROC_BROWSER_TEST_F(SidebarHeaderBrowserTest,
                       BubblesAnchoredInTheHeaderOpenTowardThePage) {
  views::View* pill = header()->pill_for_testing();
  ASSERT_TRUE(RunUntilLaidOut(browser_view(), [&] { return pill->IsDrawn(); }));

  // Anchored in the hidden location bar: moves to the pill.
  {
    TestBubble bubble(browser_view_impl()->GetLocationBarView(),
                      views::BubbleBorder::TOP_RIGHT);
    EXPECT_EQ(bubble.delegate->GetAnchorView(), pill);
    EXPECT_EQ(bubble.delegate->arrow(), views::BubbleBorder::TOP_LEFT);
  }

  // Anchored in the header (the app menu, an extension's button): stays, but
  // opens toward the page.
  views::View* app_menu = browser_view()->GetViewByID(VIEW_ID_APP_MENU);
  {
    TestBubble bubble(app_menu, views::BubbleBorder::TOP_RIGHT);
    EXPECT_EQ(bubble.delegate->GetAnchorView(), app_menu);
    EXPECT_EQ(bubble.delegate->arrow(), views::BubbleBorder::TOP_LEFT);
  }
  EXPECT_EQ(TestBubble(app_menu, views::BubbleBorder::TOP_CENTER)
                .delegate->arrow(),
            views::BubbleBorder::TOP_LEFT);
  EXPECT_EQ(TestBubble(app_menu, views::BubbleBorder::RIGHT_TOP)
                .delegate->arrow(),
            views::BubbleBorder::LEFT_TOP);

  // Anchored elsewhere: untouched.
  views::View* contents = browser_view_impl()->contents_web_view_for_testing();
  {
    TestBubble bubble(contents, views::BubbleBorder::TOP_RIGHT);
    EXPECT_EQ(bubble.delegate->GetAnchorView(), contents);
    EXPECT_EQ(bubble.delegate->arrow(), views::BubbleBorder::TOP_RIGHT);
  }
}

IN_PROC_BROWSER_TEST_F(SidebarHeaderBrowserTest, ContentSettingIconsInThePill) {
  views::LabelButton* pill = header()->pill_for_testing();
  WebAppContentSettingsContainer* icons =
      header()->content_settings_for_testing();
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), embedded_test_server()->GetURL("a.test", "/title1.html")));
  ASSERT_TRUE(RunUntilLaidOut(browser_view(), [&] { return pill->IsDrawn(); }));
  EXPECT_FALSE(icons->IsDrawn());
  const int text_right = pill->GetInsets().right();

  // A pop-up without a user gesture is blocked, and the location bar would
  // show its icon.
  content::WebContents* contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(content::ExecJs(contents, "window.open('/title2.html')",
                              content::EXECUTE_SCRIPT_NO_USER_GESTURE));
  ContentSettingImageView* icon = nullptr;
  ASSERT_TRUE(RunUntilLaidOut(browser_view(), [&] {
    for (ContentSettingImageView* view : icons->get_content_setting_views()) {
      if (view->IsDrawn()) {
        icon = view;
      }
    }
    return icon != nullptr;
  }));
  EXPECT_EQ(icon->GetType(), ContentSettingImageModel::ImageType::kPopups);
  EXPECT_TRUE(pill->GetBoundsInScreen().Contains(icon->GetBoundsInScreen()));
  // The pill's text makes room for it.
  EXPECT_GT(pill->GetInsets().right(), text_right);
  EXPECT_LE(pill->GetBoundsInScreen().right() - pill->GetInsets().right(),
            icon->GetBoundsInScreen().x());

  // Its bubble anchors to the icons (as upstream's do to their parent) and
  // opens toward the page.
  ASSERT_TRUE(icon->ShowBubbleImpl());
  ASSERT_TRUE(icon->GetBubbleWidget());
  EXPECT_EQ(icon->GetBubbleViewForTesting()->GetAnchorView(), icons);
  EXPECT_TRUE(views::BubbleBorder::is_arrow_on_left(
      icon->GetBubbleViewForTesting()->arrow()));
  icon->GetBubbleWidget()->CloseNow();

  // Gone with the tab's state.
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), embedded_test_server()->GetURL("a.test", "/title3.html")));
  EXPECT_TRUE(RunUntilLaidOut(browser_view(), [&] {
    return !icons->IsDrawn() && pill->GetInsets().right() == text_right;
  }));
}

IN_PROC_BROWSER_TEST_F(SidebarHeaderBrowserTest, FocusToolbarFocusesTheHeader) {
  views::FocusManager* focus_manager =
      browser_view()->GetWidget()->GetFocusManager();
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), embedded_test_server()->GetURL("a.test", "/title1.html")));
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), embedded_test_server()->GetURL("a.test", "/title2.html")));
  ASSERT_TRUE(RunUntilLaidOut(browser_view(), [&] {
    return header()->back_button_for_testing()->GetEnabled();
  }));
  browser_view_impl()->contents_web_view_for_testing()->RequestFocus();

  // macOS's "Move focus to the window toolbar".
  chrome::ExecuteCommand(browser(), IDC_FOCUS_TOOLBAR);
  EXPECT_EQ(focus_manager->GetFocusedView(),
            header()->back_button_for_testing());

  // The next pane (F6) from the page lands in the header too: the hidden
  // toolbar is skipped.
  browser_view_impl()->contents_web_view_for_testing()->RequestFocus();
  ASSERT_TRUE(focus_manager->RotatePaneFocus(
      views::FocusManager::Direction::kForward,
      views::FocusManager::FocusCycleWrapping::kEnabled));
  EXPECT_TRUE(header()->Contains(focus_manager->GetFocusedView()))
      << focus_manager->GetFocusedView()->GetClassName();
}

IN_PROC_BROWSER_TEST_F(SidebarHeaderBrowserTest,
                       CollapsedHidesContentSettingIcons) {
  auto* region = FindDescendant<VerticalTabStripRegionView>(browser_view());
  ASSERT_TRUE(region);
  WebAppContentSettingsContainer* icons =
      header()->content_settings_for_testing();
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), embedded_test_server()->GetURL("a.test", "/title1.html")));
  ASSERT_TRUE(content::ExecJs(
      browser()->tab_strip_model()->GetActiveWebContents(),
      "window.open('/title2.html')", content::EXECUTE_SCRIPT_NO_USER_GESTURE));
  ASSERT_TRUE(RunUntilLaidOut(browser_view(), [&] { return icons->IsDrawn(); }));

  ContentSettingImageView* icon = nullptr;
  for (ContentSettingImageView* view : icons->get_content_setting_views()) {
    if (view->IsDrawn()) {
      icon = view;
    }
  }
  ASSERT_TRUE(icon);

  // Collapsed, the sidebar is only the window frame's edge.
  Collapse(region, true);
  EXPECT_TRUE(RunUntilLaidOut(browser_view(), [&] { return !icons->IsDrawn(); }));

  // Back in the pill.
  Collapse(region, false);
  ASSERT_TRUE(RunUntilLaidOut(browser_view(), [&] {
    return header()->pill_for_testing()->GetVisible() && icons->IsDrawn();
  }));
  EXPECT_TRUE(header()->pill_for_testing()->GetBoundsInScreen().Contains(
      icon->GetBoundsInScreen()));
}

IN_PROC_BROWSER_TEST_F(SidebarHeaderBrowserTest, FocusMenuBarFocusesTheAppMenu) {
  views::FocusManager* focus_manager =
      browser_view()->GetWidget()->GetFocusManager();
  views::View* app_menu = toolbar_controls()[2];
  ASSERT_TRUE(RunUntilLaidOut(browser_view(), [&] { return app_menu->IsDrawn(); }));
  views::View* page = browser_view_impl()->contents_web_view_for_testing();
  page->RequestFocus();
  ASSERT_EQ(focus_manager->GetFocusedView(), page);

  // Alt+F, F10 (not on macOS) focus the app menu in the header; again gives
  // focus back to the page (upstream's WebContents::RestoreFocus(), which
  // may leave no focused view).
  chrome::ExecuteCommand(browser(), IDC_FOCUS_MENU_BAR);
  EXPECT_EQ(focus_manager->GetFocusedView(), app_menu);
  EXPECT_TRUE(header()->Contains(app_menu));
  chrome::ExecuteCommand(browser(), IDC_FOCUS_MENU_BAR);
  EXPECT_FALSE(app_menu->HasFocus());
}

// The page info bubble of the active tab, once open.
views::BubbleDialogDelegateView* OpenPageInfo(BrowserWindowInterface* browser,
                                              SidebarHeader* header) {
  views::ImageButton* site_info = header->site_info_button_for_testing();
  views::View* root = BrowserView::GetBrowserViewForBrowser(browser);
  if (!RunUntilLaidOut(root, [&] { return site_info->IsDrawn(); })) {
    return nullptr;
  }
  Click(site_info);
  content::WebContents* contents =
      browser->GetTabStripModel()->GetActiveWebContents();
  if (!base::test::RunUntil([&] {
        return PageInfoBubbleViewBase::GetPageInfoBubbleForTesting(contents);
      })) {
    return nullptr;
  }
  return PageInfoBubbleViewBase::GetPageInfoBubbleForTesting(contents);
}

// The pill's copy-link button (#35): on web pages, copying the address.
IN_PROC_BROWSER_TEST_F(SidebarHeaderBrowserTest, CopyLinkButton) {
  SetInAddress(*browser()->GetProfile()->GetPrefs(), AddressAction::kCopyLink,
               true);
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), GURL("chrome://version/")));
  views::ImageButton* copy_link = header()->copy_link_button_for_testing();
  EXPECT_FALSE(copy_link->GetVisible());

  const GURL url = embedded_test_server()->GetURL("a.test", "/title1.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
  views::View* root = BrowserView::GetBrowserViewForBrowser(browser());
  ASSERT_TRUE(RunUntilLaidOut(root, [&] { return copy_link->IsDrawn(); }));
  EXPECT_EQ(copy_link->GetTooltipText(), u"Copy link");
  // Inside the pill, at its right end.
  EXPECT_TRUE(header()->pill_for_testing()->bounds().Contains(
      copy_link->bounds()));

  Click(copy_link);
  std::u16string copied;
  ui::Clipboard::GetForCurrentThread()->ReadText(
      ui::ClipboardBuffer::kCopyPaste, std::nullopt,
      base::BindLambdaForTesting(
          [&](std::u16string result) { copied = std::move(result); }));
  EXPECT_EQ(copied, base::UTF8ToUTF16(url.spec()));
}

// Profiles from before the setting keep the row, but site info has the
// actions all the same, without the extensions.
IN_PROC_BROWSER_TEST_F(SidebarHeaderBrowserTest, SiteInfoHasActions) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), embedded_test_server()->GetURL("a.test", "/title1.html")));
  views::BubbleDialogDelegateView* bubble = OpenPageInfo(browser(), header());
  ASSERT_TRUE(bubble);
  auto* actions = FindDescendant<SiteActionsView>(bubble);
  ASSERT_TRUE(actions);
  for (ui::ElementIdentifier id :
       {SiteActionsView::kPinTileElementId,
        SiteActionsView::kScreenshotTileElementId,
        SiteActionsView::kShareTileElementId,
        SiteActionsView::kCopyLinkTileElementId}) {
    EXPECT_TRUE(FindByElementId(actions, id));
  }
  EXPECT_TRUE(actions->GetToolbarActionTilesForTesting().empty());
  // Uncarded: under the header, its tiles are the cards.
  EXPECT_FALSE(actions->GetBackground());
}

// The extensions and downloads in site info (prefs::kToolbarActionsInSiteInfo,
// a new profile's default).
class SidebarHeaderSiteActionsBrowserTest : public SidebarHeaderBrowserTest {
 protected:
  bool ToolbarActionsInSiteInfo() const override { return true; }

  // An unpacked extension with an action and a popup.
  const extensions::Extension* LoadPopupExtension(bool with_icon = false) {
    base::ScopedAllowBlockingForTesting allow_blocking;
    EXPECT_TRUE(dir_.CreateUniqueTempDir());
    EXPECT_TRUE(base::WriteFile(dir_.GetPath().AppendASCII("manifest.json"),
                                base::StringPrintf(R"({
      "name": "Popup", "version": "1", "manifest_version": 3,
      "action": {"default_popup": "popup.html"%s}
    })", with_icon ? R"(, "default_icon": "icon.png")" : "")));
    if (with_icon) {
      EXPECT_TRUE(base::WriteFile(
          dir_.GetPath().AppendASCII("icon.png"),
          *gfx::PNGCodec::EncodeBGRASkBitmap(
              gfx::test::CreateBitmap(32, SK_ColorRED),
              /*discard_transparency=*/false)));
    }
    EXPECT_TRUE(base::WriteFile(dir_.GetPath().AppendASCII("popup.html"),
                                "<p>Popup</p>"));
    extension_ = extensions::ChromeTestExtensionLoader(browser()->GetProfile())
                     .LoadExtension(dir_.GetPath());
    // The test loader pins it; an installed extension isn't, and a pinned
    // one has its row under the pill.
    if (extension_) {
      ToolbarActionsModel::Get(browser()->GetProfile())
          ->SetActionVisibility(extension_->id(), false);
    }
    return extension_.get();
  }

  base::ScopedTempDir dir_;
  scoped_refptr<const extensions::Extension> extension_;
};

// More pinned extensions than fit in the header's width wrap onto more lines
// of the row under the pill, every one shown, rather than dropping the ones
// that don't fit (IconContainerLayout).
IN_PROC_BROWSER_TEST_F(SidebarHeaderSiteActionsBrowserTest,
                       PinnedExtensionsWrap) {
  constexpr int kCount = 12;
  std::vector<base::ScopedTempDir> dirs(kCount);
  std::vector<std::string> ids;
  ToolbarActionsModel* model =
      ToolbarActionsModel::Get(browser()->GetProfile());
  for (int i = 0; i < kCount; ++i) {
    base::ScopedAllowBlockingForTesting allow_blocking;
    ASSERT_TRUE(dirs[i].CreateUniqueTempDir());
    ASSERT_TRUE(base::WriteFile(
        dirs[i].GetPath().AppendASCII("manifest.json"),
        base::StringPrintf(R"({"name": "Pinned %d", "version": "1",
                               "manifest_version": 3, "action": {}})",
                           i)));
    scoped_refptr<const extensions::Extension> extension =
        extensions::ChromeTestExtensionLoader(browser()->GetProfile())
            .LoadExtension(dirs[i].GetPath());
    ASSERT_TRUE(extension);
    ids.push_back(extension->id());
    model->SetActionVisibility(extension->id(), true);
  }
  ASSERT_TRUE(header()->ShowsPinnedExtensionsRow());
  auto* extensions =
      views::AsViewClass<ExtensionsToolbarDesktop>(toolbar_controls()[0]);
  ASSERT_TRUE(extensions);
  ASSERT_TRUE(RunUntilLaidOut(browser_view(), [&] {
    return std::ranges::all_of(ids, [&](const std::string& id) {
      ToolbarActionView* view = extensions->GetViewForId(id);
      return view && view->IsDrawn() && !view->bounds().IsEmpty();
    });
  }));
  // As wide as the header at most, every icon inside it but for the
  // trailing column's overhang (the buttons' hover ends at the header's
  // edge, as on one line), the lines' trailing edges aligned.
  const gfx::Rect header_bounds = header()->GetBoundsInScreen();
  EXPECT_LE(extensions->width(), header()->width());
  std::set<int> lines;
  std::set<int> line_ends;
  for (const std::string& id : ids) {
    const gfx::Rect bounds =
        extensions->GetViewForId(id)->GetBoundsInScreen();
    EXPECT_GE(bounds.x(), header_bounds.x()) << bounds.ToString();
    EXPECT_LE(bounds.bottom(), header_bounds.bottom()) << bounds.ToString();
    lines.insert(bounds.y());
    line_ends.insert(bounds.right());
  }
  EXPECT_GT(lines.size(), 1u);
  EXPECT_EQ(*line_ends.rbegin(), extensions->GetBoundsInScreen().right());
  EXPECT_GE(extensions->GetBoundsInScreen().y(),
            header()->pill_for_testing()->GetBoundsInScreen().bottom());
}

IN_PROC_BROWSER_TEST_F(SidebarHeaderSiteActionsBrowserTest, NoRowUnderThePill) {
  views::View* pill = header()->pill_for_testing();
  ASSERT_TRUE(RunUntilLaidOut(browser_view(), [&] { return pill->IsDrawn(); }));
  // Held, but not drawn: the header ends under the pill.
  EXPECT_TRUE(header()->ShowsToolbarActionsInSiteInfo());
  for (views::View* view : {toolbar_controls()[0], toolbar_controls()[1]}) {
    ASSERT_TRUE(view);
    EXPECT_TRUE(header()->Contains(view));
    EXPECT_FALSE(view->IsDrawn());
  }
  const int compact_height = header()->height();

  // Turned off in settings, the row comes back (downloads, pinned; the
  // extensions hide without any).
  browser()->GetProfile()->GetPrefs()->SetBoolean(
      prefs::kToolbarActionsInSiteInfo, false);
  EXPECT_FALSE(header()->ShowsToolbarActionsInSiteInfo());
  ASSERT_TRUE(RunUntilLaidOut(browser_view(), [&] {
    return toolbar_controls()[0]->IsDrawn() || toolbar_controls()[1]->IsDrawn();
  }));
  EXPECT_GT(header()->height(), compact_height);
}

IN_PROC_BROWSER_TEST_F(SidebarHeaderSiteActionsBrowserTest,
                       HiddenActionsBubblesAnchorToSiteInfo) {
  views::ImageButton* site_info = header()->site_info_button_for_testing();
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), embedded_test_server()->GetURL("a.test", "/title1.html")));
  ASSERT_TRUE(RunUntilLaidOut(browser_view(), [&] { return site_info->IsDrawn(); }));
  // As the extensions menu, an extension's popup or the downloads bubble
  // anchor to their hidden buttons.
  views::Button* button = FindButton(toolbar_controls()[0]);
  ASSERT_TRUE(button);
  TestBubble bubble(button, views::BubbleBorder::TOP_RIGHT);
  EXPECT_EQ(bubble.delegate->GetAnchorView(), site_info);
  EXPECT_EQ(bubble.delegate->arrow(), views::BubbleBorder::TOP_LEFT);

  // The new tab page has no page info, but site info stays for them.
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), GURL("about:blank")));
  ASSERT_TRUE(RunUntilLaidOut(browser_view(), [&] { return site_info->IsDrawn(); }));
  TestBubble on_new_tab(button, views::BubbleBorder::TOP_RIGHT);
  EXPECT_EQ(on_new_tab.delegate->GetAnchorView(), site_info);
}

// Where there's no site, site info opens the extensions and downloads
// alone; turned off, it's gone there.
IN_PROC_BROWSER_TEST_F(SidebarHeaderSiteActionsBrowserTest,
                       NewTabPageOpensTheExtensions) {
  views::ImageButton* site_info = header()->site_info_button_for_testing();
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), GURL("about:blank")));
  ASSERT_TRUE(RunUntilLaidOut(browser_view(), [&] { return site_info->IsDrawn(); }));
  Click(site_info);
  SiteActionsView* actions = nullptr;
  ASSERT_TRUE(base::test::RunUntil([&] {
    for (views::Widget* widget : views::Widget::GetAllOwnedWidgets(
             browser_view()->GetWidget()->GetNativeView())) {
      if (widget->IsVisible() && widget->GetContentsView()) {
        actions = FindDescendant<SiteActionsView>(widget->GetContentsView());
        if (actions) {
          return true;
        }
      }
    }
    return false;
  }));
  // No page: no Pin, Share... only the extensions grid, ending with the menu.
  EXPECT_FALSE(FindByElementId(actions, SiteActionsView::kPinTileElementId));
  std::vector<views::Button*> tiles = actions->GetToolbarActionTilesForTesting();
  ASSERT_FALSE(tiles.empty());
  EXPECT_EQ(tiles.back()->GetProperty(views::kElementIdentifierKey),
            SiteActionsView::kExtensionsMenuTileElementId);
  actions->GetWidget()->CloseNow();

  browser()->GetProfile()->GetPrefs()->SetBoolean(
      prefs::kToolbarActionsInSiteInfo, false);
  EXPECT_TRUE(RunUntilLaidOut(browser_view(), [&] { return !site_info->GetVisible(); }));
}

IN_PROC_BROWSER_TEST_F(SidebarHeaderSiteActionsBrowserTest,
                       SiteInfoListsTheExtensions) {
  const extensions::Extension* extension = LoadPopupExtension();
  ASSERT_TRUE(extension);
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), embedded_test_server()->GetURL("a.test", "/title1.html")));
  views::BubbleDialogDelegateView* bubble = OpenPageInfo(browser(), header());
  ASSERT_TRUE(bubble);
  auto* actions = FindDescendant<SiteActionsView>(bubble);
  ASSERT_TRUE(actions);
  // Downloads, the extension, then the extensions menu.
  std::vector<views::Button*> tiles = actions->GetToolbarActionTilesForTesting();
  ASSERT_GE(tiles.size(), 3u);
  EXPECT_EQ(tiles.front()->GetProperty(views::kElementIdentifierKey),
            SiteActionsView::kDownloadsTileElementId);
  EXPECT_EQ(tiles.back()->GetProperty(views::kElementIdentifierKey),
            SiteActionsView::kExtensionsMenuTileElementId);
  auto it = std::ranges::find_if(tiles, [](views::Button* tile) {
    return tile->GetTooltipText().find(u"Popup") != std::u16string::npos;
  });
  ASSERT_NE(it, tiles.end());
  // A right click: the extension's menu, as on its toolbar button. A tile
  // isn't a MenuButton, which upstream's controller took it for (a crash in
  // 20261219.0031), so really open it.
  ASSERT_TRUE((*it)->context_menu_controller());
  (*it)->ShowContextMenu((*it)->GetBoundsInScreen().CenterPoint(),
                         ui::mojom::MenuSourceType::kMouse);
  views::MenuController* menu = views::MenuController::GetActiveInstance();
  ASSERT_TRUE(menu);
  menu->Cancel(views::MenuController::ExitType::kAll);
  ASSERT_TRUE(base::test::RunUntil(
      [] { return !views::MenuController::GetActiveInstance(); }));

  // The extension's popup opens, pointing at site info, and the popup closes.
  Click(*it);
  views::ImageButton* site_info = header()->site_info_button_for_testing();
  ASSERT_TRUE(base::test::RunUntil([&] {
    ExtensionPopup* popup = ExtensionPopup::last_popup_for_testing();
    return popup && popup->GetWidget() && popup->GetWidget()->IsVisible();
  }));
  EXPECT_EQ(ExtensionPopup::last_popup_for_testing()->GetAnchorView(),
            site_info);
  content::WebContents* contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  EXPECT_TRUE(base::test::RunUntil([&] {
    return !PageInfoBubbleViewBase::GetPageInfoBubbleForTesting(contents);
  }));
}

// An extension's icon loads in the background once it's drawn: its tile shows
// it then, rather than staying blank (Discord "Icons of Buttons disappear").
IN_PROC_BROWSER_TEST_F(SidebarHeaderSiteActionsBrowserTest,
                       SiteInfoShowsAnIconThatLoadsLate) {
  ASSERT_TRUE(LoadPopupExtension(/*with_icon=*/true));
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), embedded_test_server()->GetURL("a.test", "/title1.html")));
  views::BubbleDialogDelegateView* bubble = OpenPageInfo(browser(), header());
  ASSERT_TRUE(bubble);
  auto* actions = FindDescendant<SiteActionsView>(bubble);
  ASSERT_TRUE(actions);
  std::vector<views::Button*> tiles = actions->GetToolbarActionTilesForTesting();
  auto it = std::ranges::find_if(tiles, [](views::Button* tile) {
    return tile->GetTooltipText().find(u"Popup") != std::u16string::npos;
  });
  ASSERT_NE(it, tiles.end());
  EXPECT_TRUE(base::test::RunUntil([&] {
    const gfx::ImageSkia image = SiteActionsView::GetTileImageForTesting(*it);
    const SkBitmap& bitmap = *image.bitmap();
    return !bitmap.empty() && bitmap.getColor(bitmap.width() / 2,
                                              bitmap.height() / 2) ==
                                  SK_ColorRED;
  }));
}

// In the compact toolbar a pinned extension's button and the extensions
// button are as tall as the others, and in line with them (GitHub #108).
IN_PROC_BROWSER_TEST_F(SidebarHeaderSiteActionsBrowserTest,
                       CompactToolbarCentersExtensions) {
  const extensions::Extension* extension = LoadPopupExtension();
  ASSERT_TRUE(extension);
  ToolbarActionsModel::Get(browser()->GetProfile())
      ->SetActionVisibility(extension->id(), true);
  PrefService* prefs = browser()->GetProfile()->GetPrefs();
  prefs->SetBoolean(prefs::kShowToolbar, true);
  ToolbarView* toolbar =
      BrowserView::GetBrowserViewForBrowser(browser())->toolbar();
  ExtensionsToolbarDesktop* extensions =
      FindDescendant<ExtensionsToolbarDesktop>(toolbar);
  ASSERT_TRUE(extensions);
  // Wide enough for the pinned extension, which else goes to the menu.
  views::Widget* window = browser_view()->GetWidget();
  gfx::Rect bounds = window->GetWindowBoundsInScreen();
  bounds.set_width(1200);
  window->SetBounds(bounds);
  for (const bool compact : {false, true, false}) {
    SCOPED_TRACE(compact);
    prefs->SetBoolean(prefs::kCompactToolbar, compact);
    const int size = compact ? 28 : 34;
    auto in_line = [&](const views::View* view) {
      return view && view->IsDrawn() && view->height() == size &&
             view->GetBoundsInScreen().CenterPoint().y() ==
                 toolbar->reload_button()
                     ->GetBoundsInScreen()
                     .CenterPoint()
                     .y();
    };
    EXPECT_TRUE(RunUntilLaidOut(browser_view(), [&] {
      return toolbar->reload_button()->height() == size &&
             in_line(extensions->GetViewForId(extension->id())) &&
             in_line(extensions->GetExtensionsButton());
    })) << extensions->bounds().ToString()
        << extensions->GetViewForId(extension->id())->bounds().ToString()
        << extensions->GetExtensionsButton()->bounds().ToString();
  }
}

// A pinned extension has a row under the pill too, and stays in site info;
// unpinned, the row goes (Discord "UI Refresh", idea 1).
IN_PROC_BROWSER_TEST_F(SidebarHeaderSiteActionsBrowserTest,
                       PinnedExtensionsHaveARow) {
  const extensions::Extension* extension = LoadPopupExtension();
  ASSERT_TRUE(extension);
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), embedded_test_server()->GetURL("a.test", "/title1.html")));
  views::View* extensions_view = toolbar_controls()[0];
  ASSERT_TRUE(extensions_view);
  EXPECT_FALSE(header()->ShowsPinnedExtensionsRow());
  // The test loader pinned it at first: measured without that row.
  ASSERT_TRUE(RunUntilLaidOut(browser_view(),
                              [&] { return !extensions_view->IsDrawn(); }));
  const int compact_height = header()->height();
  auto lists_it = [&] {
    views::BubbleDialogDelegateView* bubble =
        OpenPageInfo(browser(), header());
    EXPECT_TRUE(bubble);
    auto* actions = bubble ? FindDescendant<SiteActionsView>(bubble) : nullptr;
    EXPECT_TRUE(actions);
    const bool listed =
        actions && std::ranges::any_of(
                       actions->GetToolbarActionTilesForTesting(),
                       [](views::Button* tile) {
                         return tile->GetTooltipText().find(u"Popup") !=
                                std::u16string::npos;
                       });
    bubble->GetWidget()->CloseNow();
    return listed;
  };
  EXPECT_TRUE(lists_it());

  ToolbarActionsModel* model =
      ToolbarActionsModel::Get(browser()->GetProfile());
  model->SetActionVisibility(extension->id(), true);
  EXPECT_TRUE(header()->ShowsPinnedExtensionsRow());
  ASSERT_TRUE(RunUntilLaidOut(browser_view(), [&] {
    return extensions_view->IsDrawn() &&
           header()->height() > compact_height;
  }));
  EXPECT_GE(extensions_view->GetBoundsInScreen().y(),
            header()->pill_for_testing()->GetBoundsInScreen().bottom());
  // Site info still lists it, with the extensions menu.
  EXPECT_TRUE(lists_it());
  // Only the pinned extension: the extensions menu stays in site info, and
  // the row has no outline.
  auto* extensions =
      views::AsViewClass<ExtensionsToolbarDesktop>(extensions_view);
  ASSERT_TRUE(extensions);
  ASSERT_TRUE(extensions->GetExtensionsButton());
  EXPECT_FALSE(extensions->GetExtensionsButton()->GetVisible());
  EXPECT_EQ(SK_ColorTRANSPARENT, extensions->GetColorProvider()->GetColor(
                                     kColorToolbarIconContainerBorder));

  model->SetActionVisibility(extension->id(), false);
  ASSERT_TRUE(RunUntilLaidOut(browser_view(), [&] {
    return !extensions_view->IsDrawn() &&
           header()->height() == compact_height;
  }));
  EXPECT_TRUE(lists_it());
}

// Downloads pins to the row under the pill with a right click on its tile,
// beside the pinned extensions, and unpins with one on its button there.
IN_PROC_BROWSER_TEST_F(SidebarHeaderSiteActionsBrowserTest,
                       DownloadsPinsToTheRow) {
  // As in a real window: the pinned actions animate their buttons in.
  auto rich_animations = gfx::AnimationTestApi::SetRichAnimationRenderMode(
      gfx::Animation::RichAnimationRenderMode::FORCE_ENABLED);
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), embedded_test_server()->GetURL("a.test", "/title1.html")));
  views::View* pinned_view = toolbar_controls()[1];
  ASSERT_TRUE(pinned_view);
  EXPECT_FALSE(header()->ShowsDownloadsInRow());
  const int compact_height = header()->height();

  views::BubbleDialogDelegateView* bubble = OpenPageInfo(browser(), header());
  ASSERT_TRUE(bubble);
  views::View* tile = FindByElementId(bubble->GetContentsView(),
                                      SiteActionsView::kDownloadsTileElementId);
  ASSERT_TRUE(tile);
  auto* menu = static_cast<DownloadsRowMenu*>(tile->context_menu_controller());
  ASSERT_TRUE(menu);
  menu->ExecuteCommand(DownloadsRowMenu::kToggleCommandId, 0);
  bubble->GetWidget()->CloseNow();
  EXPECT_TRUE(header()->ShowsDownloadsInRow());
  ASSERT_TRUE(RunUntilLaidOut(browser_view(), [&] {
    return pinned_view->IsDrawn() && header()->height() > compact_height;
  }));
  EXPECT_GE(pinned_view->GetBoundsInScreen().y(),
            header()->pill_for_testing()->GetBoundsInScreen().bottom());
  // The button itself shows, not only its container.
  views::View* downloads =
      views::AsViewClass<PinnedToolbarActionsContainer>(pinned_view)
          ->GetButtonFor(kActionShowDownloads);
  ASSERT_TRUE(downloads);
  const bool drawn = RunUntilLaidOut(browser_view(), [&] {
    return downloads->IsDrawn() && !downloads->GetBoundsInScreen().IsEmpty();
  });
  ASSERT_TRUE(drawn);

  // Its button there unpins it.
  auto* row_menu =
      static_cast<DownloadsRowMenu*>(downloads->context_menu_controller());
  ASSERT_TRUE(row_menu);
  row_menu->ExecuteCommand(DownloadsRowMenu::kToggleCommandId, 0);
  ASSERT_TRUE(RunUntilLaidOut(browser_view(), [&] {
    return !pinned_view->IsDrawn() && header()->height() == compact_height;
  }));
}

// Downloads is always there, and with no downloads opens the folders'
// tabs, pointing at site info.
IN_PROC_BROWSER_TEST_F(SidebarHeaderSiteActionsBrowserTest,
                       DownloadsTileOpensTheDownloads) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), embedded_test_server()->GetURL("a.test", "/title1.html")));
  views::BubbleDialogDelegateView* bubble = OpenPageInfo(browser(), header());
  ASSERT_TRUE(bubble);
  auto* downloads = views::Button::AsButton(FindByElementId(
      bubble->GetContentsView(), SiteActionsView::kDownloadsTileElementId));
  ASSERT_TRUE(downloads);
  Click(downloads);
  views::View* site_info = header()->site_info_button_for_testing();
  EXPECT_TRUE(base::test::RunUntil([&] {
    for (views::Widget* widget : views::Widget::GetAllOwnedWidgets(
             browser_view()->GetWidget()->GetNativeView())) {
      views::BubbleDialogDelegate* delegate =
          widget->widget_delegate()
              ? widget->widget_delegate()->AsBubbleDialogDelegate()
              : nullptr;
      if (widget->IsVisible() && delegate &&
          delegate->GetAnchorView() == site_info &&
          !PageInfoBubbleViewBase::GetPageInfoBubbleForTesting(
              browser()->tab_strip_model()->GetActiveWebContents())) {
        return true;
      }
    }
    return false;
  }));
  // A bubble, not chrome://downloads.
  EXPECT_EQ(browser()->tab_strip_model()->count(), 1);
}

IN_PROC_BROWSER_TEST_F(SidebarHeaderSiteActionsBrowserTest,
                       ExtensionsMenuTileOpensTheMenu) {
  ASSERT_TRUE(LoadPopupExtension());
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), embedded_test_server()->GetURL("a.test", "/title1.html")));
  views::BubbleDialogDelegateView* bubble = OpenPageInfo(browser(), header());
  ASSERT_TRUE(bubble);
  auto* menu_tile = views::Button::AsButton(
      FindByElementId(bubble->GetContentsView(),
                      SiteActionsView::kExtensionsMenuTileElementId));
  ASSERT_TRUE(menu_tile);
  Click(menu_tile);
  // The menu, a bubble pointing at site info; the popup closed.
  views::View* site_info = header()->site_info_button_for_testing();
  content::WebContents* contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  EXPECT_TRUE(base::test::RunUntil([&] {
    if (PageInfoBubbleViewBase::GetPageInfoBubbleForTesting(contents)) {
      return false;
    }
    for (views::Widget* widget : views::Widget::GetAllOwnedWidgets(
             browser_view()->GetWidget()->GetNativeView())) {
      views::BubbleDialogDelegate* bubble =
          widget->widget_delegate()
              ? widget->widget_delegate()->AsBubbleDialogDelegate()
              : nullptr;
      if (widget->IsVisible() && bubble &&
          bubble->GetAnchorView() == site_info) {
        return true;
      }
    }
    return false;
  }));
  // In page info's look: its parts are cards, with no separator between.
  ASSERT_TRUE(ExtensionsMenuView::IsShowing());
  views::View* menu = ExtensionsMenuView::GetExtensionsMenuViewForTesting();
  ASSERT_TRUE(menu);
  int cards = 0;
  for (views::View* child : menu->children()) {
    if (views::IsViewClass<views::Separator>(child)) {
      EXPECT_FALSE(child->GetVisible());
    } else if (child->GetVisible()) {
      EXPECT_TRUE(child->GetBackground());
      EXPECT_TRUE(child->layer());
      ++cards;
    }
  }
  EXPECT_EQ(cards, 2);
  // The list's scroller is opaque, in the card's color as it shows over the
  // bubble, and has no side margin, so a row's hover spans the card.
  views::ScrollView* list = nullptr;
  for (views::View* child : menu->children()) {
    list = list ? list : views::AsViewClass<views::ScrollView>(child);
  }
  ASSERT_TRUE(list);
  std::optional<ui::ColorVariant> color = list->GetBackgroundColor();
  ASSERT_TRUE(color);
  EXPECT_EQ(SkColorGetA(color->ResolveToSkColor(list->GetColorProvider())),
            0xFFu);
  EXPECT_EQ(list->contents()->GetInsets().left(), 0);
  EXPECT_EQ(list->contents()->GetInsets().right(), 0);
  // A row's icon lines up with the headings' text, 14 in; its buttons'
  // hovers are rounded, inside the card.
  const gfx::Rect card = list->GetBoundsInScreen();
  views::View* row = nullptr;
  std::vector<views::View*> pending = {list};
  while (!pending.empty() && !row) {
    views::View* view = pending.back();
    pending.pop_back();
    if (views::IsViewClass<ExtensionMenuItemView>(view)) {
      row = view;
    }
    for (views::View* child : view->children()) {
      pending.push_back(child);
    }
  }
  ASSERT_TRUE(row);
  ASSERT_TRUE(RunUntilLaidOut(browser_view(), [&] { return row->width() > 0; }));
  for (views::View* child : row->children()) {
    auto* button = views::AsViewClass<HoverButton>(child);
    ASSERT_TRUE(button);
    const gfx::Rect bounds = button->GetBoundsInScreen();
    EXPECT_GE(bounds.x(), card.x() + 6);
    EXPECT_LE(bounds.right(), card.right() - 6);
    SkRRect rrect;
    views::HighlightPathGenerator* generator =
        button->GetProperty(views::kHighlightPathGeneratorKey);
    ASSERT_TRUE(generator);
    ASSERT_TRUE(generator->GetHighlightPath(button).isRRect(&rrect));
    EXPECT_EQ(rrect.getSimpleRadii().x(), 8);
  }
  views::View* primary = row->children().front();
  EXPECT_EQ(primary->GetBoundsInScreen().x() + primary->GetInsets().left(),
            card.x() + 14);
  // The same room above the first heading as beside it, and below the last
  // row as beside it; "Manage extensions" the same on every side.
  views::View* heading = list->contents()->children().front()->children().front();
  for (views::View* section : list->contents()->children()) {
    if (section->GetVisible()) {
      heading = section->children().front();
      break;
    }
  }
  EXPECT_EQ(heading->GetBoundsInScreen().y() + heading->GetInsets().top(),
            card.y() + 14);
  EXPECT_EQ(heading->GetInsets().left(), 14);
  EXPECT_EQ(card.bottom() - row->GetBoundsInScreen().bottom(), 6);
  for (views::View* child : menu->children()) {
    if (child->GetVisible() && views::IsViewClass<HoverButton>(child)) {
      EXPECT_EQ(child->GetInsets(), gfx::Insets(14));
    }
  }
}

// With the toolbar shown (#50), the pinned address buttons are in its address
// field, unpinned there as in the pill, and the toolbar's site info has the
// actions' tiles; hidden again, the buttons are back in the pill.
IN_PROC_BROWSER_TEST_F(SidebarHeaderSiteActionsBrowserTest,
                       AddressActionsInTheToolbar) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), embedded_test_server()->GetURL("a.test", "/title1.html")));
  PrefService* prefs = browser()->GetProfile()->GetPrefs();
  SetInAddress(*prefs, AddressAction::kCopyLink, true);
  SetInAddress(*prefs, AddressAction::kShare, true);
  prefs->SetBoolean(prefs::kShowToolbar, true);
  ASSERT_TRUE(header()->StylesToolbar());
  LocationBarView* location_bar =
      BrowserView::GetBrowserViewForBrowser(browser())->toolbar()
          ->location_bar_view();
  ASSERT_TRUE(location_bar);

  views::ImageButton* copy_link = header()->copy_link_button_for_testing();
  views::ImageButton* share =
      header()->address_action_button_for_testing(AddressAction::kShare);
  ASSERT_TRUE(share);
  EXPECT_TRUE(location_bar->Contains(copy_link));
  EXPECT_TRUE(location_bar->Contains(share));
  ASSERT_TRUE(RunUntilLaidOut(browser_view(), [&] {
    return copy_link->IsDrawn() && share->IsDrawn() &&
           location_bar->GetBoundsInScreen().Contains(
               copy_link->GetBoundsInScreen());
  }));
  // Share before Copy Link, as in the pill.
  EXPECT_LT(share->GetBoundsInScreen().x(), copy_link->GetBoundsInScreen().x());

  // Unpinned from its button there.
  auto* menu =
      static_cast<AddressActionMenu*>(share->context_menu_controller());
  ASSERT_TRUE(menu);
  menu->ExecuteCommand(AddressActionMenu::kToggleCommandId, 0);
  EXPECT_FALSE(IsInAddress(*prefs, AddressAction::kShare));
  EXPECT_FALSE(share->GetVisible());

  // The address field's site icon opens site info, with the tiles.
  LocationIconView* icon = location_bar->location_icon_view();
  ASSERT_TRUE(RunUntilLaidOut(browser_view(), [&] { return icon->IsDrawn(); }));
  Click(icon);
  content::WebContents* contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(base::test::RunUntil([&] {
    return PageInfoBubbleViewBase::GetPageInfoBubbleForTesting(contents);
  }));
  views::BubbleDialogDelegateView* bubble =
      PageInfoBubbleViewBase::GetPageInfoBubbleForTesting(contents);
  EXPECT_TRUE(FindByElementId(bubble->GetContentsView(),
                              SiteActionsView::kCopyLinkTileElementId));
  EXPECT_TRUE(FindByElementId(bubble->GetContentsView(),
                              SiteActionsView::kShareTileElementId));
  EXPECT_EQ(header()->GetSiteInfoAnchorView(), icon);
  bubble->GetWidget()->CloseNow();

  // The toolbar hidden: back in the pill.
  prefs->SetBoolean(prefs::kShowToolbar, false);
  EXPECT_TRUE(header()->Contains(copy_link));
  EXPECT_TRUE(header()->Contains(share));
  ASSERT_TRUE(RunUntilLaidOut(browser_view(),
                              [&] { return copy_link->IsDrawn(); }));
}

// Site info has every address action as a tile (Translate and Compass Shield
// too); a right click pins one to the address or unpins it, and the address
// follows (docs/design/command-bar.md, "Address actions").
IN_PROC_BROWSER_TEST_F(SidebarHeaderSiteActionsBrowserTest,
                       AddressActionsPinAndUnpin) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), embedded_test_server()->GetURL("a.test", "/title1.html")));
  PrefService* prefs = browser()->GetProfile()->GetPrefs();
  // A new profile has nothing pinned; as an older profile's defaults.
  SetInAddress(*prefs, AddressAction::kCopyLink, true);
  SetInAddress(*prefs, AddressAction::kShield, true);
  auto toggle = [](views::View* view) {
    auto* menu =
        static_cast<AddressActionMenu*>(view->context_menu_controller());
    ASSERT_TRUE(menu);
    menu->ExecuteCommand(AddressActionMenu::kToggleCommandId, 0);
  };

  views::BubbleDialogDelegateView* bubble = OpenPageInfo(browser(), header());
  ASSERT_TRUE(bubble);
  for (ui::ElementIdentifier id :
       {SiteActionsView::kPinTileElementId,
        SiteActionsView::kScreenshotTileElementId,
        SiteActionsView::kShareTileElementId,
        SiteActionsView::kCopyLinkTileElementId,
        SiteActionsView::kTranslateTileElementId,
        SiteActionsView::kShieldTileElementId}) {
    views::View* tile = FindByElementId(bubble->GetContentsView(), id);
    ASSERT_TRUE(tile) << id;
    EXPECT_TRUE(tile->context_menu_controller()) << id;
  }
  // Share isn't in the address until it's pinned from its tile.
  views::ImageButton* share =
      header()->address_action_button_for_testing(AddressAction::kShare);
  ASSERT_TRUE(share);
  EXPECT_FALSE(share->GetVisible());
  toggle(FindByElementId(bubble->GetContentsView(),
                         SiteActionsView::kShareTileElementId));
  EXPECT_TRUE(IsInAddress(*prefs, AddressAction::kShare));
  bubble->GetWidget()->CloseNow();
  ASSERT_TRUE(RunUntilLaidOut(browser_view(), [&] { return share->IsDrawn(); }));

  // Copy Link is, until its button's menu unpins it; its tile stays.
  views::ImageButton* copy_link = header()->copy_link_button_for_testing();
  ASSERT_TRUE(RunUntilLaidOut(browser_view(),
                              [&] { return copy_link->IsDrawn(); }));
  toggle(copy_link);
  EXPECT_FALSE(IsInAddress(*prefs, AddressAction::kCopyLink));
  EXPECT_FALSE(copy_link->GetVisible());

  // Compass Shield unpinned: its tile opens the panel, at site info.
  toggle(header()->shield_button_for_testing());
  EXPECT_FALSE(header()->shield_button_for_testing()->GetVisible());
  bubble = OpenPageInfo(browser(), header());
  ASSERT_TRUE(bubble);
  auto* shield_tile = views::Button::AsButton(FindByElementId(
      bubble->GetContentsView(), SiteActionsView::kShieldTileElementId));
  ASSERT_TRUE(shield_tile);
  ASSERT_TRUE(shield_tile->GetEnabled());
  Click(shield_tile);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return header()->shield_button_for_testing()->panel_widget_for_testing();
  }));
  EXPECT_EQ(header()
                ->shield_button_for_testing()
                ->panel_widget_for_testing()
                ->widget_delegate()
                ->AsBubbleDialogDelegate()
                ->GetAnchorView(),
            header()->site_info_button_for_testing());
  header()->shield_button_for_testing()->ClosePanel();

  // Pin Tab's button follows the tab however it's pinned: here a move in
  // the space, as a drag makes.
  SetInAddress(*prefs, AddressAction::kPinTab, true);
  views::ImageButton* pin =
      header()->address_action_button_for_testing(AddressAction::kPinTab);
  ASSERT_TRUE(pin);
  ASSERT_TRUE(RunUntilLaidOut(browser_view(), [&] { return pin->IsDrawn(); }));
  EXPECT_EQ(l10n_util::GetStringUTF16(IDS_COMPASS_COMMAND_BAR_PIN_TAB),
            pin->GetTooltipText());
  WindowFeatures* features = WindowFeatures::From(browser());
  SpaceModel& space = features->space_model();
  SidebarNode* entry =
      features->tab_strip_bridge().GetNode(browser()->GetActiveTabInterface());
  ASSERT_TRUE(entry);
  ASSERT_TRUE(space.CanMove(entry, space.pinned_root()));
  space.Move(entry, space.pinned_root(), 0);
  EXPECT_TRUE(base::test::RunUntil([&] {
    return pin->GetTooltipText() ==
           l10n_util::GetStringUTF16(IDS_COMPASS_COMMAND_BAR_UNPIN_TAB);
  }));
}

IN_PROC_BROWSER_TEST_F(SidebarHeaderSiteActionsBrowserTest, PinTilePinsTheTab) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), embedded_test_server()->GetURL("a.test", "/title1.html")));
  WindowFeatures* features = WindowFeatures::From(browser());
  ASSERT_TRUE(features && features->has_tab_strip_bridge());
  auto active_node = [&] {
    return features->tab_strip_bridge().GetNode(
        browser()->GetActiveTabInterface());
  };
  ASSERT_TRUE(active_node());
  ASSERT_FALSE(features->space_model().pinned_root()->Contains(active_node()));

  views::BubbleDialogDelegateView* bubble = OpenPageInfo(browser(), header());
  ASSERT_TRUE(bubble);
  auto* pin = views::Button::AsButton(FindByElementId(
      bubble->GetContentsView(), SiteActionsView::kPinTileElementId));
  ASSERT_TRUE(pin);
  ASSERT_TRUE(pin->GetEnabled());
  Click(pin);
  EXPECT_TRUE(features->space_model().pinned_root()->Contains(active_node()));

  // Again: Unpin.
  content::WebContents* contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(base::test::RunUntil([&] {
    return !PageInfoBubbleViewBase::GetPageInfoBubbleForTesting(contents);
  }));
  bubble = OpenPageInfo(browser(), header());
  ASSERT_TRUE(bubble);
  pin = views::Button::AsButton(FindByElementId(
      bubble->GetContentsView(), SiteActionsView::kPinTileElementId));
  ASSERT_TRUE(pin);
  Click(pin);
  EXPECT_FALSE(features->space_model().pinned_root()->Contains(active_node()));
}

// Dark mode for the site is a tile in site info (docs/design/dark-mode.md):
// a moon turns it on, then a sun turns it off.
IN_PROC_BROWSER_TEST_F(SidebarHeaderSiteActionsBrowserTest,
                       DarkModeTileTogglesTheSite) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), embedded_test_server()->GetURL("a.test", "/title1.html")));
  content::WebContents* contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_FALSE(dark_mode::IsEnabledFor(contents));

  for (const bool turn_on : {true, false}) {
    ASSERT_TRUE(base::test::RunUntil([&] {
      return !PageInfoBubbleViewBase::GetPageInfoBubbleForTesting(contents);
    }));
    views::BubbleDialogDelegateView* bubble =
        OpenPageInfo(browser(), header());
    ASSERT_TRUE(bubble);
    auto* tile = views::Button::AsButton(FindByElementId(
        bubble->GetContentsView(), SiteActionsView::kDarkModeTileElementId));
    ASSERT_TRUE(tile);
    ASSERT_TRUE(tile->GetEnabled());
    EXPECT_EQ(tile->GetTooltipText(),
              turn_on ? u"Dark Mode for This Site"
                      : u"Turn Off Dark Mode for This Site");
    Click(tile);
    EXPECT_EQ(dark_mode::IsEnabledFor(contents), turn_on);
  }
}

// Animated, as in the app: the extensions container animates its size.
class SidebarHeaderAnimatedBrowserTest : public SidebarHeaderBrowserTest {
 protected:
  SidebarHeaderAnimatedBrowserTest()
      : SidebarHeaderBrowserTest(
            gfx::Animation::RichAnimationRenderMode::FORCE_ENABLED) {}

  // An extension with an action, kept in the profile so it loads again
  // after the restart.
  base::FilePath WriteExtension() {
    base::ScopedAllowBlockingForTesting allow_blocking;
    base::FilePath dir =
        browser()->GetProfile()->GetPath().AppendASCII("pinned_extension");
    EXPECT_TRUE(base::CreateDirectory(dir));
    EXPECT_TRUE(base::WriteFile(dir.AppendASCII("manifest.json"), R"({
      "name": "Pinned", "version": "1", "manifest_version": 3,
      "action": {}
    })"));
    return dir;
  }
};

// With the toolbar, as the sidebar collapses and expands (animated, as in
// the app): the toggle stays in place, the collapse button handing over to
// the toolbar's expand button, and nothing goes under the caption buttons.
IN_PROC_BROWSER_TEST_F(SidebarHeaderAnimatedBrowserTest,
                       ToolbarToggleStaysInPlace) {
  browser()->GetProfile()->GetPrefs()->SetBoolean(prefs::kShowToolbar, true);
  ToolbarView* toolbar = browser_view_impl()->toolbar();
  views::Widget* widget = browser_view()->GetWidget();
  ASSERT_TRUE(RunUntilLaidOut(browser_view(), [&] {
    return toolbar->IsDrawn() && toolbar->height() > 0 &&
           header()->collapse_button_for_testing()->IsDrawn();
  }));
  widget->LayoutRootViewIfNecessary();
  const int toggle_x = header()
                           ->collapse_button_for_testing()
                           ->GetBoundsInScreen()
                           .CenterPoint()
                           .x();
  views::LabelButton* expand = header()->toolbar_expand_button_for_testing();
  ASSERT_TRUE(expand);
  views::View* back =
      browser_view_impl()->toolbar_button_provider()->GetBackButton();
  auto* region = FindDescendant<VerticalTabStripRegionView>(browser_view());
  ASSERT_TRUE(region);

  auto container = base::MakeRefCounted<gfx::AnimationContainer>();
  auto* controller = BrowserAnimationController::From(browser());
  controller->SetAnimationContainerForTesting(
      TabStripAnimations::kVerticalTabStrip, container.get());
  gfx::AnimationContainerTestApi test_api(container.get());

  auto play = [&](bool collapse) {
    SCOPED_TRACE(collapse ? "collapsing" : "expanding");
    region->RequestCollapse(collapse);
    for (int step = 0;
         step < 200 &&
         controller->IsAnimating(TabStripAnimations::kVerticalTabStrip);
         ++step) {
      test_api.IncrementTime(base::Milliseconds(10));
      widget->LayoutRootViewIfNecessary();
      SCOPED_TRACE(testing::Message() << "step " << step);
      const int window_x = widget->GetWindowBoundsInScreen().x();
      if (expand->IsDrawn()) {
        EXPECT_NEAR(expand->GetBoundsInScreen().CenterPoint().x(), toggle_x,
                    1);
        EXPECT_GE(expand->GetBoundsInScreen().x() - window_x,
                  compass::GetCaptionButtonsTrailingEdge(browser_view()));
        EXPECT_GE(back->GetBoundsInScreen().x(),
                  expand->GetBoundsInScreen().right());
      }
      if (back->IsDrawn()) {
        EXPECT_GE(back->GetBoundsInScreen().x() - window_x,
                  compass::GetCaptionButtonsTrailingEdge(browser_view()));
      }
    }
    EXPECT_FALSE(controller->IsAnimating(TabStripAnimations::kVerticalTabStrip));
    widget->LayoutRootViewIfNecessary();
  };
  play(true);
  EXPECT_TRUE(expand->IsDrawn());
  play(false);
  EXPECT_FALSE(expand->IsDrawn());
  play(true);
  EXPECT_TRUE(expand->IsDrawn());
  EXPECT_NEAR(expand->GetBoundsInScreen().CenterPoint().x(), toggle_x, 1);
}

IN_PROC_BROWSER_TEST_F(SidebarHeaderAnimatedBrowserTest,
                       PRE_PinnedExtensionShowsAtStartup) {
  scoped_refptr<const extensions::Extension> extension =
      extensions::ChromeTestExtensionLoader(browser()->GetProfile())
          .LoadExtension(WriteExtension());
  ASSERT_TRUE(extension);
  // Test builds may pin new extensions already.
  ToolbarActionsModel* model = ToolbarActionsModel::Get(browser()->GetProfile());
  if (!model->IsActionPinned(extension->id())) {
    model->SetActionVisibility(extension->id(), true);
  }
}

// Already pinned when the window opens, the icon starts at zero width. The
// container only grows into the space its parent says is available: its
// slot's own size would keep it there.
IN_PROC_BROWSER_TEST_F(SidebarHeaderAnimatedBrowserTest,
                       PinnedExtensionShowsAtStartup) {
  views::View* extensions = toolbar_controls()[0];
  ToolbarActionView* icon = nullptr;
  EXPECT_TRUE(RunUntilLaidOut(browser_view(), [&] {
    icon = FindDescendant<ToolbarActionView>(extensions);
    return icon && icon->IsDrawn() && icon->width() > 0;
  }));
  ASSERT_TRUE(icon);
  EXPECT_TRUE(
      header()->GetBoundsInScreen().Contains(icon->GetBoundsInScreen()));
}

}  // namespace
}  // namespace compass
