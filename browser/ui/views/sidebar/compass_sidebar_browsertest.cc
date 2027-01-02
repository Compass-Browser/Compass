// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include <algorithm>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/numerics/safe_conversions.h"
#include "base/path_service.h"
#include "base/run_loop.h"
#include "base/task/sequenced_task_runner.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/stringprintf.h"
#include "base/strings/utf_string_conversions.h"
#include "base/test/bind.h"
#include "base/test/run_until.h"
#include "base/threading/thread_restrictions.h"
#include "base/time/time.h"
#include "base/values.h"
#include "build/build_config.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/devtools/devtools_window_testing.h"
#include "chrome/browser/extensions/chrome_test_extension_loader.h"
#include "chrome/browser/performance_manager/policies/memory_saver_mode_policy.h"
#include "chrome/browser/infobars/confirm_infobar_creation_allowlist.h"
#include "chrome/browser/infobars/simple_alert_infobar_creator.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/profiles/profile_test_util.h"
#include "chrome/browser/sessions/tab_restore_service_factory.h"
#include "chrome/browser/ui/animation/browser_animation_controller.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_window/public/profile_browser_collection.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/browser/ui/side_panel/side_panel_entry_id.h"
#include "chrome/browser/ui/side_panel/side_panel_entry_key.h"
#include "chrome/browser/ui/side_panel/side_panel_ui.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/vertical_tab_strip_state.h"
#include "chrome/browser/ui/view_ids.h"
#include "chrome/browser/ui/views/animations/tab_strip_animations.h"
#include "chrome/browser/ui/views/frame/app_menu_button.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/browser_widget.h"
#include "chrome/browser/ui/views/toolbar/toolbar_view.h"
#include "chrome/browser/ui/views/frame/contents_container_view.h"
#include "chrome/browser/ui/views/frame/contents_web_view.h"
#include "chrome/browser/ui/views/frame/custom_corners_background.h"
#include "chrome/browser/ui/views/frame/multi_contents_view.h"
#include "chrome/browser/ui/views/frame/multi_contents_view_mini_toolbar.h"
#include "chrome/browser/ui/views/frame/vertical_tab_strip_region_view.h"
#include "chrome/browser/ui/views/side_panel/side_panel.h"
#include "chrome/browser/ui/views/tabs/common/tab_strip_view.h"
#include "chrome/browser/ui/views/tabs/hovercard/fade_label_view.h"
#include "chrome/browser/ui/views/tabs/hovercard/tab_hover_card_bubble_view.h"
#include "chrome/browser/ui/views/tabs/vertical/vertical_tab_strip_bottom_container.h"
#include "chrome/browser/ui/zoom/chrome_zoom_level_prefs.h"
#include "chrome/common/chrome_constants.h"
#include "chrome/common/chrome_paths.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "components/performance_manager/public/user_tuning/prefs.h"
#include "chrome/browser/ui/tabs/vertical_tab_strip_state_controller.h"
#include "chrome/browser/ui/views/tabs/vertical/vertical_tab_strip_expand_on_hover_lock.h"
#include "components/prefs/pref_service.h"
#include "components/sessions/core/tab_restore_service.h"
#include "content/public/browser/host_zoom_map.h"
#include "content/public/browser/web_contents_delegate.h"
#include "third_party/blink/public/common/input/web_gesture_event.h"
#include "third_party/blink/public/common/input/web_input_event.h"
#include "third_party/blink/public/common/input/web_mouse_wheel_event.h"
#include "third_party/blink/public/common/page/page_zoom.h"
#include "compass/browser/ui/views/frame/title_bar_auto_hide.h"
#if BUILDFLAG(IS_MAC)
#include "ui/views/controls/menu/menu_cocoa_watcher_mac.h"
#endif
#if BUILDFLAG(IS_WIN)
#include "ui/aura/window.h"
#endif
#include "chrome/test/base/ui_test_utils.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/test/button_test_api.h"
#include "ui/views/test/views_test_utils.h"
#include "components/infobars/content/content_infobar_manager.h"
#include "components/infobars/core/infobar_delegate.h"
#include "content/public/browser/render_widget_host.h"
#include "content/public/browser/render_widget_host_view.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_ui.h"
#include "content/public/browser/web_ui_controller.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "extensions/common/extension.h"
#include "net/test/embedded_test_server/controllable_http_response.h"
#include "ui/native_theme/mock_os_settings_provider.h"
#include "ui/native_theme/native_theme.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "compass/browser/ui/views/frame/load_bar.h"
#include "compass/browser/sidebar/space_list.h"
#include "compass/browser/sidebar/space_model.h"
#include "compass/browser/prefs/compass_prefs.h"
#include "compass/browser/ui/compass_command_ids.h"
#include "compass/browser/ui/views/command_bar/command_bar.h"
#include "compass/browser/ui/views/frame/content_frame.h"
#include "compass/browser/ui/views/frame/window_frame.h"
#include "compass/browser/ui/views/tab_switcher/tab_switcher.h"
#include "compass/browser/ui/views/tab_switcher/tab_switcher_view.h"
#include "compass/browser/window_sync/undo_close.h"
#include "compass/browser/ui/views/sidebar/sidebar_context_menu.h"
#include "compass/browser/ui/views/sidebar/sidebar_hover_card.h"
#include "compass/browser/ui/views/sidebar/tab_preview_view.h"
#include "compass/browser/ui/views/archive_bubble/archive_bubble.h"
#include "compass/browser/ui/views/space_editor_bubble/space_editor_bubble.h"
#include "compass/browser/live_folders/live_plugin_package.h"
#include "compass/browser/ui/live_folders/live_folder_service.h"
#include "compass/browser/ui/live_folders/live_plugin_registry.h"
#include "compass/browser/ui/live_folders/tab_preview_service.h"
#include "net/dns/mock_host_resolver.h"
#include "net/test/embedded_test_server/http_request.h"
#include "net/test/embedded_test_server/http_response.h"
#include "ui/views/controls/label.h"
#include "compass/browser/ui/views/sidebar/sidebar_swap.h"
#include "compass/browser/ui/views/sidebar/sidebar_tint.h"
#include "compass/browser/ui/views/sidebar/space_icon_image.h"
#include "compass/browser/ui/views/node_look_bubble/node_look_bubble.h"
#include "compass/browser/ui/views/sidebar/compass_sidebar_view.h"
#include "compass/browser/ui/webui/sidebar/compass_sidebar_ui.h"
#include "compass/browser/sidebar/sidebar_store.h"
#include "compass/browser/window_sync/empty_tab.h"
#include "compass/browser/window_sync/space_directory.h"
#include "compass/browser/window_sync/space_service.h"
#include "compass/browser/window_sync/tab_hibernation_hooks.h"
#include "compass/browser/window_sync/window_features.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/base/accelerators/accelerator.h"
#include "ui/base/base_window.h"
#include "ui/base/hit_test.h"
#include "ui/base/models/menu_model.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/events/event.h"
#include "components/tabs/public/tab_interface.h"
#include "ui/events/event_constants.h"
#include "ui/events/event_utils.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/compositor/layer.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/animation/animation_container.h"
#include "ui/gfx/animation/animation_test_api.h"
#include "ui/events/types/scroll_types.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/point_f.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/rounded_corners_f.h"
#include "ui/views/controls/resize_area.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"
#include "ui/views/window/non_client_view.h"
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

// Waits until the sidebar page has rendered |count| tab rows.
constexpr char kWaitForTabRows[] = R"(
  (async (count) => {
    const rows = () => document.querySelector('compass-sidebar-app')
        ?.shadowRoot?.querySelectorAll('.tab') ?? [];
    while (rows().length !== count) {
      await new Promise(r => setTimeout(r, 20));
    }
    return [...rows()].map(r => r.title);
  })($1))";

// Runs |script| in the open space editor's page (the bubble's, which
// ShowSpaceEditorBubble() opened), with |root|, its element's shadow root,
// and |until|. Its value is the script's.
content::EvalJsResult InSpaceEditor(std::string_view script) {
  content::WebContents* editor = GetSpaceEditorContentsForTesting();
  CHECK(editor);
  return content::EvalJs(editor, base::StrCat({R"(
    (async () => {
      const until = async (f) => {
        while (!f()) await new Promise(r => setTimeout(r, 20));
        return f();
      };
      const root = await until(() => document.querySelector(
          'compass-space-editor-app')?.shadowRoot);
      )", script, R"(
    })())"}));
}

// Opens the space editor with |open|, a script on the sidebar's page (a
// right-click on a space's button, a double-click on the name), and waits
// for its page. One that's open closes first, so its page isn't taken for
// the new one.
[[nodiscard]] bool OpenSpaceEditor(content::WebContents* sidebar,
                                   std::string_view open) {
  if (content::WebContents* editor = GetSpaceEditorContentsForTesting()) {
    content::ExecuteScriptAsync(
        editor,
        "document.dispatchEvent(new KeyboardEvent('keydown', "
        "{key: 'Escape'}));");
    if (!base::test::RunUntil(
            [] { return !GetSpaceEditorContentsForTesting(); })) {
      return false;
    }
  }
  if (!content::ExecJs(sidebar, base::StrCat({R"(
        (async () => {
          const root =
              document.querySelector('compass-sidebar-app').shadowRoot;
          )", open, R"(
        })())"}))) {
    return false;
  }
  return base::test::RunUntil(
             [] { return !!GetSpaceEditorContentsForTesting(); }) &&
         content::WaitForLoadStop(GetSpaceEditorContentsForTesting());
}

// |open| for OpenSpaceEditor(): a right-click on the |index|th space's
// button, once there is one.
std::string RightClickSpace(int index) {
  return base::StringPrintf(R"(
      while (!root.querySelectorAll('.space')[%d]) {
        await new Promise(r => setTimeout(r, 20));
      }
      root.querySelectorAll('.space')[%d].dispatchEvent(new MouseEvent(
          'contextmenu', {bubbles: true, cancelable: true, composed: true}));)",
                            index, index);
}

constexpr char kDoubleClickSpaceName[] = R"(
      root.querySelector('#spaceName').dispatchEvent(new MouseEvent(
          'dblclick', {bubbles: true, composed: true}));)";

class CompassSidebarBrowserTest : public InProcessBrowserTest {
 protected:
  // Motions end as they start. With frames (an unlocked screen), Reset()
  // would end a running motion without stopping its animator, whose next
  // frame then fails a CHECK.
  CompassSidebarBrowserTest()
      : CompassSidebarBrowserTest(
            gfx::Animation::RichAnimationRenderMode::FORCE_DISABLED) {}
  explicit CompassSidebarBrowserTest(
      gfx::Animation::RichAnimationRenderMode mode)
      : animation_mode_(
            gfx::AnimationTestApi::SetRichAnimationRenderMode(mode)) {}

  gfx::AnimationTestApi::RenderModeResetter animation_mode_;

  views::View* browser_view() {
    return BrowserView::GetBrowserViewForBrowser(browser());
  }

  CompassSidebarView* sidebar() {
    return FindDescendant<CompassSidebarView>(browser_view());
  }

  content::WebContents* sidebar_contents() {
    content::WebContents* contents = sidebar()->GetWebContents();
    EXPECT_TRUE(content::WaitForLoadStop(contents));
    return contents;
  }
};

// A long Pinned and Today scroll together, one under the other: shrunk to
// fit, Pinned's entries spilled over Today's header, and the space's name
// lost height (the gap above Pinned changed between spaces). Scrollbars are
// thin on a transparent track.
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, LongPinnedScrollsWithToday) {
  SpaceModel& model = WindowFeatures::From(browser())->space_model();
  for (int i = 0; i < 60; ++i) {
    model.AddTab(model.pinned_root(), model.pinned_root()->children().size(),
                 GURL("https://pinned" + base::NumberToString(i) + ".test/"),
                 u"Pinned " + base::NumberToString16(i));
  }
  content::WebContents* contents = sidebar_contents();
  ASSERT_TRUE(content::ExecJs(contents, content::JsReplace(R"(
    (async () => {
      const r = () => document.querySelector('compass-sidebar-app').shadowRoot;
      while (r().querySelectorAll('#pinned .tab').length < $1) {
        await new Promise(resolve => setTimeout(resolve, 20));
      }
    })())", 60)));
  constexpr char kLayout[] = R"(
    (() => {
      const r = document.querySelector('compass-sidebar-app').shadowRoot;
      const sections = r.querySelector('#sections');
      // The list's own Pinned, then Today's header (the only one), where
      // layout puts them (entries glide there: their boxes may still be on
      // their way).
      const pinned = sections.querySelector(':scope > #pinned');
      const header = sections.querySelector(':scope > .section-header');
      const style = getComputedStyle(sections);
      // All of Pinned's entries, not just its box (they spilled out of it).
      // The space's name keeps its height beside a long list.
      const name = r.querySelector('#spacePane > #spaceName');
      return [header.offsetTop >= pinned.offsetTop + pinned.scrollHeight,
              sections.scrollHeight > sections.clientHeight,
              style.scrollbarColor.endsWith('rgba(0, 0, 0, 0)'),
              name.offsetHeight >= name.scrollHeight];
    })())";
  EXPECT_EQ(content::EvalJs(contents, kLayout),
            base::ListValue().Append(true).Append(true).Append(true).Append(
                true));
}

// A pinned URL may be another person's (a room) or come from sync. One that's
// a script never runs in the page the tab shows: double-clicking the favicon,
// which goes back to a web address, does nothing.
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, PinnedScriptsDontRun) {
  ASSERT_TRUE(embedded_test_server()->Start());
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), embedded_test_server()->GetURL("/title1.html")));
  WindowFeatures* features = WindowFeatures::From(browser());
  SpaceModel& model = features->space_model();
  tabs::TabInterface* tab = browser()->tab_strip_model()->GetActiveTab();
  SidebarNode* node = features->tab_strip_bridge().GetShownNode(tab);
  ASSERT_TRUE(node);
  chrome::ExecuteCommand(browser(), IDC_WINDOW_PIN_TAB);
  ASSERT_TRUE(model.pinned_root()->Contains(node));

  content::WebContents* contents = sidebar_contents();
  auto go_back_to = [&](const GURL& url) {
    model.SetSavedUrl(node, url, u"Saved");
    return content::EvalJs(contents, content::JsReplace(R"(
      new Promise(resolve => {
        const check = () => {
          const icon = document.querySelector('compass-sidebar-app').shadowRoot
              .querySelector('.favicon[away][data-node-id="' + $1 + '"]');
          if (!icon) {
            setTimeout(check, 20);
            return;
          }
          icon.dispatchEvent(
              new MouseEvent('dblclick', {bubbles: true, composed: true}));
          resolve(true);
        };
        check();
      }))", node->id().AsLowercaseString()));
  };
  ASSERT_EQ(true, go_back_to(GURL("javascript:void(localStorage.ran = 1)")));
  // A web address after it does go; by then the script would have run.
  const GURL home = embedded_test_server()->GetURL("/title2.html");
  ASSERT_EQ(true, go_back_to(home));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return tab->GetContents()->GetLastCommittedURL() == home; }));
  EXPECT_EQ(true, content::EvalJs(tab->GetContents(),
                                  "localStorage.getItem('ran') === null"));
}

// Each space's entries keep their scroll position: the new space's showed
// the old one's, and jumped to it as its preview made way.
// Cmd+D (Ctrl+D) and the Tab menu's Pin Tab pin the active tab in the
// sidebar, and unpin it to the top of Today (issue #13). Upstream's own
// pinned flag stays off.
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, PinTabCommandPinsAndUnpins) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), GURL("data:text/html,<title>Pin me</title>")));
  WindowFeatures* features = WindowFeatures::From(browser());
  SpaceModel& model = features->space_model();
  tabs::TabInterface* tab = browser()->tab_strip_model()->GetActiveTab();
  SidebarNode* node = features->tab_strip_bridge().GetShownNode(tab);
  ASSERT_TRUE(node);
  ASSERT_TRUE(model.today_root()->Contains(node));

  chrome::ExecuteCommand(browser(), IDC_WINDOW_PIN_TAB);
  EXPECT_TRUE(model.pinned_root()->Contains(node));
  EXPECT_EQ(model.pinned_root()->children().back().get(), node);
  EXPECT_EQ(browser()->tab_strip_model()->GetActiveTab(), tab);
  EXPECT_FALSE(browser()->tab_strip_model()->IsTabPinned(
      browser()->tab_strip_model()->active_index()));

  chrome::ExecuteCommand(browser(), IDC_WINDOW_PIN_TAB);
  EXPECT_FALSE(model.pinned_root()->Contains(node));
  EXPECT_EQ(model.today_root()->children().front().get(), node);
  EXPECT_EQ(browser()->tab_strip_model()->GetActiveTab(), tab);
}

IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, SpacesKeepTheirScroll) {
  WindowFeatures* features = WindowFeatures::From(browser());
  SpaceModel* home = &features->space_model();
  SpaceModel* work = features->service().space_list().AddSpace(1, u"Work");
  for (SpaceModel* space : {home, work}) {
    for (int i = 0; i < 60; ++i) {
      space->AddTab(space->pinned_root(),
                    space->pinned_root()->children().size(),
                    GURL("https://pinned" + base::NumberToString(i) + ".test/"),
                    u"Pinned " + base::NumberToString16(i));
    }
  }
  content::WebContents* contents = sidebar_contents();
  // The window's space once its switch has ended and its 60 rows are there,
  // how far its entries are scrolled, and how far the preview of the space
  // on |side| shows its own.
  constexpr char kShown[] = R"(
    (async (side) => {
      const app = document.querySelector('compass-sidebar-app');
      const r = app.shadowRoot;
      const preview = () => r.querySelector(
          'compass-sidebar-preview[side=' + side + ']')?.shadowRoot;
      while (app.slide_ || r.querySelectorAll('#pinned .tab').length !== 60 ||
             preview()?.querySelectorAll('.tab').length !== 60) {
        await new Promise(resolve => setTimeout(resolve, 20));
      }
      await new Promise(resolve => requestAnimationFrame(resolve));
      await new Promise(resolve => requestAnimationFrame(resolve));
      return [app.spaces_.find(s => s.id === app.activeSpaceId_).name,
              r.querySelector('#sections').scrollTop,
              preview().querySelector('#sections').scrollTop];
    })($1))";
  ASSERT_EQ(content::EvalJs(contents, content::JsReplace(kShown, "next")),
            base::ListValue().Append("Home").Append(0).Append(0));
  ASSERT_TRUE(content::ExecJs(contents, R"(
    document.querySelector('compass-sidebar-app').shadowRoot
        .querySelector('#sections').scrollTop = 300;)"));

  // Work's entries start at the top; Home's preview shows Home's where they
  // were left.
  features->SwitchToSpace(*work);
  EXPECT_EQ(content::EvalJs(contents, content::JsReplace(kShown, "previous")),
            base::ListValue().Append("Work").Append(0).Append(300));
  // And Home's come back there.
  features->SwitchToSpace(*home);
  EXPECT_EQ(content::EvalJs(contents, content::JsReplace(kShown, "next")),
            base::ListValue().Append("Home").Append(300).Append(0));
}

// A new tab opened below the list's edge scrolls into sight.
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, NewTabScrollsIntoSight) {
  SpaceModel& model = WindowFeatures::From(browser())->space_model();
  for (int i = 0; i < 60; ++i) {
    model.AddTab(model.pinned_root(), model.pinned_root()->children().size(),
                 GURL("https://pinned" + base::NumberToString(i) + ".test/"),
                 u"Pinned " + base::NumberToString16(i));
  }
  content::WebContents* contents = sidebar_contents();
  // Whether the row with |title| is within the entries' view, once the list
  // has 60 pinned rows and that row; false if it doesn't show up in 5s.
  constexpr char kInSight[] = R"(
    (async (title) => {
      const app = document.querySelector('compass-sidebar-app');
      const r = app.shadowRoot;
      const sections = r.querySelector('#sections');
      const row = () => Array.from(r.querySelectorAll('#today .tab'))
          .find(tab => tab.textContent.includes(title));
      const inSight = () => {
        const view = sections.getBoundingClientRect();
        const rect = row().getBoundingClientRect();
        return rect.top >= view.top - 1 && rect.bottom <= view.bottom + 1;
      };
      const end = performance.now() + 5000;
      while (r.querySelectorAll('#pinned .tab').length !== 60 || !row() ||
             !inSight()) {
        if (row() && performance.now() > end) {
          return false;
        }
        await new Promise(resolve => setTimeout(resolve, 20));
      }
      return true;
    })($1))";
  // The first tab's row starts below the pinned ones, out of sight.
  ASSERT_TRUE(content::ExecJs(contents, R"(
    (async () => {
      const r = document.querySelector('compass-sidebar-app').shadowRoot;
      while (r.querySelectorAll('#pinned .tab').length !== 60) {
        await new Promise(resolve => setTimeout(resolve, 20));
      }
      r.querySelector('#sections').scrollTop = 0;
    })())"));
  EXPECT_EQ(content::EvalJs(contents, R"(
    (() => {
      const r = document.querySelector('compass-sidebar-app').shadowRoot;
      const sections = r.querySelector('#sections');
      return r.querySelector('#today').getBoundingClientRect().top >
          sections.getBoundingClientRect().bottom;
    })())"),
            true);

  ASSERT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
      browser(), GURL("data:text/html,<title>Brand new</title>"),
      WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));
  EXPECT_EQ(content::EvalJs(contents, content::JsReplace(kInSight, "Brand new")),
            true);
}

// So does one opened in the background (Cmd+click), unless the pointer is on
// the sidebar: the entries don't move under it.
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest,
                       BackgroundTabScrollsIntoSight) {
  SpaceModel& model = WindowFeatures::From(browser())->space_model();
  for (int i = 0; i < 60; ++i) {
    model.AddTab(model.pinned_root(), model.pinned_root()->children().size(),
                 GURL("https://pinned" + base::NumberToString(i) + ".test/"),
                 u"Pinned " + base::NumberToString16(i));
  }
  content::WebContents* contents = sidebar_contents();
  constexpr char kScrollToTop[] = R"(
    (async () => {
      const r = document.querySelector('compass-sidebar-app').shadowRoot;
      const sections = r.querySelector('#sections');
      while (r.querySelectorAll('#pinned .tab').length !== 60) {
        await new Promise(resolve => setTimeout(resolve, 20));
      }
      sections.scrollTop = 0;
      return sections.scrollTop;
    })())";
  // Once the list has the row with |title|: whether it's in sight within
  // |ms|.
  constexpr char kInSight[] = R"(
    (async (title, ms) => {
      const r = document.querySelector('compass-sidebar-app').shadowRoot;
      const view = r.querySelector('#sections').getBoundingClientRect();
      const row = () => Array.from(r.querySelectorAll('#today .tab'))
          .find(tab => tab.textContent.includes(title));
      while (!row()) {
        await new Promise(resolve => setTimeout(resolve, 20));
      }
      const end = performance.now() + ms;
      while (performance.now() < end) {
        const rect = row().getBoundingClientRect();
        if (rect.top >= view.top - 1 && rect.bottom <= view.bottom + 1) {
          return true;
        }
        await new Promise(resolve => setTimeout(resolve, 20));
      }
      return false;
    })($1, $2))";
  auto open_in_background = [&](const char* title) {
    content::WebContents* active =
        browser()->GetTabStripModel()->GetActiveWebContents();
    EXPECT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
        browser(),
        GURL(base::StrCat({"data:text/html,<title>", title, "</title>"})),
        WindowOpenDisposition::kNewBackgroundTab,
        ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));
    EXPECT_EQ(browser()->GetTabStripModel()->GetActiveWebContents(), active);
  };

  ASSERT_EQ(content::EvalJs(contents, kScrollToTop), 0);
  open_in_background("Behind");
  EXPECT_EQ(content::EvalJs(contents,
                            content::JsReplace(kInSight, "Behind", 5000)),
            true);

  ASSERT_EQ(content::EvalJs(contents, kScrollToTop), 0);
  content::SimulateMouseEvent(contents, blink::WebInputEvent::Type::kMouseMove,
                              gfx::Point(60, 200));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return content::EvalJs(
               contents,
               "document.querySelector('compass-sidebar-app')"
               ".matches(':hover')") == true;
  }));
  open_in_background("Hovered");
  EXPECT_EQ(content::EvalJs(contents,
                            content::JsReplace(kInSight, "Hovered", 1000)),
            false);
}

// An empty Today takes no room: New Tab sits right under its header. It left
// a blank gap there, a drop zone that only matters while something is
// dragged, when it comes back.
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, AnEmptyTodayTakesNoRoom) {
  WindowFeatures* features = WindowFeatures::From(browser());
  SpaceModel* work = features->service().space_list().AddSpace(1, u"Work");
  features->SwitchToSpace(*work);
  ASSERT_TRUE(work->today_root()->children().empty());
  content::WebContents* contents = sidebar_contents();
  // The room between Today's header and New Tab, and Today's own height.
  constexpr char kRoom[] = R"(
    (async () => {
      const app = document.querySelector('compass-sidebar-app');
      const r = app.shadowRoot;
      while (app.spaces_?.find(s => s.id === app.activeSpaceId_)?.name !==
                 'Work' ||
             !r.querySelector('#today[empty]')) {
        await new Promise(resolve => setTimeout(resolve, 20));
      }
      await app.updateComplete;
      // The entries slide into place (data-flip), from the next frame:
      // measure where they end.
      await new Promise(
          resolve => requestAnimationFrame(() => requestAnimationFrame(resolve)));
      await Promise.all(
          r.getAnimations().map(a => a.finished.catch(() => {})));
      const today = r.querySelector('#today').getBoundingClientRect();
      const header = r.querySelector('#sections > .section-header')
          .getBoundingClientRect();
      const newTab = r.querySelector('#newTab').getBoundingClientRect();
      return [Math.round(newTab.top - header.bottom), Math.round(today.height)];
    })())";
  base::ListValue room = content::EvalJs(contents, kRoom).ExtractList().Clone();
  ASSERT_EQ(room.size(), 2u);
  EXPECT_LT(room[0].GetInt(), 12);
  EXPECT_EQ(room[1].GetInt(), 0);

  // While something is dragged, it's a drop zone again.
  ASSERT_TRUE(content::ExecJs(contents, R"(
    (async () => {
      const app = document.querySelector('compass-sidebar-app');
      app.linkDragging_ = true;
      await app.updateComplete;
    })())"));
  EXPECT_GE(content::EvalJs(contents, R"(
    Math.round(document.querySelector('compass-sidebar-app').shadowRoot
        .querySelector('#today').getBoundingClientRect().height))")
                .ExtractInt(),
            32);
}

// The previews a switch slides in line up with the live sidebar, so nothing
// jumps when the live one takes over: their section headers (plain copies of
// the live buttons) were shorter, moving every entry up.
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, PreviewsLineUpWithTheSidebar) {
  SpaceList& spaces =
      WindowFeatures::From(browser())->service().space_list();
  spaces.AddSpace(spaces.spaces().size(), u"Second");
  content::WebContents* contents = sidebar_contents();
  constexpr char kHeaderHeights[] = R"(
    (async () => {
      const r = () => document.querySelector('compass-sidebar-app').shadowRoot;
      const preview = () => r().querySelector(
          'compass-sidebar-preview[side=next]')?.shadowRoot;
      while (!preview()?.querySelector('#sections .section-header')) {
        await new Promise(resolve => setTimeout(resolve, 20));
      }
      const heights = root => [...root.querySelectorAll(
          '#sections > .section-header')].map(h => h.offsetHeight);
      return [heights(r().querySelector('#spacePane')), heights(preview())];
    })())";
  base::ListValue result =
      content::EvalJs(contents, kHeaderHeights).ExtractList().Clone();
  ASSERT_EQ(result.size(), 2u);
  // Today's (Pinned has none), the same height in both.
  EXPECT_EQ(result[0].GetList().size(), 1u);
  EXPECT_EQ(result[0], result[1]);
}

IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, ReplacesNativeTabStrip) {
  auto* region = FindDescendant<VerticalTabStripRegionView>(browser_view());
  ASSERT_TRUE(region);
  ASSERT_TRUE(sidebar());
  EXPECT_TRUE(region->Contains(sidebar()));
  EXPECT_TRUE(sidebar()->GetVisible());
  EXPECT_EQ(sidebar()->GetWebContents()->GetVisibleURL(),
            GURL("chrome://compass-sidebar/"));
  // The native strip is never built.
  EXPECT_FALSE(FindDescendant<TabStripView>(browser_view()));
  EXPECT_FALSE(region->GetTabStripView());
  EXPECT_GT(sidebar()->height(), 0);
  // Upstream's New Tab button under the strip is hidden: the page has its own.
  auto* bottom = FindDescendant<VerticalTabStripBottomContainer>(region);
  ASSERT_TRUE(bottom);
  EXPECT_FALSE(bottom->GetVisible());
}

IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, TintCoversTheWholeRegion) {
  auto* region = FindDescendant<VerticalTabStripRegionView>(browser_view());
  ASSERT_TRUE(region);
  auto* tint = FindDescendant<SidebarTint>(region);
  ASSERT_TRUE(tint);
  // Behind everything else in the region, header included.
  EXPECT_EQ(region->GetIndexOf(tint), 0u);
  views::Widget* widget = browser_view()->GetWidget();
  EXPECT_TRUE(base::test::RunUntil([&] {
    widget->LayoutRootViewIfNecessary();
    return !region->bounds().IsEmpty() &&
           tint->bounds() == region->GetLocalBounds();
  }));
  // Down to the region's bottom edge, under the margin below the page.
  EXPECT_GT(tint->bounds().bottom(),
            views::View::ConvertRectToTarget(sidebar(), region,
                                             sidebar()->GetLocalBounds())
                .bottom());

  // Grey spaces aren't tinted; others are, with their color.
  SpaceModel& space = WindowFeatures::From(browser())->space_model();
  space.SetColor(SpaceColor::kGrey);
  EXPECT_FALSE(tint->GetTintForTesting());
  space.SetColor(SpaceColor::kBlue);
  ASSERT_TRUE(tint->GetTintForTesting());
  EXPECT_EQ(SkColorSetA(*tint->GetTintForTesting(), SK_AlphaOPAQUE),
            ToTintColor(*GetSpaceTint(SpaceColor::kBlue)));
  EXPECT_LT(SkColorGetA(*tint->GetTintForTesting()), SK_AlphaOPAQUE);

  // It follows the region when it resizes.
  const int width = region->width();
  region->OnResize(40, /*done_resizing=*/true);
  EXPECT_TRUE(base::test::RunUntil([&] {
    widget->LayoutRootViewIfNecessary();
    return region->width() != width &&
           tint->bounds() == region->GetLocalBounds();
  }));
}

// A swipe blends the tint toward the space it pulls in; letting go goes back,
// and switching takes the new space's color. Animations are off here, so
// fades end at once.
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, TintFollowsASwipe) {
  auto* tint = FindDescendant<SidebarTint>(browser_view());
  ASSERT_TRUE(tint);
  WindowFeatures* features = WindowFeatures::From(browser());
  SpaceModel& home = features->space_model();
  home.SetColor(SpaceColor::kBlue);
  SpaceModel* work = features->service().space_list().AddSpace(1, u"Work");
  work->SetColor(SpaceColor::kGreen);
  const SkColor blue = *tint->GetTintForTesting();

  features->SetSpacePreview(work, 0.5);
  ASSERT_TRUE(tint->GetTintForTesting());
  const SkColor halfway = *tint->GetTintForTesting();
  EXPECT_NE(halfway, blue);
  EXPECT_GT(SkColorGetG(halfway), SkColorGetG(blue));
  EXPECT_LT(SkColorGetB(halfway), SkColorGetB(blue));

  features->SetSpacePreview(nullptr, 0);
  EXPECT_EQ(*tint->GetTintForTesting(), blue);

  // A grey space has no tint: the blend fades it out.
  work->SetColor(SpaceColor::kGrey);
  features->SetSpacePreview(work, 0.5);
  EXPECT_LT(SkColorGetA(*tint->GetTintForTesting()), SkColorGetA(blue));

  work->SetColor(SpaceColor::kGreen);
  features->SwitchToSpace(*work);
  EXPECT_FALSE(features->preview_space());
  ASSERT_TRUE(tint->GetTintForTesting());
  EXPECT_EQ(SkColorSetA(*tint->GetTintForTesting(), SK_AlphaOPAQUE),
            ToTintColor(*GetSpaceTint(SpaceColor::kGreen)));
  EXPECT_FALSE(tint->IsAnimatingForTesting());
}

// A gradient's colors are the tint's stops, in the region's tint and the
// frame's alike; a swipe blends them stop by stop, and the theme seed stays
// the space's color.
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, TintPaintsAGradient) {
  auto* region = FindDescendant<VerticalTabStripRegionView>(browser_view());
  ASSERT_TRUE(region);
  auto* tint = FindDescendant<SidebarTint>(region);
  ASSERT_TRUE(tint);
  auto* frame_tint =
      views::AsViewClass<SidebarTint>(browser_view()->children().front());
  ASSERT_TRUE(frame_tint);
  WindowFeatures* features = WindowFeatures::From(browser());
  SpaceModel& home = features->space_model();
  home.SetColor(SpaceColor::kBlue);
  home.SetGradient({SpaceColor::kPink});

  const SidebarTint::Stops& stops = tint->GetStopsForTesting();
  EXPECT_EQ(SkColorSetA(stops[0], SK_AlphaOPAQUE),
            ToTintColor(*SpaceColor::kBlue.tint()));
  EXPECT_EQ(SkColorSetA(stops[2], SK_AlphaOPAQUE),
            ToTintColor(*SpaceColor::kPink.tint()));
  // Halfway between them.
  EXPECT_GT(SkColorGetR(stops[1]), SkColorGetR(stops[0]));
  EXPECT_LT(SkColorGetR(stops[1]), SkColorGetR(stops[2]));
  EXPECT_EQ(browser_view()->GetWidget()->user_color_override(),
            SpaceColor::kBlue.tint());
  // The frame's tint paints the same gradient.
  EXPECT_EQ(frame_tint->GetStopsForTesting(), stops);

  // Three colors, then a swipe toward a plain green space.
  home.SetGradient({SpaceColor::kPink, SpaceColor::kYellow});
  EXPECT_EQ(SkColorSetA(tint->GetStopsForTesting()[1], SK_AlphaOPAQUE),
            ToTintColor(*SpaceColor::kPink.tint()));
  SpaceModel* work = features->service().space_list().AddSpace(1, u"Work");
  work->SetColor(SpaceColor::kGreen);
  features->SetSpacePreview(work, 1);
  for (SkColor stop : tint->GetStopsForTesting()) {
    EXPECT_EQ(SkColorSetA(stop, SK_AlphaOPAQUE),
            ToTintColor(*SpaceColor::kGreen.tint()));
  }
  features->SetSpacePreview(nullptr, 0);

  // The tint is Arc's: Claudio's #6cbad9 as Arc showed it, #75aec4.
  const SkColor arc = ToTintColor(SkColorSetRGB(108, 186, 217));
  EXPECT_NEAR(SkColorGetR(arc), 117, 3);
  EXPECT_NEAR(SkColorGetG(arc), 174, 3);
  EXPECT_NEAR(SkColorGetB(arc), 196, 3);

  // Intensity sets the tint's opacity; grain blends like the colors.
  home.SetIntensity(1);
  EXPECT_EQ(SkColorGetA(tint->GetStopsForTesting()[0]), 0xffu);
  home.SetIntensity(0.5);
  EXPECT_EQ(SkColorGetA(tint->GetStopsForTesting()[0]),
            base::ClampRound<SkColor>(0.55 * 255));
  // The phone's default: about 34%.
  home.SetIntensity(kDefaultSpaceIntensity);
  EXPECT_EQ(SkColorGetA(tint->GetStopsForTesting()[0]), 0x57u);
  home.SetGrain(0.6);
  EXPECT_FLOAT_EQ(tint->GetGrainForTesting(), 0.6f);
  EXPECT_FLOAT_EQ(frame_tint->GetGrainForTesting(), 0.6f);
  features->SetSpacePreview(work, 0.5);
  EXPECT_FLOAT_EQ(tint->GetGrainForTesting(), 0.3f);
  features->SetSpacePreview(nullptr, 0);

  // Grey drops the gradient.
  home.SetColor(SpaceColor::kGrey);
  EXPECT_TRUE(home.gradient().empty());
  EXPECT_FALSE(tint->GetTintForTesting());
}

// A translucent space: the frame's tint leaves out that much of the frame
// color over the window's backdrop, the docked region's background clears so
// the frame's tint shows through it, and a swipe blends the amount. Back to
// opaque, the region paints the frame color again.
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, TranslucentSpaceShowsTheBackdrop) {
  if (!IsWindowBackdropSupported()) {
    GTEST_SKIP() << "no window backdrop on this system";
  }
  auto* region = FindDescendant<VerticalTabStripRegionView>(browser_view());
  ASSERT_TRUE(region);
  auto* frame_tint =
      views::AsViewClass<SidebarTint>(browser_view()->children().front());
  ASSERT_TRUE(frame_tint);
  auto region_opacity = [&] {
    views::test::RunScheduledLayout(browser_view());
    return region->background()
        ->AsA<CustomCornersBackground>()
        ->primary_color()
        .opacity;
  };
  WindowFeatures* features = WindowFeatures::From(browser());
  SpaceModel& home = features->space_model();
  home.SetColor(SpaceColor::kBlue);
  EXPECT_FALSE(IsFrameTranslucent(browser_view()));
  EXPECT_EQ(region_opacity(), 1.f);

  home.SetTranslucency(0.6);
  EXPECT_FLOAT_EQ(frame_tint->GetTranslucencyForTesting(), 0.6f);
  EXPECT_TRUE(IsFrameTranslucent(browser_view()));
  EXPECT_EQ(region_opacity(), 0.f);
#if BUILDFLAG(IS_WIN)
  // The window's compositor clears to transparent: opaque, it never cleared
  // what it redrew, and the translucent tint blended over older frames (#26).
  aura::Window* window = browser_view()->GetWidget()->GetNativeWindow();
  EXPECT_TRUE(window->GetTransparent());
#endif

  // Halfway to an opaque space.
  SpaceModel* work = features->service().space_list().AddSpace(1, u"Work");
  features->SetSpacePreview(work, 0.5);
  EXPECT_FLOAT_EQ(frame_tint->GetTranslucencyForTesting(), 0.3f);
  features->SetSpacePreview(nullptr, 0);

  home.SetTranslucency(0);
  EXPECT_FLOAT_EQ(frame_tint->GetTranslucencyForTesting(), 0.f);
  EXPECT_FALSE(IsFrameTranslucent(browser_view()));
  EXPECT_EQ(region_opacity(), 1.f);
#if BUILDFLAG(IS_WIN)
  // Opaque again once the opaque frame is on screen (the backdrop stays
  // until then).
  ASSERT_TRUE(base::test::RunUntil([&] { return !window->GetTransparent(); }));
#endif
}

// The sidebar shown on hover over the page, in a translucent space: the page
// shows through it, blurred (#74). In an opaque one it's opaque.
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest,
                       SidebarOnHoverShowsThePageBlurred) {
  if (!IsWindowBackdropSupported()) {
    GTEST_SKIP() << "no window backdrop on this system";
  }
  auto* region = FindDescendant<VerticalTabStripRegionView>(browser_view());
  ASSERT_TRUE(region);
  SpaceModel& home = WindowFeatures::From(browser())->space_model();
  home.SetColor(SpaceColor::kBlue);
  home.SetTranslucency(1);
  auto* controller = tabs::VerticalTabStripStateController::From(browser());
  controller->SetExpandOnHoverEnabled(true);
  controller->RequestCollapse(true);
  ASSERT_TRUE(
      base::test::RunUntil([&] { return controller->IsCollapsed(); }));
  EXPECT_EQ(region->layer()->background_blur(), 0);

  auto lock =
      region->GetExpandOnHoverLock(ExpandOnHoverLockType::kKeepExpanded);
  ASSERT_TRUE(region->is_expanded_on_hover());
  auto opacity = [&] {
    views::test::RunScheduledLayout(browser_view());
    return region->background()
        ->AsA<CustomCornersBackground>()
        ->primary_color()
        .opacity;
  };
  // Once fully shown: some of the page, and the space's own tint as strong
  // as before.
  EXPECT_TRUE(base::test::RunUntil([&] {
    opacity();
    return GetHoverTintOpacity(region) == 1.f;
  }));
  EXPECT_FLOAT_EQ(opacity(), 0.6f);
  EXPECT_GT(region->layer()->background_blur(), 0);

  // Opaque: no material.
  home.SetTranslucency(0);
  EXPECT_TRUE(base::test::RunUntil([&] { return opacity() == 1.f; }));
  EXPECT_EQ(region->layer()->background_blur(), 0);
  EXPECT_EQ(GetHoverTintOpacity(region), std::nullopt);
}

// The space color seeds the window's theme: its frame color follows the
// space, not during a swipe, and a grey space keeps the profile's theme.
// A new window has its space's theme from the start: the tint's first
// update runs while the window is built, before the browser has its window.
// Undocked DevTools is a window of its own, not a tab in the space.
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, UndockedDevToolsIsNoTab) {
  SpaceModel& space = WindowFeatures::From(browser())->space_model();
  const size_t today = space.today_root()->children().size();
  const size_t pinned = space.pinned_root()->children().size();
  DevToolsWindow* devtools =
      DevToolsWindowTesting::OpenDevToolsWindowSync(browser(), false);
  EXPECT_EQ(today, space.today_root()->children().size());
  EXPECT_EQ(pinned, space.pinned_root()->children().size());
  DevToolsWindowTesting::CloseDevToolsWindowSync(devtools);
  EXPECT_EQ(today, space.today_root()->children().size());
}

// A space that stays on this device (docs/design/sync.md, "Spaces that
// don't sync"): its tabs are left out of session sync, the switcher marks it,
// and its editor turns sync back on in one click.
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, LocalSpace) {
  SpaceModel& space = WindowFeatures::From(browser())->space_model();
  // A page, so the tab is an entry.
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), GURL("data:text/html,<title>Local</title>")));
  content::WebContents* tab =
      browser()->tab_strip_model()->GetActiveWebContents();
  EXPECT_FALSE(IsInUnsyncedSpace(tab));
  space.SetSynced(false);
  EXPECT_TRUE(IsInUnsyncedSpace(tab));

  content::WebContents* contents = sidebar_contents();
  ASSERT_EQ(true, content::EvalJs(contents, R"(
    (async () => {
      const root = document.querySelector('compass-sidebar-app').shadowRoot;
      while (!root.querySelector('.space[local-only]')) {
        await new Promise(r => setTimeout(r, 20));
      }
      return root.querySelector('.space[local-only]').title
          .endsWith('On this device only');
    })())"));
  ASSERT_TRUE(OpenSpaceEditor(contents, kDoubleClickSpaceName));
  ASSERT_EQ(true, InSpaceEditor(R"(
      const toggle = await until(() => root.querySelector('#sync'));
      if (toggle.getAttribute('aria-checked') !== 'false') return false;
      toggle.click();
      return true;)"));
  ASSERT_TRUE(base::test::RunUntil([&] { return space.synced(); }));
  EXPECT_FALSE(IsInUnsyncedSpace(tab));
  EXPECT_EQ(true, content::EvalJs(contents, R"(
    (async () => {
      const root = document.querySelector('compass-sidebar-app').shadowRoot;
      while (root.querySelector('.space[local-only]')) {
        await new Promise(r => setTimeout(r, 20));
      }
      return true;
    })())"));
}

IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, NewWindowHasTheSpaceTheme) {
  SpaceModel& home = WindowFeatures::From(browser())->space_model();
  home.SetColor(SpaceColor::kBlue);
  BrowserWindowInterface* second = CreateBrowser(browser()->GetProfile());
  ASSERT_EQ(&WindowFeatures::From(second)->space_model(), &home);
  EXPECT_EQ(BrowserView::GetBrowserViewForBrowser(second)
                ->GetWidget()
                ->user_color_override(),
            GetSpaceTint(SpaceColor::kBlue));
}

IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, WindowThemeFollowsTheSpace) {
  views::Widget* widget = browser_view()->GetWidget();
  WindowFeatures* features = WindowFeatures::From(browser());
  SpaceModel& home = features->space_model();
  auto frame_color = [&] {
    return widget->GetColorProvider()->GetColor(ui::kColorFrameActive);
  };
  // The sidebar page's colors, from chrome://theme/colors.css.
  content::WebContents* contents = sidebar_contents();
  constexpr char kActiveRowColor[] = R"(
    getComputedStyle(document.documentElement)
        .getPropertyValue('--color-tab-background-active-frame-active'))";
  ASSERT_EQ(home.color(), SpaceColor::kGrey);
  EXPECT_FALSE(widget->user_color_override());
  const SkColor grey_frame = frame_color();
  const std::string grey_row =
      content::EvalJs(contents, kActiveRowColor).ExtractString();
  ASSERT_FALSE(grey_row.empty());

  home.SetColor(SpaceColor::kBlue);
  EXPECT_EQ(widget->user_color_override(), GetSpaceTint(SpaceColor::kBlue));
  const SkColor blue_frame = frame_color();
  EXPECT_NE(blue_frame, grey_frame);
  // Bluish.
  EXPECT_GT(SkColorGetB(blue_frame), SkColorGetR(blue_frame));
  // The page reloads its colors (ColorChangeUpdater).
  ASSERT_TRUE(base::test::RunUntil([&] {
    return content::EvalJs(contents, kActiveRowColor).ExtractString() !=
           grey_row;
  }));

  // A swipe toward another space leaves the theme alone; the switch takes
  // the new space's.
  SpaceModel* work = features->service().space_list().AddSpace(1, u"Work");
  work->SetColor(SpaceColor::kGreen);
  features->SetSpacePreview(work, 0.5);
  EXPECT_EQ(widget->user_color_override(), GetSpaceTint(SpaceColor::kBlue));
  features->SwitchToSpace(*work);
  EXPECT_EQ(widget->user_color_override(), GetSpaceTint(SpaceColor::kGreen));
  EXPECT_GT(SkColorGetG(frame_color()), SkColorGetB(frame_color()));

  // A strong tint picks the mode, so text stays readable: light over a light
  // blue, dark over a navy one; the default intensity leaves the system's.
  using ColorMode = ui::ColorProviderKey::ColorMode;
  EXPECT_FALSE(widget->color_mode_override());
  work->SetColor(SpaceColor::FromRGB(108, 186, 217));
  work->SetIntensity(1);
  EXPECT_EQ(widget->color_mode_override(), ColorMode::kLight);
  work->SetColor(SpaceColor::FromRGB(20, 30, 70));
  EXPECT_EQ(widget->color_mode_override(), ColorMode::kDark);
  // The space's own mode sets the frame under the tint; the text still
  // takes whichever mode reads best over it: light over navy in light mode,
  // dark over the light blue in dark mode.
  work->SetAppearance(SpaceAppearance::kLight);
  EXPECT_EQ(widget->color_mode_override(), ColorMode::kDark);
  work->SetColor(SpaceColor::FromRGB(108, 186, 217));
  EXPECT_EQ(widget->color_mode_override(), ColorMode::kLight);
  work->SetAppearance(SpaceAppearance::kDark);
  EXPECT_EQ(widget->color_mode_override(), ColorMode::kLight);
  // A weak tint leaves the mode's own frame and text.
  work->SetIntensity(0.05);
  EXPECT_EQ(widget->color_mode_override(), ColorMode::kDark);
  work->SetIntensity(1);
  work->SetAppearance(SpaceAppearance::kAuto);
  work->SetIntensity(kDefaultSpaceIntensity);
  EXPECT_FALSE(widget->color_mode_override());

  // Grey: the profile's theme again.
  work->SetColor(SpaceColor::kGrey);
  EXPECT_FALSE(widget->user_color_override());
  EXPECT_EQ(frame_color(), grey_frame);

  // Off the record keeps its own colors.
  BrowserWindowInterface* incognito = CreateIncognitoBrowser();
  WindowFeatures* incognito_features = WindowFeatures::From(incognito);
  ASSERT_TRUE(incognito_features);
  incognito_features->space_model().SetColor(SpaceColor::kBlue);
  EXPECT_FALSE(BrowserView::GetBrowserViewForBrowser(incognito)
                   ->GetWidget()
                   ->user_color_override());
}

IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, CollapsesAndResizes) {
  auto* region = FindDescendant<VerticalTabStripRegionView>(browser_view());
  ASSERT_TRUE(region);
  const int expanded_width = region->width();
  ASSERT_GT(expanded_width, 0);

  // Upstream's resize handle and collapse animation used the native strip.
  region->OnResize(40, /*done_resizing=*/false);
  region->OnResize(40, /*done_resizing=*/true);
  // Layout and the collapse animation wait for frames, which an occluded
  // window (a locked screen, say) doesn't get: lay out by hand, and snap the
  // animation to its end.
  views::Widget* widget = browser_view()->GetWidget();
  EXPECT_TRUE(base::test::RunUntil([&] {
    widget->LayoutRootViewIfNecessary();
    return region->width() > expanded_width;
  }));

  const int resized_width = region->width();
  region->RequestCollapse(true);
  BrowserAnimationController::From(browser())->Reset(
      TabStripAnimations::kVerticalTabStrip, TabStripAnimations::kCollapse);
  EXPECT_TRUE(base::test::RunUntil([&] {
    widget->LayoutRootViewIfNecessary();
    return region->width() < resized_width;
  }));
  // Only the window frame's edge.
  EXPECT_EQ(region->width(), kCollapsedSidebarWidth);
  EXPECT_FALSE(sidebar()->IsDrawn());
  EXPECT_FALSE(
      FindDescendant<VerticalTabStripBottomContainer>(region)->GetVisible());

  region->RequestCollapse(false);
  BrowserAnimationController::From(browser())->Reset(
      TabStripAnimations::kVerticalTabStrip, TabStripAnimations::kExpand);
  EXPECT_TRUE(base::test::RunUntil([&] {
    widget->LayoutRootViewIfNecessary();
    return region->width() == resized_width;
  }));
  EXPECT_TRUE(sidebar()->IsDrawn());
}

// Dragged narrower than the minimum (but not far enough to collapse), the
// sidebar stops at the minimum (docs/design/window-frame.md, "Width").
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, ResizeStopsAtTheMinimum) {
  auto* region = FindDescendant<VerticalTabStripRegionView>(browser_view());
  ASSERT_TRUE(region);
  views::Widget* widget = browser_view()->GetWidget();
  const int below = tabs::kVerticalTabStripUncollapsedMinWidth - 20;
  ASSERT_GT(below, tabs::kVerticalTabStripCollapseSnapWidth);
  region->OnResize(below - region->width(), /*done_resizing=*/true);
  EXPECT_TRUE(base::test::RunUntil([&] {
    widget->LayoutRootViewIfNecessary();
    return region->width() == tabs::kVerticalTabStripUncollapsedMinWidth;
  }));
  EXPECT_TRUE(sidebar()->IsDrawn());
}

// A double click on the resize area puts the default width back.
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, DoubleClickResetsTheWidth) {
  auto* region = FindDescendant<VerticalTabStripRegionView>(browser_view());
  ASSERT_TRUE(region);
  views::Widget* widget = browser_view()->GetWidget();
  region->OnResize(
      tabs::kVerticalTabStripUncollapsedMaxWidth - region->width(),
      /*done_resizing=*/true);
  EXPECT_TRUE(base::test::RunUntil([&] {
    widget->LayoutRootViewIfNecessary();
    return region->width() == tabs::kVerticalTabStripUncollapsedMaxWidth;
  }));

  views::ResizeArea* handle = region->resize_area_for_testing();
  ASSERT_TRUE(handle);
  const gfx::Point point(1, 10);
  // The first click of the pair starts a drag as usual and ends it unmoved.
  ui::MouseEvent first(ui::EventType::kMousePressed, point, point,
                       ui::EventTimeForNow(), ui::EF_LEFT_MOUSE_BUTTON,
                       ui::EF_LEFT_MOUSE_BUTTON);
  EXPECT_TRUE(handle->OnMousePressed(first));
  ui::MouseEvent second(ui::EventType::kMousePressed, point, point,
                        ui::EventTimeForNow(),
                        ui::EF_LEFT_MOUSE_BUTTON | ui::EF_IS_DOUBLE_CLICK,
                        ui::EF_LEFT_MOUSE_BUTTON);
  // Not handled: no drag starts, so its release reports nothing.
  EXPECT_FALSE(handle->OnMousePressed(second));
  EXPECT_TRUE(base::test::RunUntil([&] {
    widget->LayoutRootViewIfNecessary();
    return region->width() == tabs::kVerticalTabStripDefaultUncollapsedWidth;
  }));
  EXPECT_EQ(region->width(), tabs::kVerticalTabStripDefaultUncollapsedWidth);
}

// Web pages follow the system's light or dark mode, not their space's
// (docs/design/spaces.md, "Theme editor"); the browser's WebUI follows the
// space's.
class PageColorSchemeBrowserTest : public InProcessBrowserTest {
 protected:
  ui::MockOsSettingsProvider os_settings_provider_;
};

IN_PROC_BROWSER_TEST_F(PageColorSchemeBrowserTest, PagesFollowTheSystem) {
  os_settings_provider_.SetPreferredColorScheme(
      ui::NativeTheme::PreferredColorScheme::kLight);
  SpaceModel& space = WindowFeatures::From(browser())->space_model();
  space.SetAppearance(SpaceAppearance::kDark);
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), GURL("data:text/html,<p>page</p>")));
  content::WebContents* contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  auto page_is_dark = [&] {
    return content::EvalJs(contents,
                           "matchMedia('(prefers-color-scheme: dark)').matches")
        .ExtractBool();
  };
  EXPECT_FALSE(page_is_dark());

  os_settings_provider_.SetPreferredColorScheme(
      ui::NativeTheme::PreferredColorScheme::kDark);
  EXPECT_TRUE(base::test::RunUntil(page_is_dark));
  space.SetAppearance(SpaceAppearance::kLight);
  EXPECT_TRUE(page_is_dark());
}

// Closing, the header and the page slide out sideways at their expanded size:
// nothing moves up or down. Measured at the shrinking width, the header took
// its taller collapsed layout halfway and pushed the page down.
// Motions run here; tests step them by hand (never Reset() one that plays).
class CompassSidebarMotionBrowserTest : public CompassSidebarBrowserTest {
 protected:
  CompassSidebarMotionBrowserTest()
      : CompassSidebarBrowserTest(
            gfx::Animation::RichAnimationRenderMode::FORCE_ENABLED) {}
};

// With a frame thinner than the collapsed sidebar, the card's edge follows
// the sidebar through the whole slide to the frame's width, with no jump at
// its end.
IN_PROC_BROWSER_TEST_F(CompassSidebarMotionBrowserTest,
                       ThinFrameSlidesWithoutJump) {
  auto* region = FindDescendant<VerticalTabStripRegionView>(browser_view());
  ASSERT_TRUE(region);
  views::Widget* widget = browser_view()->GetWidget();
  MultiContentsView* card =
      BrowserView::GetBrowserViewForBrowser(browser())->multi_contents_view();
  auto container = base::MakeRefCounted<gfx::AnimationContainer>();
  auto* controller = BrowserAnimationController::From(browser());
  controller->SetAnimationContainerForTesting(
      TabStripAnimations::kVerticalTabStrip, container.get());
  gfx::AnimationContainerTestApi test_api(container.get());
  auto run = [&](bool collapse) {
    region->RequestCollapse(collapse);
    std::vector<std::pair<int, int>> steps;  // (region width, card x)
    for (int step = 0; step < 200 && controller->IsAnimating(
                                         TabStripAnimations::kVerticalTabStrip);
         ++step) {
      test_api.IncrementTime(base::Milliseconds(10));
      widget->LayoutRootViewIfNecessary();
      steps.emplace_back(region->width(), card->x());
    }
    widget->LayoutRootViewIfNecessary();
    steps.emplace_back(region->width(), card->x());
    return steps;
  };

  for (const int inset : {0, 4}) {
    SCOPED_TRACE(testing::Message() << "frame " << inset);
    browser()->GetProfile()->GetPrefs()->SetInteger(prefs::kFrameWidth, inset);
    widget->LayoutRootViewIfNecessary();
    ASSERT_GT(region->width(), kCollapsedSidebarWidth);
    const int expanded_x = card->x();

    for (const bool collapse : {true, false}) {
      SCOPED_TRACE(collapse ? "closing" : "opening");
      const auto steps = run(collapse);
      ASSERT_GE(steps.size(), 3u);
      for (size_t i = 1; i < steps.size(); ++i) {
        SCOPED_TRACE(testing::Message() << "region width " << steps[i].first);
        const int moved = std::abs(steps[i].second - steps[i - 1].second);
        const int slid = std::abs(steps[i].first - steps[i - 1].first);
        // At the sidebar's pace (a little faster, to make up the overlap),
        // never a jump of its own.
        EXPECT_LE(moved, slid + slid / 16 + 1);
        if (collapse) {
          EXPECT_LE(steps[i].second, steps[i - 1].second);
        } else {
          EXPECT_GE(steps[i].second, steps[i - 1].second);
        }
      }
      EXPECT_EQ(steps.back().second, collapse ? inset : expanded_x);
    }
  }
}

// Collapsing and opening the sidebar, the address in it, beside an
// extension's side panel keeps both the page and the panel (GitHub #108).
IN_PROC_BROWSER_TEST_F(CompassSidebarMotionBrowserTest,
                       CollapsesBesideAnExtensionsPanel) {
  base::FilePath data;
  ASSERT_TRUE(base::PathService::Get(chrome::DIR_TEST_DATA, &data));
  scoped_refptr<const extensions::Extension> extension =
      extensions::ChromeTestExtensionLoader(browser()->GetProfile())
          .LoadExtension(data.AppendASCII("extensions")
                             .AppendASCII("api_test")
                             .AppendASCII("side_panel")
                             .AppendASCII("simple_default"));
  ASSERT_TRUE(extension);
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), GURL("data:text/html,<title>Page</title>Page")));
  SidePanelUI* ui = SidePanelUI::From(browser());
  ui->Show(SidePanelEntryKey(SidePanelEntryId::kExtension, extension->id()));
  BrowserView* view = BrowserView::GetBrowserViewForBrowser(browser());
  auto* region = FindDescendant<VerticalTabStripRegionView>(browser_view());
  views::Widget* widget = browser_view()->GetWidget();
  auto at_rest = [&] {
    widget->LayoutRootViewIfNecessary();
    return !BrowserAnimationController::From(browser())->IsAnimating(
        TabStripAnimations::kVerticalTabStrip);
  };
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return ui->IsSidePanelShowing() && at_rest(); }));
  content::WebContents* page =
      browser()->tab_strip_model()->GetActiveWebContents();

  for (const bool toolbar : {false, true}) {
    browser()->GetProfile()->GetPrefs()->SetBoolean(prefs::kShowToolbar,
                                                    toolbar);
    for (const bool collapse : {true, false, true, false}) {
      SCOPED_TRACE(testing::Message() << toolbar << collapse);
      region->RequestCollapse(collapse);
      ASSERT_TRUE(base::test::RunUntil(at_rest));
      EXPECT_TRUE(ui->IsSidePanelShowing());
      EXPECT_GT(view->side_panel()->width(), 0);
      const gfx::Rect bounds = page->GetContainerBounds();
      EXPECT_GE(bounds.width(), 200) << bounds.ToString();
      EXPECT_GT(bounds.height(), 200) << bounds.ToString();
      EXPECT_EQ(page->GetVisibility(), content::Visibility::VISIBLE);
      EXPECT_FALSE(page->IsCrashed());
      EXPECT_FALSE(view->side_panel()->GetBoundsInScreen().Intersects(
          view->multi_contents_view()->GetBoundsInScreen()));
      // The page still draws.
      EXPECT_EQ(true, content::EvalJs(page, R"(
          new Promise(r => requestAnimationFrame(() => r(true))))"));
    }
  }
}

IN_PROC_BROWSER_TEST_F(CompassSidebarMotionBrowserTest,
                       SlidesOutWithoutMovingDown) {
  auto* region = FindDescendant<VerticalTabStripRegionView>(browser_view());
  ASSERT_TRUE(region);
  views::Widget* widget = browser_view()->GetWidget();
  widget->LayoutRootViewIfNecessary();
  const int expanded_width = region->width();
  const gfx::Rect page = sidebar()->GetBoundsInScreen();
  ASSERT_FALSE(page.IsEmpty());

  auto container = base::MakeRefCounted<gfx::AnimationContainer>();
  auto* controller = BrowserAnimationController::From(browser());
  controller->SetAnimationContainerForTesting(
      TabStripAnimations::kVerticalTabStrip, container.get());
  gfx::AnimationContainerTestApi test_api(container.get());

  region->RequestCollapse(true);
  ASSERT_TRUE(controller->IsAnimating(TabStripAnimations::kVerticalTabStrip));
  bool went_below_snap = false;
  for (int step = 0;
       step < 100 &&
       controller->IsAnimating(TabStripAnimations::kVerticalTabStrip);
       ++step) {
    test_api.IncrementTime(base::Milliseconds(10));
    widget->LayoutRootViewIfNecessary();
    if (!sidebar()->IsDrawn()) {
      continue;
    }
    SCOPED_TRACE(testing::Message() << "region width " << region->width());
    went_below_snap |=
        region->width() < tabs::kVerticalTabStripCollapseSnapWidth;
    const gfx::Rect now = sidebar()->GetBoundsInScreen();
    EXPECT_EQ(now.y(), page.y());
    EXPECT_EQ(now.height(), page.height());
    EXPECT_EQ(now.width(), page.width());
    EXPECT_EQ(now.right() - page.right(), region->width() - expanded_width);
  }
  EXPECT_TRUE(went_below_snap);
  EXPECT_FALSE(controller->IsAnimating(TabStripAnimations::kVerticalTabStrip));
  widget->LayoutRootViewIfNecessary();
  EXPECT_EQ(region->width(), kCollapsedSidebarWidth);
  EXPECT_FALSE(sidebar()->IsDrawn());
}

// Closing the sidebar can open it on hover right away, from the end of the
// closing motion (the pointer is over it and it opens instantly, or something
// keeps it open). That motion plays to its end; it used to crash on its first
// frame.
IN_PROC_BROWSER_TEST_F(CompassSidebarMotionBrowserTest,
                       OpensOnHoverAsItCloses) {
  auto* region = FindDescendant<VerticalTabStripRegionView>(browser_view());
  ASSERT_TRUE(region);
  auto container = base::MakeRefCounted<gfx::AnimationContainer>();
  auto* controller = BrowserAnimationController::From(browser());
  controller->SetAnimationContainerForTesting(
      TabStripAnimations::kVerticalTabStrip, container.get());
  gfx::AnimationContainerTestApi test_api(container.get());

  auto keep_open =
      region->GetExpandOnHoverLock(ExpandOnHoverLockType::kKeepExpanded);
  region->RequestCollapse(true);
  ASSERT_EQ(controller->GetCurrentMotion(TabStripAnimations::kVerticalTabStrip),
            TabStripAnimations::kCollapse);
  bool opened_on_hover = false;
  for (int step = 0;
       step < 200 &&
       controller->IsAnimating(TabStripAnimations::kVerticalTabStrip);
       ++step) {
    test_api.IncrementTime(base::Milliseconds(10));
    opened_on_hover |=
        controller->GetCurrentMotion(TabStripAnimations::kVerticalTabStrip) ==
        TabStripAnimations::kExpandOnHover;
  }
  EXPECT_TRUE(opened_on_hover);
  EXPECT_FALSE(controller->IsAnimating(TabStripAnimations::kVerticalTabStrip));
  // Frames after the end change nothing.
  test_api.IncrementTime(base::Milliseconds(500));
  EXPECT_TRUE(region->is_expanded_on_hover());
}

// The page sits in a round-cornered card inside a frame of the space's color,
// which drags the window. Collapsed, the sidebar is the frame's leading edge
// and the caption buttons hide.
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, WindowFrame) {
  auto* region = FindDescendant<VerticalTabStripRegionView>(browser_view());
  ASSERT_TRUE(region);
  views::Widget* widget = browser_view()->GetWidget();
  MultiContentsView* card =
      BrowserView::GetBrowserViewForBrowser(browser())->multi_contents_view();
  auto layout = [&] {
    widget->LayoutRootViewIfNecessary();
    return card->bounds();
  };

  gfx::Rect bounds = layout();
  EXPECT_EQ(bounds.x(), region->bounds().right());
  EXPECT_GE(bounds.y(), kDefaultContentFrameInset);
  EXPECT_EQ(browser_view()->width() - bounds.right(),
            kDefaultContentFrameInset);
  EXPECT_EQ(browser_view()->height() - bounds.bottom(),
            kDefaultContentFrameInset);
  EXPECT_EQ(card->GetBackgroundRadii(),
            gfx::RoundedCornersF(kContentCornerRadius));

  // The frame is tinted as the sidebar is, from under the browser view's
  // children.
  WindowFeatures::From(browser())->space_model().SetColor(SpaceColor::kBlue);
  auto* frame_tint =
      views::AsViewClass<SidebarTint>(browser_view()->children().front());
  ASSERT_TRUE(frame_tint);
  EXPECT_EQ(frame_tint->bounds(), browser_view()->GetLocalBounds());
  EXPECT_TRUE(frame_tint->GetTintForTesting());
  EXPECT_EQ(frame_tint->GetTintForTesting(),
            FindDescendant<SidebarTint>(region)->GetTintForTesting());

  // The frame drags the window; the page doesn't.
  auto hit_test = [&](gfx::Point point) {
    views::View::ConvertPointToWidget(browser_view(), &point);
    return widget->non_client_view()->NonClientHitTest(point);
  };
  EXPECT_EQ(hit_test(gfx::Point(bounds.CenterPoint().x(),
                                browser_view()->height() - 2)),
            HTCAPTION);
  EXPECT_EQ(hit_test(gfx::Point(browser_view()->width() - 2,
                                bounds.CenterPoint().y())),
            HTCAPTION);
  EXPECT_EQ(hit_test(bounds.CenterPoint()), HTCLIENT);
  // On macOS a band at the page's top drags too.
  const int x = bounds.CenterPoint().x();
#if BUILDFLAG(IS_MAC)
  EXPECT_EQ(hit_test(gfx::Point(x, bounds.y() + kPageDragBandHeight - 1)),
            HTCAPTION);
#else
  EXPECT_EQ(hit_test(gfx::Point(x, bounds.y() + 1)), HTCLIENT);
#endif
  EXPECT_EQ(hit_test(gfx::Point(x, bounds.y() + kPageDragBandHeight)),
            HTCLIENT);

  WindowFrame* frame = WindowFrame::FromRegion(region);
  ASSERT_TRUE(frame);
  EXPECT_FALSE(frame->AreCaptionButtonsHiddenForTesting());
  region->RequestCollapse(true);
  BrowserAnimationController::From(browser())->Reset(
      TabStripAnimations::kVerticalTabStrip, TabStripAnimations::kCollapse);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return layout().x() == kCollapsedSidebarWidth; }));
  EXPECT_EQ(region->bounds(), gfx::Rect(0, 0, kCollapsedSidebarWidth,
                                        browser_view()->height()));
  EXPECT_TRUE(frame->AreCaptionButtonsHiddenForTesting());

  region->RequestCollapse(false);
  BrowserAnimationController::From(browser())->Reset(
      TabStripAnimations::kVerticalTabStrip, TabStripAnimations::kExpand);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return layout().x() > kCollapsedSidebarWidth; }));
  EXPECT_FALSE(frame->AreCaptionButtonsHiddenForTesting());
}

// "Sidebar position: Right" (#25): the sidebar at the window's right edge, the
// card on its left, the resize handle at the sidebar's left edge (dragging it
// left widens the sidebar), the side panel on the left, and on macOS the
// caption buttons in the sidebar; and all back on the left.
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, SidebarOnTheRight) {
  auto* region = FindDescendant<VerticalTabStripRegionView>(browser_view());
  ASSERT_TRUE(region);
  views::Widget* widget = browser_view()->GetWidget();
  MultiContentsView* card =
      BrowserView::GetBrowserViewForBrowser(browser())->multi_contents_view();
  PrefService* prefs = browser()->GetProfile()->GetPrefs();
  widget->LayoutRootViewIfNecessary();
  const int width = region->width();
  ASSERT_GT(width, kCollapsedSidebarWidth);

  prefs->SetBoolean(prefs::kSidebarOnRight, true);
  widget->LayoutRootViewIfNecessary();
  EXPECT_TRUE(IsSidebarOnOtherSide(region));
  const gfx::Rect window = browser_view()->GetBoundsInScreen();
  gfx::Rect sidebar_bounds = region->GetBoundsInScreen();
  gfx::Rect card_bounds = card->GetBoundsInScreen();
  EXPECT_EQ(sidebar_bounds.width(), width);
  EXPECT_EQ(sidebar_bounds.right(), window.right());
  EXPECT_EQ(card_bounds.x() - window.x(), kDefaultContentFrameInset);
  EXPECT_EQ(card_bounds.right(), sidebar_bounds.x());
  // The page shows where its view is.
  EXPECT_TRUE(sidebar_bounds.Contains(sidebar()->GetBoundsInScreen()));

  // The handle at the sidebar's left edge, toward the page.
  views::ResizeArea* handle = region->resize_area_for_testing();
  ASSERT_TRUE(handle);
  EXPECT_EQ(handle->GetBoundsInScreen().x(), sidebar_bounds.x());
  // Dragged 40 DIP left, the sidebar is 40 DIP wider.
  const gfx::Point start(1, 10);
  const gfx::Point end(start.x() - 40, start.y());
  ui::MouseEvent press(ui::EventType::kMousePressed, start, start,
                       ui::EventTimeForNow(), ui::EF_LEFT_MOUSE_BUTTON,
                       ui::EF_LEFT_MOUSE_BUTTON);
  ASSERT_TRUE(handle->OnMousePressed(press));
  ui::MouseEvent drag(ui::EventType::kMouseDragged, end, end,
                      ui::EventTimeForNow(), ui::EF_LEFT_MOUSE_BUTTON, 0);
  handle->OnMouseDragged(drag);
  ui::MouseEvent release(ui::EventType::kMouseReleased, end, end,
                         ui::EventTimeForNow(), ui::EF_LEFT_MOUSE_BUTTON,
                         ui::EF_LEFT_MOUSE_BUTTON);
  handle->OnMouseReleased(release);
  EXPECT_TRUE(base::test::RunUntil([&] {
    widget->LayoutRootViewIfNecessary();
    return region->width() == width + 40;
  }));
  sidebar_bounds = region->GetBoundsInScreen();
  EXPECT_EQ(sidebar_bounds.right(), window.right());

  // The side panel goes to the window's left, its handle toward the page.
  SidePanel* side_panel =
      BrowserView::GetBrowserViewForBrowser(browser())->side_panel();
  ASSERT_TRUE(side_panel);
  EXPECT_TRUE(side_panel->GetMirrored());

#if BUILDFLAG(IS_MAC)
  // The traffic lights stay at the window's top left, and the card starts
  // below them.
  const gfx::Rect buttons = GetCaptionButtonBoundsForTesting(widget);
  EXPECT_LT(buttons.x(), 2 * GetSystemCaptionButtonsInset());
  EXPECT_GE(card_bounds.y() - window.y(), buttons.bottom());
#else
  // The caption buttons stay at the window's top right, over the sidebar's
  // header, which keeps its row clear of them.
  EXPECT_GT(GetSidebarTrailingCaptionWidth(region), 0);
#endif

  // Collapsed, the sidebar is the frame's right edge.
  region->RequestCollapse(true);
  BrowserAnimationController::From(browser())->Reset(
      TabStripAnimations::kVerticalTabStrip, TabStripAnimations::kCollapse);
  ASSERT_TRUE(base::test::RunUntil([&] {
    widget->LayoutRootViewIfNecessary();
    return region->width() == kCollapsedSidebarWidth;
  }));
  EXPECT_EQ(region->GetBoundsInScreen().right(), window.right());
  card_bounds = card->GetBoundsInScreen();
  EXPECT_EQ(card_bounds.x() - window.x(), kDefaultContentFrameInset);
  EXPECT_EQ(window.right() - card_bounds.right(), kDefaultContentFrameInset);
  region->RequestCollapse(false);
  BrowserAnimationController::From(browser())->Reset(
      TabStripAnimations::kVerticalTabStrip, TabStripAnimations::kExpand);
  ASSERT_TRUE(base::test::RunUntil([&] {
    widget->LayoutRootViewIfNecessary();
    return region->width() == width + 40;
  }));

  // Back on the left.
  prefs->SetBoolean(prefs::kSidebarOnRight, false);
  widget->LayoutRootViewIfNecessary();
  EXPECT_FALSE(IsSidebarOnOtherSide(region));
  EXPECT_FALSE(side_panel->GetMirrored());
  EXPECT_EQ(region->GetBoundsInScreen().x(), window.x());
  EXPECT_EQ(card->GetBoundsInScreen().x(), region->GetBoundsInScreen().right());
  EXPECT_EQ(handle->GetBoundsInScreen().right(),
            region->GetBoundsInScreen().right());
#if BUILDFLAG(IS_MAC)
  EXPECT_LT(GetCaptionButtonBoundsForTesting(widget).x(),
            2 * GetSystemCaptionButtonsInset());
#else
  EXPECT_EQ(GetSidebarTrailingCaptionWidth(region), 0);
#endif
}

// "Page frame": the frame's width around the card, the collapsed sidebar's
// leading edge included, whose hover strip stays 8 DIP (a thinner frame's
// card overlaps it, and it's clear).
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, FrameWidth) {
  auto* region = FindDescendant<VerticalTabStripRegionView>(browser_view());
  ASSERT_TRUE(region);
  views::Widget* widget = browser_view()->GetWidget();
  MultiContentsView* card =
      BrowserView::GetBrowserViewForBrowser(browser())->multi_contents_view();
  auto layout = [&] {
    widget->LayoutRootViewIfNecessary();
    return card->bounds();
  };
  PrefService* prefs = browser()->GetProfile()->GetPrefs();
  auto region_opacity = [&] {
    return region->background()
        ->AsA<CustomCornersBackground>()
        ->primary_color()
        .opacity;
  };
  auto collapse = [&](bool collapse) {
    region->RequestCollapse(collapse);
    BrowserAnimationController::From(browser())->Reset(
        TabStripAnimations::kVerticalTabStrip,
        collapse ? TabStripAnimations::kCollapse : TabStripAnimations::kExpand);
    widget->LayoutRootViewIfNecessary();
  };

  for (const int inset : kContentFrameInsets) {
    SCOPED_TRACE(testing::Message() << "frame " << inset);
    prefs->SetInteger(prefs::kFrameWidth, inset);
    EXPECT_EQ(GetContentFrameInset(browser_view()), inset);

    // Beside the open sidebar.
    gfx::Rect bounds = layout();
    EXPECT_EQ(bounds.x(), region->bounds().right());
    EXPECT_GE(bounds.y(), inset);
    EXPECT_EQ(browser_view()->width() - bounds.right(), inset);
    EXPECT_EQ(browser_view()->height() - bounds.bottom(), inset);
#if BUILDFLAG(IS_MAC)
    // Concentric with the window's corners.
    const float radius =
        kDefaultContentFrameInset + kContentCornerRadius - inset;
#else
    const float radius = kContentCornerRadius;
#endif
    // Square with no frame: the window's own corners round it.
    EXPECT_EQ(card->GetBackgroundRadii(),
              gfx::RoundedCornersF(inset ? radius : 0.f));

    // Collapsed: the leading edge is as wide, and the hover strip 8 DIP.
    collapse(true);
    ASSERT_TRUE(base::test::RunUntil([&] {
      return region->width() == kCollapsedSidebarWidth && layout().x() == inset;
    }));
    EXPECT_EQ(browser_view()->width() - layout().right(), inset);
    if (inset < kCollapsedSidebarWidth) {
      EXPECT_EQ(region_opacity(), 0.f);
    } else {
      EXPECT_GT(region_opacity(), 0.f);
    }
    collapse(false);
    ASSERT_TRUE(base::test::RunUntil([&] {
      return !BrowserAnimationController::From(browser())->IsAnimating(
                 TabStripAnimations::kVerticalTabStrip) &&
             layout().x() > kCollapsedSidebarWidth;
    }));
    EXPECT_EQ(layout().x(), region->bounds().right());
    // Clear open too with a thinner frame, so nothing changes as it closes.
    if (inset < kCollapsedSidebarWidth) {
      EXPECT_EQ(region_opacity(), 0.f);
    } else {
      EXPECT_GT(region_opacity(), 0.f);
    }
  }

  // Not one of the choices: the default.
  prefs->SetInteger(prefs::kFrameWidth, 5);
  EXPECT_EQ(GetContentFrameInset(browser_view()), kDefaultContentFrameInset);
  EXPECT_EQ(browser_view()->width() - layout().right(),
            kDefaultContentFrameInset);
}

// "No page frame in full screen" (#40): the page goes to the screen's edges
// in full screen, square, and the frame comes back as the window leaves it.
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, NoFrameInFullScreen) {
  views::Widget* widget = browser_view()->GetWidget();
  MultiContentsView* card =
      BrowserView::GetBrowserViewForBrowser(browser())->multi_contents_view();
  auto layout = [&] {
    widget->LayoutRootViewIfNecessary();
    return card->bounds();
  };
  PrefService* prefs = browser()->GetProfile()->GetPrefs();
  prefs->SetInteger(prefs::kFrameWidth, 12);

  // Off: full screen keeps the frame.
  ui_test_utils::ToggleFullscreenModeAndWait(browser());
  ASSERT_TRUE(widget->IsFullscreen());
  EXPECT_EQ(GetContentFrameInset(browser_view()), 12);

  // On, in full screen: none, at once.
  prefs->SetBoolean(prefs::kNoFrameInFullScreen, true);
  EXPECT_EQ(GetContentFrameInset(browser_view()), 0);
  EXPECT_EQ(browser_view()->width() - layout().right(), 0);
  EXPECT_EQ(browser_view()->height() - layout().bottom(), 0);
  EXPECT_EQ(card->GetBackgroundRadii(), gfx::RoundedCornersF(0.f));

  // Out of full screen: the frame again.
  ui_test_utils::ToggleFullscreenModeAndWait(browser());
  ASSERT_FALSE(widget->IsFullscreen());
  EXPECT_EQ(GetContentFrameInset(browser_view()), 12);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return browser_view()->width() - layout().right() == 12; }));
}

#if BUILDFLAG(IS_WIN) || BUILDFLAG(IS_LINUX)
// "Auto-hide the title bar": the card goes up to the frame's edge and the
// caption buttons hide; shown, they're over the card and take its clicks.
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, AutoHidesTitleBar) {
  auto *region = FindDescendant<VerticalTabStripRegionView>(browser_view());
  ASSERT_TRUE(region);
  views::Widget *widget = browser_view()->GetWidget();
  MultiContentsView *card =
      BrowserView::GetBrowserViewForBrowser(browser())->multi_contents_view();
  auto layout = [&] {
    widget->LayoutRootViewIfNecessary();
    return card->bounds();
  };
  auto hit_test = [&](gfx::Point point) {
    views::View::ConvertPointToWidget(browser_view(), &point);
    return widget->non_client_view()->NonClientHitTest(point);
  };
  // The close button's middle, in the browser view.
  auto close_point = [&] {
    views::View *close = widget->non_client_view()->frame_view()->GetViewByID(
        VIEW_ID_CLOSE_BUTTON);
    gfx::Point point = close->GetLocalBounds().CenterPoint();
    views::View::ConvertPointToTarget(close, browser_view(), &point);
    return point;
  };

  // Off: the card starts below the buttons.
  EXPECT_GT(layout().y(), kDefaultContentFrameInset);
  EXPECT_FALSE(IsTitleBarAutoHidden(browser_view()));
  EXPECT_EQ(hit_test(close_point()), HTCLOSE);

  browser()->GetProfile()->GetPrefs()->SetBoolean(prefs::kAutoHideTitleBar,
                                                  true);
  EXPECT_TRUE(IsTitleBarAutoHidden(browser_view()));
  EXPECT_FALSE(AreCaptionButtonsShown(browser_view()));
  EXPECT_EQ(layout().y(), kDefaultContentFrameInset);
  // Hidden, where the close button was is the page.
  EXPECT_EQ(hit_test(close_point()), HTCLIENT);

  TitleBarAutoHide *auto_hide =
      WindowFrame::FromRegion(region)->title_bar_auto_hide();
  ASSERT_TRUE(auto_hide);
  auto_hide->SetRevealedForTesting(true);
  EXPECT_TRUE(AreCaptionButtonsShown(browser_view()));
  // Over the page, which keeps its place.
  EXPECT_EQ(layout().y(), kDefaultContentFrameInset);
  EXPECT_EQ(hit_test(close_point()), HTCLOSE);

  auto_hide->SetRevealedForTesting(false);
  layout();
  EXPECT_EQ(hit_test(close_point()), HTCLIENT);

  browser()->GetProfile()->GetPrefs()->SetBoolean(prefs::kAutoHideTitleBar,
                                                  false);
  EXPECT_GT(layout().y(), kDefaultContentFrameInset);
  EXPECT_EQ(hit_test(close_point()), HTCLOSE);
}
#endif

#if BUILDFLAG(IS_MAC)
// "Auto-hide the title bar" on macOS: only with the sidebar on the right,
// where the traffic lights are over the card; the card goes up to the frame's
// edge and they hide, and shown, they're over it.
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, AutoHidesTrafficLights) {
  auto* region = FindDescendant<VerticalTabStripRegionView>(browser_view());
  ASSERT_TRUE(region);
  views::Widget* widget = browser_view()->GetWidget();
  MultiContentsView* card =
      BrowserView::GetBrowserViewForBrowser(browser())->multi_contents_view();
  PrefService* prefs = browser()->GetProfile()->GetPrefs();
  auto layout = [&] {
    widget->LayoutRootViewIfNecessary();
    return card->bounds();
  };

  // With the sidebar on the left, the setting doesn't apply.
  prefs->SetBoolean(prefs::kAutoHideTitleBar, true);
  layout();
  EXPECT_FALSE(IsTitleBarAutoHidden(browser_view()));
  EXPECT_TRUE(AreCaptionButtonsShown(browser_view()));

  prefs->SetBoolean(prefs::kSidebarOnRight, true);
  EXPECT_EQ(layout().y(), kDefaultContentFrameInset);
  EXPECT_TRUE(IsTitleBarAutoHidden(browser_view()));
  EXPECT_FALSE(AreCaptionButtonsShown(browser_view()));
  // Still at the window's top left, hidden.
  EXPECT_LT(GetCaptionButtonBoundsForTesting(widget).x(),
            2 * GetSystemCaptionButtonsInset());

  TitleBarAutoHide* auto_hide =
      WindowFrame::FromRegion(region)->title_bar_auto_hide();
  ASSERT_TRUE(auto_hide);
  auto_hide->SetRevealedForTesting(true);
  EXPECT_TRUE(AreCaptionButtonsShown(browser_view()));
  // Over the page, which keeps its place.
  EXPECT_EQ(layout().y(), kDefaultContentFrameInset);
  auto_hide->SetRevealedForTesting(false);
  EXPECT_FALSE(AreCaptionButtonsShown(browser_view()));

  // Off: the card starts below them again.
  prefs->SetBoolean(prefs::kAutoHideTitleBar, false);
  EXPECT_GE(layout().y() + browser_view()->GetBoundsInScreen().y() -
                widget->GetWindowBoundsInScreen().y(),
            GetCaptionButtonBoundsForTesting(widget).bottom());
  EXPECT_FALSE(IsTitleBarAutoHidden(browser_view()));

  // Back on the left, on or off, they're the sidebar's.
  prefs->SetBoolean(prefs::kAutoHideTitleBar, true);
  prefs->SetBoolean(prefs::kSidebarOnRight, false);
  layout();
  EXPECT_FALSE(IsTitleBarAutoHidden(browser_view()));
  EXPECT_TRUE(AreCaptionButtonsShown(browser_view()));
}
#endif

IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, ListsTabs) {
  ASSERT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
      browser(), GURL("about:blank"), WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));

  EXPECT_EQ(browser()->tab_strip_model()->count(), 2);
  EXPECT_EQ(content::EvalJs(sidebar_contents(),
                            content::JsReplace(kWaitForTabRows, 2))
                .ExtractList()
                .size(),
            2u);
}

IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, ClickingATabActivatesIt) {
  ASSERT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
      browser(), GURL("about:blank"), WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));
  TabStripModel* model = browser()->tab_strip_model();
  ASSERT_EQ(model->active_index(), 1);
  content::WebContents* contents = sidebar_contents();
  ASSERT_TRUE(
      content::ExecJs(contents, content::JsReplace(kWaitForTabRows, 2)));

  ASSERT_TRUE(content::ExecJs(contents, R"(
    document.querySelector('compass-sidebar-app').shadowRoot
        .querySelectorAll('.tab')[0].click();)"));

  EXPECT_TRUE(base::test::RunUntil([&] { return model->active_index() == 0; }));
}

// A tab shown from the sidebar, or after the one shown closes, has the
// keyboard: Space pauses a video without a click into the page first. The
// sidebar, focused by the click, was the focus each tab kept for its return.
// Headless, the page's own focus doesn't reach the window's focus manager, so
// this checks that the sidebar lets go of it.
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, ShownTabHasTheKeyboard) {
  for (int i = 0; i < 2; ++i) {
    ASSERT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
        browser(), GURL("about:blank"),
        WindowOpenDisposition::kNewForegroundTab,
        ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));
  }
  TabStripModel* model = browser()->tab_strip_model();
  ASSERT_EQ(model->active_index(), 2);
  content::WebContents* contents = sidebar_contents();
  ASSERT_TRUE(
      content::ExecJs(contents, content::JsReplace(kWaitForTabRows, 3)));
  views::FocusManager* focus_manager = sidebar()->GetFocusManager();
  auto click_row = [&](int row) {
    sidebar()->RequestFocus();
    ASSERT_EQ(focus_manager->GetFocusedView(), sidebar());
    ASSERT_TRUE(content::ExecJs(
        contents,
        content::JsReplace(
            "document.querySelector('compass-sidebar-app').shadowRoot"
            "    .querySelectorAll('.tab')[$1].click();",
            row)));
    ASSERT_TRUE(
        base::test::RunUntil([&] { return model->active_index() == row; }));
  };

  click_row(0);
  EXPECT_NE(focus_manager->GetFocusedView(), sidebar());
  // Back to tabs left from the sidebar.
  click_row(2);
  EXPECT_NE(focus_manager->GetFocusedView(), sidebar());
  click_row(0);
  EXPECT_NE(focus_manager->GetFocusedView(), sidebar());

  // The shown tab closes while the sidebar has the keyboard: the next one
  // (left from the sidebar) doesn't give it back to the sidebar.
  sidebar()->RequestFocus();
  model->CloseWebContentsAt(0, TabCloseTypes::CLOSE_USER_GESTURE);
  ASSERT_TRUE(base::test::RunUntil([&] { return model->count() == 2; }));
  EXPECT_NE(focus_manager->GetFocusedView(), sidebar());

  // Enter on a row shows its tab and keeps the keyboard in the sidebar
  // (docs/design/sidebar.md, "Keyboard navigation").
  const int other = 1 - model->active_index();
  sidebar()->RequestFocus();
  ASSERT_TRUE(content::ExecJs(
      contents,
      content::JsReplace(
          "const row = document.querySelector('compass-sidebar-app')"
          "    .shadowRoot.querySelectorAll('.tab')[$1];"
          "row.focus();"
          "row.dispatchEvent(new KeyboardEvent('keydown',"
          "    {key: 'Enter', bubbles: true, composed: true}));",
          other)));
  ASSERT_TRUE(
      base::test::RunUntil([&] { return model->active_index() == other; }));
  EXPECT_TRUE(base::test::RunUntil(
      [&] { return focus_manager->GetFocusedView() == sidebar(); }));
}

// Cmd+click (Ctrl+click) and Shift+click select entries without showing
// them; the browser hears of the selection, Esc ends it, and Delete closes
// the selected entries (docs/design/sidebar.md, "Selecting several
// entries", issue #14).
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, SelectsSeveralEntries) {
  for (int i = 0; i < 3; ++i) {
    ASSERT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
        browser(), GURL("about:blank"),
        WindowOpenDisposition::kNewForegroundTab,
        ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));
  }
  TabStripModel* model = browser()->tab_strip_model();
  ASSERT_EQ(model->count(), 4);
  const int active = model->active_index();
  content::WebContents* contents = sidebar_contents();
  ASSERT_TRUE(
      content::ExecJs(contents, content::JsReplace(kWaitForTabRows, 4)));
  WindowFeatures* features = WindowFeatures::From(browser());

  // Clicks row |i| of the list with |modifier|: 'cmd' (Ctrl off macOS) or
  // 'shift'. Returns how many rows are selected.
  constexpr char kClick[] = R"(
    (async (i, modifier) => {
      const app = document.querySelector('compass-sidebar-app');
      const row = app.shadowRoot.querySelectorAll('#sections .tab')[i];
      const mac = navigator.userAgent.includes('Mac OS X');
      row.dispatchEvent(new MouseEvent('click', {
        bubbles: true, composed: true,
        metaKey: modifier === 'cmd' && mac,
        ctrlKey: modifier === 'cmd' && !mac,
        shiftKey: modifier === 'shift',
      }));
      await app.updateComplete;
      return app.shadowRoot.querySelectorAll('#sections .tab[selected]').length;
    }))";
  // New tabs go to the top: row 0 is the active one. Cmd+click row 1:
  // with the active one, two are selected.
  EXPECT_EQ(content::EvalJs(contents,
                            content::JsReplace(std::string(kClick) + "($1, $2)",
                                               1, "cmd")),
            2);
  // Shift+click row 3: from row 1, the last clicked, to it.
  EXPECT_EQ(content::EvalJs(contents,
                            content::JsReplace(std::string(kClick) + "($1, $2)",
                                               3, "shift")),
            3);
  EXPECT_EQ(model->active_index(), active);
  EXPECT_TRUE(base::test::RunUntil(
      [&] { return features->sidebar_selection().size() == 3u; }));

  // Esc ends it.
  EXPECT_EQ(content::EvalJs(contents, R"(
    (async () => {
      const app = document.querySelector('compass-sidebar-app');
      const row = app.shadowRoot.querySelectorAll('#sections .tab')[0];
      row.focus();
      row.dispatchEvent(new KeyboardEvent(
          'keydown', {key: 'Escape', bubbles: true, composed: true}));
      await app.updateComplete;
      return app.shadowRoot.querySelectorAll('#sections .tab[selected]').length;
    })())"),
            0);
  EXPECT_TRUE(base::test::RunUntil(
      [&] { return features->sidebar_selection().empty(); }));

  // Two selected again (the active one and row 1); Delete on row 1 closes
  // both.
  ASSERT_EQ(content::EvalJs(contents, content::JsReplace(
      std::string(kClick) + "($1, $2)", 1, "cmd")), 2);
  ASSERT_TRUE(content::ExecJs(contents, R"(
    (() => {
      const app = document.querySelector('compass-sidebar-app');
      const row = app.shadowRoot.querySelectorAll('#sections .tab')[1];
      row.focus();
      row.dispatchEvent(new KeyboardEvent(
          'keydown', {key: 'Delete', bubbles: true, composed: true}));
    })())"));
  EXPECT_TRUE(base::test::RunUntil([&] { return model->count() == 2; }));
}

IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest,
                       NewTabButtonOpensTheCommandBar) {
  content::WebContents* contents = sidebar_contents();
  ASSERT_TRUE(
      content::ExecJs(contents, content::JsReplace(kWaitForTabRows, 1)));

  ASSERT_TRUE(content::ExecJs(contents, R"(
    document.querySelector('compass-sidebar-app').shadowRoot
        .querySelector('#newTab').click();)"));

  CommandBar* bar = CommandBar::From(browser());
  ASSERT_TRUE(bar);
  EXPECT_TRUE(base::test::RunUntil([&] { return bar->IsShowing(); }));
  EXPECT_EQ(browser()->tab_strip_model()->count(), 1);
}

// Waits until the sidebar's tab rows have the titles |titles|, in order.
constexpr char kWaitForTitles[] = R"(
  (async (titles) => {
    const current = () => [...(document.querySelector('compass-sidebar-app')
        ?.shadowRoot?.querySelectorAll('.tab') ?? [])].map(r => r.title);
    while (JSON.stringify(current()) !== JSON.stringify(titles)) {
      await new Promise(r => setTimeout(r, 20));
    }
    return true;
  })($1))";

IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest,
                       ModelMovesReorderSidebarAndStrip) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), GURL("data:text/html,<title>One</title>")));
  ASSERT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
      browser(), GURL("data:text/html,<title>Two</title>"),
      WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));
  content::WebContents* contents = sidebar_contents();
  ASSERT_EQ(true,
            content::EvalJs(
                contents, content::JsReplace(
                              kWaitForTitles,
                              base::ListValue().Append("One").Append("Two"))));

  SpaceModel& model = WindowFeatures::From(browser())->space_model();
  model.Move(model.today_root()->children()[1].get(), model.today_root(), 0);

  EXPECT_EQ(true,
            content::EvalJs(
                contents, content::JsReplace(
                              kWaitForTitles,
                              base::ListValue().Append("Two").Append("One"))));
  EXPECT_TRUE(base::test::RunUntil([&] {
    return browser()->tab_strip_model()->GetWebContentsAt(0)->GetTitle() ==
           u"Two";
  }));
}

// Drags the entry titled $1 onto $2, a CSS selector in the sidebar's shadow
// root, at fraction $3 of the target's height, using synthetic drag events.
constexpr char kDrag[] = R"(
  (async (title, selector, fraction) => {
    const root = document.querySelector('compass-sidebar-app').shadowRoot;
    const until = async (f) => {
      while (!f()) await new Promise(r => setTimeout(r, 20));
      return f();
    };
    const row = await until(() => [...root.querySelectorAll('.row')]
        .find(r => r.title === title || r.textContent.trim() === title));
    const target = await until(() => root.querySelector(selector));
    const rect = target.getBoundingClientRect();
    const init = {
      bubbles: true, cancelable: true, composed: true,
      dataTransfer: new DataTransfer(),
      clientX: rect.left + rect.width / 2,
      clientY: rect.top + rect.height * fraction,
    };
    row.dispatchEvent(new DragEvent('dragstart', init));
    target.dispatchEvent(new DragEvent('dragover', init));
    target.dispatchEvent(new DragEvent('drop', init));
    row.dispatchEvent(new DragEvent('dragend', init));
    return true;
  })($1, $2, $3))";

// An entry's drag carries its id as a type of Compass's own, not as text:
// an app that takes text would otherwise take the drop, and the entry
// wouldn't open in a little window there (docs/design/sidebar.md,
// "Dragging out of the sidebar").
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, EntryDragsCarryNoText) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), GURL("data:text/html,<title>One</title>")));
  content::WebContents* contents = sidebar_contents();
  ASSERT_EQ(true,
            content::EvalJs(contents,
                            content::JsReplace(kWaitForTitles,
                                               base::ListValue().Append("One"))));
  EXPECT_EQ(base::ListValue().Append("application/x-compass-sidebar-entry"),
            content::EvalJs(contents, R"(
    (() => {
      const app = document.querySelector('compass-sidebar-app');
      const row = [...app.shadowRoot.querySelectorAll('.row')]
          .find(r => r.title === 'One' || r.textContent.trim() === 'One');
      const init = {bubbles: true, cancelable: true, composed: true,
                    dataTransfer: new DataTransfer()};
      row.dispatchEvent(new DragEvent('dragstart', init));
      const types = [...init.dataTransfer.types];
      init.dataTransfer.dropEffect = 'move';
      row.dispatchEvent(new DragEvent('dragend', init));
      return types;
    })())"));
}

// A press that lands while two fingers scroll moves like a drag; the
// sidebar leaves it to the scroll rather than picking up the row under the
// pointer. A drag once the scroll has stopped starts as usual.
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, NoDragMidScroll) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), GURL("data:text/html,<title>One</title>")));
  content::WebContents* contents = sidebar_contents();
  ASSERT_EQ(true,
            content::EvalJs(contents,
                            content::JsReplace(kWaitForTitles,
                                               base::ListValue().Append("One"))));

  constexpr char kDragstart[] = R"(
    (async (wheel) => {
      const app = document.querySelector('compass-sidebar-app');
      const row = [...app.shadowRoot.querySelectorAll('.row')]
          .find(r => r.title === 'One' || r.textContent.trim() === 'One');
      if (wheel) {
        row.dispatchEvent(new WheelEvent(
            'wheel', {bubbles: true, composed: true, deltaY: 4}));
      } else {
        await new Promise(r => setTimeout(r, 500));
      }
      const init = {bubbles: true, cancelable: true, composed: true,
                    dataTransfer: new DataTransfer()};
      const started = row.dispatchEvent(new DragEvent('dragstart', init));
      // Taken: not dropped outside the windows.
      init.dataTransfer.dropEffect = 'move';
      row.dispatchEvent(new DragEvent('dragend', init));
      return started;
    })($1))";
  EXPECT_EQ(false,
            content::EvalJs(contents, content::JsReplace(kDragstart, true)));
  EXPECT_EQ(true,
            content::EvalJs(contents, content::JsReplace(kDragstart, false)));
}

// A loaded pinned tab's − closes the tab at the first click; the entry
// stays. An unloaded entry's × removes it, at the second click
// (docs/design/sidebar.md, "Closing pinned entries").
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, PinnedCloseUnloadsAtOnce) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), GURL("data:text/html,<title>One</title>")));
  ASSERT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
      browser(), GURL("data:text/html,<title>Two</title>"),
      WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));
  content::WebContents* contents = sidebar_contents();
  ASSERT_EQ(true,
            content::EvalJs(
                contents, content::JsReplace(
                              kWaitForTitles,
                              base::ListValue().Append("One").Append("Two"))));
  WindowFeatures* features = WindowFeatures::From(browser());
  SpaceModel& model = features->space_model();
  SidebarNode* two = model.today_root()->children()[1].get();
  model.Move(two, model.pinned_root(), 0);
  ASSERT_TRUE(features->registry().GetTab(two));
  EXPECT_EQ(true, content::EvalJs(contents, R"(
    (async () => {
      const root = document.querySelector('compass-sidebar-app').shadowRoot;
      const close = () => root.querySelector('#pinned .close');
      while (!close()) await new Promise(r => setTimeout(r, 20));
      const icon = button => button.querySelector('compass-icon').getAttribute(
          'name');
      return icon(close()) === 'minus' &&
          icon(root.querySelector('#today .close')) === 'close';
    })())"));
  constexpr char kClickPinnedClose[] = R"(
    (async () => {
      const root = document.querySelector('compass-sidebar-app').shadowRoot;
      const close = () => root.querySelector('#pinned .close');
      while (!close()) await new Promise(r => setTimeout(r, 20));
      close().click();
      return true;
    })())";

  ASSERT_EQ(true, content::EvalJs(contents, kClickPinnedClose));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return !features->registry().GetTab(two); }));
  ASSERT_EQ(model.pinned_root()->children().size(), 1u);

  // Unloaded, the first click only arms it.
  ASSERT_EQ(true, content::EvalJs(contents, R"(
    (async () => {
      const root = document.querySelector('compass-sidebar-app').shadowRoot;
      while (root.querySelector('#pinned .tab:not([unloaded])')) {
        await new Promise(r => setTimeout(r, 20));
      }
      return true;
    })())"));
  ASSERT_EQ(true, content::EvalJs(contents, kClickPinnedClose));
  EXPECT_EQ(true, content::EvalJs(contents, R"(
    (() => {
      const close = document.querySelector('compass-sidebar-app').shadowRoot
          .querySelector('#pinned .close');
      return close.hasAttribute('armed') &&
          close.querySelector('compass-icon').getAttribute('name') === 'close';
    })())"));
  EXPECT_EQ(model.pinned_root()->children().size(), 1u);
  ASSERT_EQ(true, content::EvalJs(contents, kClickPinnedClose));
  EXPECT_TRUE(base::test::RunUntil(
      [&] { return model.pinned_root()->children().empty(); }));
}

// A folder's × takes two clicks, and its message puts the folder back (#107).
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, FolderDeletesInTwoClicks) {
  SpaceModel& model = WindowFeatures::From(browser())->space_model();
  SidebarNode* folder = model.AddFolder(model.pinned_root(), 0, u"Recipes");
  model.AddTab(folder, 0, GURL("https://ramen.test/"), u"Ramen");
  content::WebContents* contents = sidebar_contents();
  constexpr char kClickClose[] = R"(
    (async () => {
      const root = document.querySelector('compass-sidebar-app').shadowRoot;
      const close = () => root.querySelector('#pinned .folder-row .close');
      while (!close()) await new Promise(r => setTimeout(r, 20));
      close().click();
      await new Promise(r => setTimeout(r, 50));
      return close()?.hasAttribute('armed') ? close().title : 'gone';
    })())";
  EXPECT_EQ("Click again to delete", content::EvalJs(contents, kClickClose));
  ASSERT_EQ(model.pinned_root()->children().size(), 1u);
  // Leaving × takes the first click back.
  EXPECT_EQ(false, content::EvalJs(contents, R"(
    (async () => {
      const close = document.querySelector('compass-sidebar-app').shadowRoot
          .querySelector('#pinned .folder-row .close');
      close.dispatchEvent(new PointerEvent('pointerleave'));
      await new Promise(r => setTimeout(r, 50));
      return close.hasAttribute('armed');
    })())"));
  EXPECT_EQ("Click again to delete", content::EvalJs(contents, kClickClose));
  content::ExecuteScriptAsync(contents, kClickClose);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return model.pinned_root()->children().empty(); }));

  EXPECT_EQ("Folder deleted", content::EvalJs(contents, R"(
    (async () => {
      const root = document.querySelector('compass-sidebar-app').shadowRoot;
      const undo = () => root.querySelector('#toastUndo');
      while (!undo()) await new Promise(r => setTimeout(r, 20));
      const text = root.querySelector('#toast .text').textContent;
      undo().click();
      return text;
    })())"));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return model.pinned_root()->children().size() == 1u; }));
  const SidebarNode* back = model.pinned_root()->children()[0].get();
  EXPECT_EQ(back->title(), u"Recipes");
  ASSERT_EQ(back->children().size(), 1u);
  EXPECT_EQ(back->children()[0]->url(), GURL("https://ramen.test/"));
}

IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, DragToPinnedPinsATab) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), GURL("data:text/html,<title>One</title>")));
  ASSERT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
      browser(), GURL("data:text/html,<title>Two</title>"),
      WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));
  content::WebContents* contents = sidebar_contents();
  ASSERT_EQ(true,
            content::EvalJs(
                contents, content::JsReplace(
                              kWaitForTitles,
                              base::ListValue().Append("One").Append("Two"))));

  ASSERT_EQ(true, content::EvalJs(contents, content::JsReplace(
                                                kDrag, "Two", "#pinned", 0.5)));

  SpaceModel& model = WindowFeatures::From(browser())->space_model();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return model.pinned_root()->children().size() == 1u; }));
  EXPECT_EQ(model.pinned_root()->children()[0]->title(), u"Two");
  EXPECT_TRUE(base::test::RunUntil([&] {
    return browser()->tab_strip_model()->GetWebContentsAt(0)->GetTitle() ==
           u"Two";
  }));
}

// Incognito has no Pinned: no section in its sidebar, and its space takes
// nothing there (docs/design/sidebar.md, "Incognito"). Normal windows keep
// theirs.
// The profile's normal incognito windows.
int CountIncognitoWindows(Profile* profile) {
  if (!profile->HasPrimaryOTRProfile()) {
    return 0;
  }
  int count = 0;
  ProfileBrowserCollection::GetForProfile(
      profile->GetPrimaryOTRProfile(/*create_if_needed=*/false))
      ->ForEach(
          [&](BrowserWindowInterface* browser) {
            WindowFeatures* features = WindowFeatures::From(browser);
            if (browser->GetType() == BrowserWindowInterface::TYPE_NORMAL &&
                features && !features->is_parking_window()) {
              ++count;
            }
            return true;
          },
          BrowserCollection::Order::kActivation);
  return count;
}

// New Incognito Window with one open brings that one forward (#52, the
// default): another would show the same space, the same tabs.
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest,
                       NewIncognitoWindowUsesTheOpenOne) {
  Profile* profile = browser()->GetProfile();
  ASSERT_EQ(profile->GetPrefs()->GetInteger(prefs::kIncognitoWindows),
            static_cast<int>(prefs::IncognitoWindows::kFocusOpen));
  BrowserWindowInterface* incognito = CreateIncognitoBrowser();
  ASSERT_EQ(CountIncognitoWindows(profile), 1);
  // From a normal window and from the incognito one.
  chrome::ExecuteCommand(browser(), IDC_NEW_INCOGNITO_WINDOW);
  chrome::ExecuteCommand(incognito, IDC_NEW_INCOGNITO_WINDOW);
  EXPECT_EQ(CountIncognitoWindows(profile), 1);
}

// With separate incognito windows (#52), each shows a space of its own,
// which other windows don't list, and which goes with it.
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest,
                       SeparateIncognitoWindowsHaveTheirOwnTabs) {
  Profile* profile = browser()->GetProfile();
  profile->GetPrefs()->SetInteger(
      prefs::kIncognitoWindows,
      static_cast<int>(prefs::IncognitoWindows::kSeparate));
  BrowserWindowInterface* first = CreateIncognitoBrowser();
  chrome::ExecuteCommand(browser(), IDC_NEW_INCOGNITO_WINDOW);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return CountIncognitoWindows(profile) == 2; }));
  BrowserWindowInterface* second = nullptr;
  ProfileBrowserCollection::GetForProfile(first->GetProfile())
      ->ForEach(
          [&](BrowserWindowInterface* browser) {
            WindowFeatures* features = WindowFeatures::From(browser);
            if (browser != first &&
                browser->GetType() == BrowserWindowInterface::TYPE_NORMAL &&
                features && !features->is_parking_window()) {
              second = browser;
            }
            return !second;
          },
          BrowserCollection::Order::kActivation);
  ASSERT_TRUE(second);
  SpaceModel& first_space = WindowFeatures::From(first)->space_model();
  SpaceModel& second_space = WindowFeatures::From(second)->space_model();
  ASSERT_NE(&first_space, &second_space);
  const base::Uuid second_id = second_space.id();

  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      first, GURL("data:text/html,<title>First</title>")));
  EXPECT_TRUE(first_space.today_root()->children().size() >= 1u);
  for (const auto& child : second_space.today_root()->children()) {
    EXPECT_NE(child->title(), u"First");
  }
  auto lists = [](BrowserWindowInterface* browser, const SpaceModel& space) {
    return std::ranges::any_of(
        GetSwitchableSpaces(browser),
        [&](const SpaceDirectory::Entry& entry) {
          return entry.space == &space;
        });
  };
  EXPECT_TRUE(lists(first, first_space));
  EXPECT_FALSE(lists(first, second_space));
  EXPECT_FALSE(lists(second, first_space));

  SpaceList& list = SpaceService::Get(first->GetProfile())->space_list();
  CloseBrowserSynchronously(second);
  ASSERT_TRUE(base::test::RunUntil([&] { return !list.FindSpace(second_id); }));
  EXPECT_EQ(&WindowFeatures::From(first)->space_model(), &first_space);
}

// New Blank Window (#102, docs/design/spaces.md, "Blank windows"): a window
// with only its own tabs, which goes without a trace.
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, BlankWindowIsApart) {
  Profile* profile = browser()->GetProfile();
  SpaceService& service = *SpaceService::Get(profile);
  SpaceList& list = service.space_list();
  SpaceModel* work = list.AddSpace(1, u"Work");
  list.favorites().AddTab(list.favorites().pinned_root(), 0,
                          GURL("https://favorite.test/"), u"Favorite");
  SpaceModel& home = WindowFeatures::From(browser())->space_model();
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), GURL("data:text/html,<title>Home tab</title>")));

  ui_test_utils::BrowserCreatedObserver created;
  ASSERT_TRUE(chrome::ExecuteCommand(browser(), kNewBlankWindowCommand));
  BrowserWindowInterface* blank = created.Wait();
  ASSERT_TRUE(blank);
  WindowFeatures* features = WindowFeatures::From(blank);
  ASSERT_TRUE(features->is_blank_window());
  EXPECT_FALSE(WindowFeatures::From(browser())->is_blank_window());
  EXPECT_EQ(blank->GetProfile(), profile);
  SpaceModel& space = features->space_model();
  const base::Uuid space_id = space.id();
  EXPECT_TRUE(list.IsWindowSpace(space));
  EXPECT_EQ(list.spaces().size(), 2u);
  // On an empty tab, with the sidebar hidden here only.
  ASSERT_EQ(blank->GetTabStripModel()->count(), 1);
  EXPECT_TRUE(IsEmptyTab(blank->GetTabStripModel()->GetActiveWebContents()));
  EXPECT_TRUE(
      tabs::VerticalTabStripStateController::From(blank)->IsCollapsed());
  EXPECT_FALSE(
      tabs::VerticalTabStripStateController::From(browser())->IsCollapsed());

  // Its tabs are its own.
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      blank, GURL("data:text/html,<title>Blank tab</title>")));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return space.today_root()->children().size() == 1u; }));
  ASSERT_EQ(home.today_root()->children().size(), 1u);
  EXPECT_TRUE(base::test::RunUntil([&] {
    return home.today_root()->children()[0]->title() == u"Home tab";
  }));

  // It stays in its space, and no window or new one shows it instead.
  EXPECT_TRUE(GetSwitchableSpaces(blank).empty());
  EXPECT_FALSE(SwitchWindowToSpace(blank, profile, *work));
  EXPECT_FALSE(SwitchWindowToSpace(browser(), profile, space));
  features->AddSpaceAndSwitch();
  EXPECT_EQ(&features->space_model(), &space);
  EXPECT_EQ(list.spaces().size(), 2u);
  EXPECT_EQ(&list.active_space(), &home);
  // Nor do links and entries from elsewhere go there.
  EXPECT_EQ(FindLastActiveWindow(profile), browser());

  // Its sidebar: Today alone, and the menu button while the toolbar is off.
  ASSERT_TRUE(
      chrome::ExecuteCommand(blank, IDC_TOGGLE_VERTICAL_TABS_COLLAPSE));
  auto* view = FindDescendant<CompassSidebarView>(
      BrowserView::GetBrowserViewForBrowser(blank));
  ASSERT_TRUE(view);
  content::WebContents* contents = view->GetWebContents();
  ASSERT_TRUE(content::WaitForLoadStop(contents));
  ASSERT_EQ(true, content::EvalJs(contents,
                                  content::JsReplace(
                                      kWaitForTitles,
                                      base::ListValue().Append("Blank tab"))));
  constexpr char kShown[] = R"(
      (async (toolbar) => {
        const root =
            document.querySelector('compass-sidebar-app').shadowRoot;
        while (!!root.querySelector('#appMenu') === toolbar) {
          await new Promise(r => setTimeout(r, 20));
        }
        return ['#favorites', '.tile', '#spaceName', '#pinned', '#today',
                '#newTab', '#archiveButton', '#spaces', '#appMenu', '.space',
                '#addSpace']
            .filter(name => root.querySelector(name)?.checkVisibility())
            .join();
      })($1))";
  profile->GetPrefs()->SetBoolean(prefs::kShowToolbar, false);
  EXPECT_EQ(content::EvalJs(contents, content::JsReplace(kShown, false)),
            "#today,#newTab,#spaces,#appMenu");
  profile->GetPrefs()->SetBoolean(prefs::kShowToolbar, true);
  EXPECT_EQ(content::EvalJs(contents, content::JsReplace(kShown, true)),
            "#today,#newTab");

  // Closed, it leaves nothing: no space, no window to reopen, and its tab
  // comes back nowhere.
  const size_t reopenable =
      TabRestoreServiceFactory::GetForProfile(profile)->entries().size();
  CloseBrowserSynchronously(blank);
  ASSERT_TRUE(
      base::test::RunUntil([&] { return !list.FindSpace(space_id); }));
  EXPECT_EQ(
      TabRestoreServiceFactory::GetForProfile(profile)->entries().size(),
      reopenable);
  EXPECT_FALSE(CanUndoClose(browser()));
  EXPECT_EQ(home.today_root()->children().size(), 1u);
  EXPECT_TRUE(work->today_root()->children().empty());
}

// Cmd+Z and Cmd+Shift+T in a blank window bring back its own tabs, not the
// other windows', and the other way around.
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, BlankWindowUndoesItsOwn) {
  BrowserWindowInterface* blank = OpenBlankWindow(browser());
  ASSERT_TRUE(blank);
  for (const char* title : {"One", "Two"}) {
    ASSERT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
        blank,
        GURL(base::StrCat({"data:text/html,<title>", title, "</title>"})),
        WindowOpenDisposition::kNewForegroundTab,
        ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));
  }
  SpaceModel& space = WindowFeatures::From(blank)->space_model();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return space.today_root()->children().size() == 2u; }));
  blank->GetTabStripModel()->CloseSelectedTabs();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return space.today_root()->children().size() == 1u; }));
  EXPECT_TRUE(CanUndoClose(blank));
  EXPECT_FALSE(CanUndoClose(browser()));
  EXPECT_TRUE(UndoClose(blank));
  EXPECT_EQ(space.today_root()->children().size(), 2u);
}

// A tab closed in incognito can come back (Cmd+Z), so the window menu has
// Reopen Closed Tab on there too. Upstream's menu then read the profile's
// TabRestoreService, which incognito doesn't have: opening the menu (Alt+Space
// on Windows) crashed.
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest,
                       IncognitoWindowMenuAfterClosingATab) {
  BrowserWindowInterface* incognito = CreateIncognitoBrowser();
  ASSERT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
      incognito, GURL("data:text/html,<title>Secret</title>"),
      WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));
  incognito->GetTabStripModel()->CloseSelectedTabs();
  ASSERT_TRUE(base::test::RunUntil([&] { return CanUndoClose(incognito); }));

  auto* browser_widget = static_cast<BrowserWidget*>(
      BrowserView::GetBrowserViewForBrowser(incognito)->GetWidget());
  ui::MenuModel* menu = browser_widget->GetSystemMenuModel();
  std::optional<size_t> reopen;
  for (size_t i = 0; i < menu->GetItemCount(); ++i) {
    if (menu->GetCommandIdAt(i) == IDC_RESTORE_TAB) {
      reopen = i;
    }
  }
  ASSERT_TRUE(reopen);
  EXPECT_TRUE(menu->IsEnabledAt(*reopen));
  EXPECT_FALSE(menu->GetLabelAt(*reopen).empty());
}

// The row of spaces (#100): with the toolbar, which has the menu button, "+"
// comes right after the last space, and the gaps shrink before the row wraps.
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, SpacesRowFillsBeforeWrapping) {
  Profile* profile = browser()->GetProfile();
  SpaceList& list = SpaceService::Get(profile)->space_list();
  content::WebContents* contents = sidebar_contents();
  // Lays the row out 264px wide (a 280px sidebar's) with $1 spaces, and
  // returns its rows, the gap and how far "+" is from the last space.
  constexpr char kLayout[] = R"(
      (async (count, toolbar) => {
        const root =
            document.querySelector('compass-sidebar-app').shadowRoot;
        while (root.querySelectorAll('.space').length !== count ||
               !!root.querySelector('#appMenu') === toolbar) {
          await new Promise(r => setTimeout(r, 20));
        }
        const row = root.querySelector('#spaces');
        row.style.width = '264px';
        // Where layout puts them: they may be gliding there.
        const spaces = [...row.querySelectorAll('.space')];
        const add = row.querySelector('#addSpace');
        const all = toolbar ? [...spaces, add] : spaces;
        const first = all.filter(e => e.offsetTop === all[0].offsetTop);
        const gap = (first[first.length - 1].offsetLeft -
                     first[0].offsetLeft) / (first.length - 1) - 24;
        return [new Set(all.map(e => e.offsetTop)).size, Math.round(gap),
                add.offsetLeft + add.offsetWidth ===
                    (toolbar ? all[all.length - 2].offsetLeft + 48 +
                        (all[all.length - 1].offsetLeft -
                         all[all.length - 2].offsetLeft - 24) : 264)]
            .join();
      })($1, $2))";
  auto layout = [&](int count, bool toolbar) {
    while (static_cast<int>(list.spaces().size()) < count) {
      list.AddSpace(list.spaces().size(), u"Space");
    }
    while (static_cast<int>(list.spaces().size()) > count) {
      list.RemoveSpace(*list.spaces().back());
    }
    profile->GetPrefs()->SetBoolean(prefs::kShowToolbar, toolbar);
    return content::EvalJs(contents,
                           content::JsReplace(kLayout, count, toolbar))
        .ExtractString();
  };
  EXPECT_EQ(layout(3, true), "1,6,true");
  EXPECT_EQ(layout(9, true), "1,3,true");
  EXPECT_EQ(layout(10, true), "2,2,true");
  EXPECT_EQ(layout(7, false), "1,3,true");
  EXPECT_EQ(layout(8, false), "2,2,true");
}

IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, IncognitoHasNoPinned) {
  BrowserWindowInterface* incognito = CreateIncognitoBrowser();
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      incognito, GURL("data:text/html,<title>Secret</title>")));
  auto* view = FindDescendant<CompassSidebarView>(
      BrowserView::GetBrowserViewForBrowser(incognito));
  ASSERT_TRUE(view);
  content::WebContents* contents = view->GetWebContents();
  ASSERT_TRUE(content::WaitForLoadStop(contents));
  ASSERT_EQ(true, content::EvalJs(contents,
                                  content::JsReplace(
                                      kWaitForTitles,
                                      base::ListValue().Append("Secret"))));

  constexpr char kSections[] = R"(
      (() => {
        const root =
            document.querySelector('compass-sidebar-app').shadowRoot;
        return [...root.querySelectorAll('.section-header > span:first-child')]
            .map(span => span.textContent.trim()).join() + '|' +
            !!root.querySelector('#pinned');
      })())";
  EXPECT_EQ(content::EvalJs(contents, kSections), "Today|false");
  EXPECT_EQ(content::EvalJs(sidebar_contents(), kSections), "Today|true");

  SpaceModel& space = WindowFeatures::From(incognito)->space_model();
  EXPECT_FALSE(space.has_pinned());
  ASSERT_EQ(space.today_root()->children().size(), 1u);
  EXPECT_FALSE(space.CanMove(space.today_root()->children()[0].get(),
                             space.pinned_root()));
  EXPECT_FALSE(space.CanContain(space.pinned_root(), SidebarNode::Type::kTab));
  // Its favorites are its own, and stay.
  SpaceModel& favorites =
      WindowFeatures::From(incognito)->service().space_list().favorites();
  EXPECT_TRUE(space.CanMoveToSpace(space.today_root()->children()[0].get(),
                                   favorites, favorites.pinned_root()));
  EXPECT_NE(&favorites, &WindowFeatures::From(browser())
                             ->service()
                             .space_list()
                             .favorites());
  EXPECT_TRUE(WindowFeatures::From(browser())->space_model().has_pinned());
}

IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest,
                       FavoritesStayAcrossSpacesAndReopen) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), GURL("data:text/html,<title>One</title>")));
  ASSERT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
      browser(), GURL("data:text/html,<title>Two</title>"),
      WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));
  content::WebContents* contents = sidebar_contents();
  ASSERT_EQ(true,
            content::EvalJs(
                contents, content::JsReplace(
                              kWaitForTitles,
                              base::ListValue().Append("One").Append("Two"))));

  ASSERT_EQ(true, content::EvalJs(contents, content::JsReplace(
                                                kDrag, "Two", "#favorites",
                                                0.5)));

  WindowFeatures* features = WindowFeatures::From(browser());
  SpaceModel& favorites = features->service().space_list().favorites();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return favorites.pinned_root()->children().size() == 1u; }));
  SidebarNode* two = favorites.pinned_root()->children()[0].get();
  EXPECT_EQ(two->title(), u"Two");
  TabStripModel* tabs = browser()->tab_strip_model();
  EXPECT_TRUE(base::test::RunUntil(
      [&] { return tabs->GetWebContentsAt(0)->GetTitle() == u"Two"; }));
  EXPECT_EQ(content::EvalJs(contents, R"(
      document.querySelector('compass-sidebar-app').shadowRoot
          .querySelector('.tile').title)"),
            "Two");

  // Another space: One leaves the window, the favorite stays.
  SpaceList& list = features->service().space_list();
  features->SwitchToSpace(*list.AddSpace(1, u"Work"));
  EXPECT_TRUE(features->tab_strip_bridge().GetTab(two));

  // Closed, it stays unloaded; clicking its tile opens it again.
  tabs->CloseWebContentsAt(
      tabs->GetIndexOfTab(features->tab_strip_bridge().GetTab(two)),
      CLOSE_NONE);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return !features->tab_strip_bridge().GetTab(two) &&
           content::EvalJs(contents, R"(
               document.querySelector('compass-sidebar-app').shadowRoot
                   .querySelector('.tile').hasAttribute('unloaded'))")
                   .ExtractBool();
  }));
  ASSERT_TRUE(content::ExecJs(contents, R"(
      document.querySelector('compass-sidebar-app').shadowRoot
          .querySelector('.tile').click())"));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return features->tab_strip_bridge().GetTab(two); }));
  EXPECT_EQ(tabs->GetActiveTab(), features->tab_strip_bridge().GetTab(two));
  EXPECT_EQ(tabs->GetIndexOfTab(tabs->GetActiveTab()), 0);
}

// Drops a link on |selector| in the sidebar, the way dragging one in from a
// page or another app does.
constexpr char kDropLink[] = R"(
  (async (url, selector) => {
    const root = document.querySelector('compass-sidebar-app').shadowRoot;
    let target;
    while (!(target = root.querySelector(selector))) {
      await new Promise(r => setTimeout(r, 20));
    }
    const rect = target.getBoundingClientRect();
    const dataTransfer = new DataTransfer();
    dataTransfer.setData('text/uri-list', url);
    const init = {
      bubbles: true, cancelable: true, composed: true, dataTransfer,
      clientX: rect.left + rect.width / 2,
      clientY: rect.top + rect.height / 2,
    };
    const accepted = !target.dispatchEvent(new DragEvent('dragover', init));
    target.dispatchEvent(new DragEvent('drop', init));
    return accepted;
  })($1, $2))";

IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, DroppingALinkOpensIt) {
  ASSERT_TRUE(embedded_test_server()->Start());
  const GURL url = embedded_test_server()->GetURL("/title1.html");
  content::WebContents* contents = sidebar_contents();

  ASSERT_EQ(true, content::EvalJs(contents, content::JsReplace(
                                                kDropLink, url, "#pinned")));

  SpaceModel& model = WindowFeatures::From(browser())->space_model();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return model.pinned_root()->children().size() == 1u; }));
  EXPECT_EQ(model.pinned_root()->children()[0]->url(), url);
  TabStripModel* tabs = browser()->tab_strip_model();
  EXPECT_EQ(tabs->count(), 2);
  EXPECT_EQ(tabs->GetActiveWebContents()->GetVisibleURL(), url);
  // The sidebar itself didn't navigate.
  EXPECT_EQ(contents->GetLastCommittedURL(), GURL("chrome://compass-sidebar/"));
}

// The spaces are centered under the sidebar; "+" sits at its trailing edge,
// on their first row.
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, AddSpaceSitsAtTheEnd) {
  content::WebContents* contents = sidebar_contents();
  EXPECT_EQ(true, content::EvalJs(contents, R"(
    new Promise(resolve => {
      const check = () => {
        const root = document.querySelector('compass-sidebar-app').shadowRoot;
        const bar = root.querySelector('#spaces');
        const add = root.querySelector('#addSpace');
        const space = root.querySelector('.space');
        if (!bar || !add || !space || !bar.getBoundingClientRect().width) {
          setTimeout(check, 50);
          return;
        }
        const b = bar.getBoundingClientRect();
        const a = add.getBoundingClientRect();
        const s = space.getBoundingClientRect();
        const centered = Math.abs((s.left + s.right) / 2 -
                                  (b.left + b.right) / 2) <= 1;
        resolve(Math.abs(a.right - b.right) <= 1 && centered &&
                Math.abs((a.top + a.bottom) / 2 - (s.top + s.bottom) / 2) <= 1);
      };
      check();
    }))"));
}

// The app menu's button mirrors "+", before the spaces; upstream's is kept
// under it, unseen, and has the menu, the bubbles and the keyboard's focus
// (docs/design/command-bar.md, "The app menu's button").
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, AppMenuIsBeforeTheSpaces) {
  content::WebContents* contents = sidebar_contents();
  // How far the button is from where it should be: the row's start, on
  // "+"'s line; and where it is in the page.
  constexpr char kPlace[] = R"(
    new Promise(resolve => {
      const check = () => {
        const root = document.querySelector('compass-sidebar-app').shadowRoot;
        const menu = root.querySelector('#appMenu');
        const space = root.querySelector('.space');
        if (!menu || !space || !menu.getBoundingClientRect().width) {
          setTimeout(check, 50);
          return;
        }
        const m = menu.getBoundingClientRect();
        const b = root.querySelector('#spaces').getBoundingClientRect();
        const a = root.querySelector('#addSpace').getBoundingClientRect();
        resolve(Math.abs(m.left - b.left) <= 1 && Math.abs(m.top - a.top) <= 1
                && m.right <= space.getBoundingClientRect().left &&
                !!menu.querySelector('compass-icon'));
      };
      check();
    }))";
  EXPECT_EQ(true, content::EvalJs(contents, kPlace));

  BrowserView* browser_view = BrowserView::GetBrowserViewForBrowser(browser());
  auto* button = views::AsViewClass<AppMenuButton>(
      browser_view->GetViewByID(VIEW_ID_APP_MENU));
  ASSERT_TRUE(button);
  auto page_bounds = [&] {
    const base::ListValue rect =
        content::EvalJs(contents, R"((() => {
          const root = document.querySelector('compass-sidebar-app').shadowRoot;
          const m = root.querySelector('#appMenu').getBoundingClientRect();
          const b = root.querySelector('#spaces').getBoundingClientRect();
          return [m.left, m.top, b.width, m.height].map(Math.round);
        })())")
            .ExtractList()
            .Clone();
    return gfx::Rect(rect[0].GetInt(), rect[1].GetInt(), rect[2].GetInt(),
                     rect[3].GetInt()) +
           sidebar()->GetBoundsInScreen().OffsetFromOrigin();
  };
  auto lines_up = [&] {
    browser_view->GetWidget()->LayoutRootViewIfNecessary();
    return button->GetBoundsInScreen() == page_bounds();
  };
  EXPECT_TRUE(base::test::RunUntil(lines_up))
      << button->GetBoundsInScreen().ToString() << " "
      << page_bounds().ToString();
  EXPECT_EQ(button->parent()->layer()->opacity(), 0.f);

  // The window's height changes, and the button follows the page's.
  gfx::Rect window = browser_view->GetWidget()->GetWindowBoundsInScreen();
  window.set_height(window.height() - 80);
  browser_view->GetWidget()->SetBounds(window);
  EXPECT_TRUE(base::test::RunUntil(lines_up));

  auto has = [&](const std::string& attribute) {
    return content::EvalJs(
               contents,
               content::JsReplace(
                   "document.querySelector('compass-sidebar-app').shadowRoot"
                   ".querySelector('#appMenu').hasAttribute($1)",
                   attribute))
        .ExtractBool();
  };
#if BUILDFLAG(IS_MAC)
  // An open menu closes when another app comes to the front, such as a browser
  // test that starts meanwhile.
  views::MenuCocoaWatcherMac::SetNotificationFilterForTesting(
      views::MacNotificationFilter::IgnoreWorkspaceNotifications);
  base::ScopedClosureRunner reset_filter(base::BindOnce([] {
    views::MenuCocoaWatcherMac::SetNotificationFilterForTesting(
        views::MacNotificationFilter::DontIgnoreNotifications);
  }));
#endif
  // A click opens upstream's menu, and the button shows it.
  EXPECT_FALSE(has("open"));
  ASSERT_TRUE(content::ExecJs(contents, R"(
    document.querySelector('compass-sidebar-app').shadowRoot
        .querySelector('#appMenu').click();)"));
  EXPECT_TRUE(base::test::RunUntil([&] { return button->IsMenuShowing(); }));
  EXPECT_TRUE(base::test::RunUntil([&] { return has("open"); }));
  // With the hover's background, the top buttons' color and size.
  const std::string look = content::EvalJs(contents, R"(
    (async () => {
      const menu = document.querySelector('compass-sidebar-app').shadowRoot
                       .querySelector('#appMenu');
      // A fade that another one replaces rejects its `finished`.
      for (let fades; (fades = menu.getAnimations()).length;) {
        await Promise.allSettled(fades.map(a => a.finished));
      }
      const probe = document.createElement('div');
      probe.style.background = 'var(--color-toolbar-ink-drop-hover)';
      document.body.append(probe);
      const color = getComputedStyle(probe).backgroundColor;
      probe.remove();
      const background = getComputedStyle(menu).backgroundColor;
      const good = color !== 'rgba(0, 0, 0, 0)' && background === color &&
          menu.offsetWidth === 32 && menu.offsetHeight === 32;
      return [good, menu.hasAttribute('open'), background, color,
              menu.offsetWidth, menu.offsetHeight].join(' ');
    })())").ExtractString();
  EXPECT_TRUE(look.starts_with("true ")) << look << ", menu showing: "
                                         << button->IsMenuShowing()
                                         << ", state: " << button->GetState();
  button->CloseMenu();
  EXPECT_TRUE(base::test::RunUntil([&] { return !has("open"); }));

  // The keyboard's focus (F10) is upstream's button's; the page's shows it.
  chrome::ExecuteCommand(browser(), IDC_FOCUS_MENU_BAR);
  EXPECT_TRUE(button->HasFocus());
  EXPECT_TRUE(base::test::RunUntil([&] { return has("focused"); }));

  // The toolbar has the menu while it shows.
  PrefService* prefs = browser()->GetProfile()->GetPrefs();
  prefs->SetBoolean(prefs::kShowToolbar, true);
  EXPECT_TRUE(base::test::RunUntil([&] {
    return content::EvalJs(contents, R"(
      !document.querySelector('compass-sidebar-app').shadowRoot
          .querySelector('#appMenu'))")
        .ExtractBool();
  }));
  EXPECT_TRUE(browser_view->toolbar()->Contains(button));
  prefs->SetBoolean(prefs::kShowToolbar, false);
  EXPECT_EQ(true, content::EvalJs(contents, kPlace));
  EXPECT_TRUE(base::test::RunUntil(lines_up));
}

IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, SwitchesSpaces) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), GURL("data:text/html,<title>One</title>")));
  content::WebContents* one = browser()->tab_strip_model()->GetWebContentsAt(0);
  WindowFeatures* features = WindowFeatures::From(browser());
  SpaceModel* home = &features->space_model();
  content::WebContents* contents = sidebar_contents();

  ASSERT_TRUE(content::ExecJs(contents, R"(
    document.querySelector('compass-sidebar-app').browserProxy_.handler
        .addSpace();
  )"));

  ASSERT_TRUE(base::test::RunUntil(
      [&] { return &features->space_model() != home; }));
  EXPECT_EQ(features->space_model().name(), u"Space 2");
  EXPECT_NE(browser()->tab_strip_model()->GetActiveWebContents(), one);
  EXPECT_EQ(true, content::EvalJs(contents, R"(
    (async () => {
      const root = document.querySelector('compass-sidebar-app').shadowRoot;
      const name = () => root.querySelector('#spaceName')?.textContent.trim();
      while (name() !== 'Space 2' ||
             root.querySelectorAll('.space').length !== 2) {
        await new Promise(r => setTimeout(r, 20));
      }
      return true;
    })())"));
  // Something worth keeping in the new space, so it's parked when we leave.
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), GURL("data:text/html,<title>Two</title>")));

  // Back to the first space: the same tab, kept alive while hidden. That
  // empties the parking window, and Two goes to the same one: building one
  // on every switch cost about 15 ms of it.
  SpaceService* service = SpaceService::Get(browser()->GetProfile());
  BrowserWindowInterface* parking = service->parking_window();
  ASSERT_TRUE(parking);
  ASSERT_TRUE(content::ExecJs(contents, R"(
    document.querySelector('compass-sidebar-app').shadowRoot
        .querySelector('.space').click();
  )"));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return &features->space_model() == home; }));
  EXPECT_EQ(browser()->tab_strip_model()->count(), 1);
  EXPECT_EQ(browser()->tab_strip_model()->GetActiveWebContents(), one);
  base::RunLoop().RunUntilIdle();
  EXPECT_EQ(service->parking_window(), parking);
  EXPECT_EQ(parking->GetTabStripModel()->GetIndexOfWebContents(one),
            TabStripModel::kNoTab);
  EXPECT_EQ(parking->GetTabStripModel()->count(), 1);

  // And again, through the same parking window.
  ASSERT_TRUE(content::ExecJs(contents, R"(
    document.querySelector('compass-sidebar-app').shadowRoot
        .querySelectorAll('.space')[1].click();
  )"));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return &features->space_model() != home; }));
  EXPECT_EQ(service->parking_window(), parking);
  EXPECT_NE(parking->GetTabStripModel()->GetIndexOfWebContents(one),
            TabStripModel::kNoTab);
  ASSERT_TRUE(content::ExecJs(contents, R"(
    document.querySelector('compass-sidebar-app').shadowRoot
        .querySelector('.space').click();
  )"));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return &features->space_model() == home; }));
  EXPECT_EQ(browser()->tab_strip_model()->GetActiveWebContents(), one);

  // Emptied, it stays; closing it then closes it, empty.
  parking->GetTabStripModel()->CloseWebContentsAt(0, CLOSE_NONE);
  base::RunLoop().RunUntilIdle();
  ASSERT_EQ(service->parking_window(), parking);
  EXPECT_TRUE(parking->GetTabStripModel()->empty());
  service->CloseParkingWindow();
  ASSERT_TRUE(
      base::test::RunUntil([&] { return !service->parking_window(); }));
}

// The normal windows, but a standby window (WindowFeatures::standby()): the
// window a swap to another profile leaves is kept, hidden, for a swap back.
int CountWindowsInUse() {
  int normal = 0;
  GlobalBrowserCollection::GetInstance()->ForEach(
      [&](BrowserWindowInterface* window) {
        WindowFeatures* features = WindowFeatures::From(window);
        normal += window->GetType() == BrowserWindowInterface::TYPE_NORMAL &&
                  !(features && features->standby());
        return true;
      });
  return normal;
}

// Switches |browser|'s window to its space at |index| (0 to 8) with the
// keyboard shortcut. Returns whether the shortcut was taken.
bool PressSpaceShortcut(views::View* browser_view, int index) {
#if BUILDFLAG(IS_MAC)
  constexpr int kModifiers = ui::EF_CONTROL_DOWN;
#else
  constexpr int kModifiers = ui::EF_CONTROL_DOWN | ui::EF_SHIFT_DOWN;
#endif
  return browser_view->GetFocusManager()->ProcessAccelerator(ui::Accelerator(
      static_cast<ui::KeyboardCode>(ui::VKEY_1 + index), kModifiers));
}

// Slice 3 of docs/design/spaces.md: a space of another profile swaps the
// window, and the tabs left behind wait in their profile's parking window.
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest,
                       AnotherProfilesSpaceSwapsTheWindow) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), GURL("data:text/html,<title>One</title>")));
  content::WebContents* one = browser()->tab_strip_model()->GetWebContentsAt(0);
  Profile* profile = browser()->GetProfile();
  ProfileManager* profile_manager = g_browser_process->profile_manager();
  Profile& other = profiles::testing::CreateProfileSync(
      profile_manager, profile_manager->GenerateNextProfileDirectoryPath());
  // Listed as if it had a window, with its Home.
  SpaceDirectory::Get()->List(&other);
  SpaceModel& other_home = SpaceService::Get(&other)->space_list().active_space();
  const gfx::Rect bounds = browser()->GetWindow()->GetRestoredBounds();
  content::WebContents* contents = sidebar_contents();

  // The switcher lists both profiles' spaces; click the other's. Its ID
  // changes once the profile's file has loaded, so look it up each time.
  constexpr char kSpaceButton[] = R"(
    document.querySelector('compass-sidebar-app').shadowRoot
        .querySelector('.space[data-space-id="' + $1 + '"]'))";
  ASSERT_TRUE(base::test::RunUntil([&] {
    return content::EvalJs(
               contents,
               "!!" + content::JsReplace(kSpaceButton,
                                         other_home.id().AsLowercaseString()))
        .ExtractBool();
  }));
  ASSERT_TRUE(content::ExecJs(
      contents, content::JsReplace(kSpaceButton,
                                   other_home.id().AsLowercaseString()) +
                    ".click()"));

  BrowserWindowInterface* swapped = nullptr;
  ASSERT_TRUE(base::test::RunUntil([&] {
    GlobalBrowserCollection::GetInstance()->ForEach(
        [&](BrowserWindowInterface* window) {
          if (window->GetProfile() == &other &&
              window->GetType() == BrowserWindowInterface::TYPE_NORMAL) {
            swapped = window;
          }
          return !swapped;
        });
    return swapped != nullptr;
  }));
  SetBrowser(swapped);
  EXPECT_EQ(&WindowFeatures::From(swapped)->space_model(), &other_home);
  EXPECT_EQ(swapped->GetWindow()->GetRestoredBounds(), bounds);
  // Once it has painted, the old window empties and closes; its tab waits,
  // alive, in its profile.
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return SpaceService::Get(profile)->parking_window(); }));
  BrowserWindowInterface* parking =
      SpaceService::Get(profile)->parking_window();
  ASSERT_TRUE(
      base::test::RunUntil([&] { return CountWindowsInUse() == 1; }));
  EXPECT_EQ(parking->GetTabStripModel()->GetWebContentsAt(0), one);

  // Ctrl+1 counts across profiles; the first profile's Home is first or
  // after the other's, as the profile menu orders them.
  const std::vector<SpaceDirectory::Entry> spaces =
      GetSwitchableSpaces(swapped);
  ASSERT_EQ(spaces.size(), 2u);
  const int index = spaces[0].profile == profile ? 0 : 1;
  views::View* view = BrowserView::GetBrowserViewForBrowser(swapped);
  ASSERT_TRUE(PressSpaceShortcut(view, index));
  BrowserWindowInterface* back = nullptr;
  ASSERT_TRUE(base::test::RunUntil([&] {
    GlobalBrowserCollection::GetInstance()->ForEach(
        [&](BrowserWindowInterface* window) {
          if (window->GetProfile() == profile &&
              window->GetType() == BrowserWindowInterface::TYPE_NORMAL) {
            back = window;
          }
          return !back;
        });
    return back != nullptr;
  }));
  SetBrowser(back);
  EXPECT_EQ(back->GetTabStripModel()->GetActiveWebContents(), one);
}

// Spike, docs/design/profiles-in-place.md: a space of another profile shows
// in the same native window (the BrowserViews are exchanged), and back.
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest,
                       AnotherProfilesSpaceKeepsTheNativeWindow) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), GURL("data:text/html,<title>One</title>")));
  content::WebContents* one = browser()->tab_strip_model()->GetWebContentsAt(0);
  Profile* profile = browser()->GetProfile();
  const gfx::NativeWindow native = browser()->GetWindow()->GetNativeWindow();
  views::Widget* widget = views::Widget::GetWidgetForNativeWindow(native);
  ProfileManager* profile_manager = g_browser_process->profile_manager();
  Profile& other = profiles::testing::CreateProfileSync(
      profile_manager, profile_manager->GenerateNextProfileDirectoryPath());
  SpaceDirectory::Get()->List(&other);
  SpaceModel& other_home = SpaceService::Get(&other)->space_list().active_space();

  SetMaxTreeWaitForTesting(base::Seconds(10));
  BrowserWindowInterface* swapped =
      SwitchWindowToSpace(browser(), &other, other_home);
  ASSERT_TRUE(swapped);
  EXPECT_EQ(swapped->GetProfile(), &other);
  // Its view takes the native window once its sidebar has the tree, so the
  // sidebar never shows empty.
  bool had_tree = false;
  ASSERT_TRUE(base::test::RunUntil([&] {
    if (swapped->GetWindow()->GetNativeWindow() != native) {
      return false;
    }
    content::WebContents* contents =
        FindDescendant<CompassSidebarView>(
            BrowserView::GetBrowserViewForBrowser(swapped))
            ->GetWebContents();
    contents->GetWebUI()->GetController()->GetAs<CompassSidebarUI>()
        ->RunWhenTreeShown(base::BindLambdaForTesting([&] { had_tree = true; }));
    return true;
  }));
  EXPECT_TRUE(had_tree);
  EXPECT_EQ(BrowserView::GetBrowserViewForNativeWindow(native),
            BrowserView::GetBrowserViewForBrowser(swapped));
  EXPECT_EQ(static_cast<Profile*>(
                widget->GetNativeWindowProperty(Profile::kProfileKey)),
            &other);
  EXPECT_EQ(widget->widget_delegate(),
            static_cast<views::WidgetDelegate*>(
                BrowserView::GetBrowserViewForBrowser(swapped)));
  // The old window empties into its parking window, and stays, hidden, as
  // its profile's standby window.
  ASSERT_TRUE(
      base::test::RunUntil([&] { return CountWindowsInUse() == 1; }));
  SetBrowser(swapped);
  BrowserWindowInterface* parking =
      SpaceService::Get(profile)->parking_window();
  ASSERT_TRUE(parking);
  EXPECT_EQ(parking->GetTabStripModel()->GetWebContentsAt(0), one);

  // The new profile's window works in it: navigating, accelerators.
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      swapped, GURL("data:text/html,<title>Two</title>")));
  EXPECT_EQ(swapped->GetTabStripModel()->GetActiveWebContents()
                ->GetBrowserContext(),
            &other);
  widget->LayoutRootViewIfNecessary();
  EXPECT_FALSE(BrowserView::GetBrowserViewForBrowser(swapped)
                   ->GetBoundsInScreen()
                   .IsEmpty());

  // And back, by shortcut: the accelerators moved with the view.
  const std::vector<SpaceDirectory::Entry> spaces =
      GetSwitchableSpaces(swapped);
  ASSERT_EQ(spaces.size(), 2u);
  const int index = spaces[0].profile == profile ? 0 : 1;
  ASSERT_TRUE(PressSpaceShortcut(
      BrowserView::GetBrowserViewForBrowser(swapped), index));
  BrowserWindowInterface* back = nullptr;
  ASSERT_TRUE(base::test::RunUntil([&] {
    GlobalBrowserCollection::GetInstance()->ForEach(
        [&](BrowserWindowInterface* window) {
          if (window->GetProfile() == profile &&
              window->GetType() == BrowserWindowInterface::TYPE_NORMAL) {
            back = window;
          }
          return !back;
        });
    return back != nullptr;
  }));
  SetBrowser(back);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return back->GetWindow()->GetNativeWindow() == native; }));
  EXPECT_EQ(back->GetTabStripModel()->GetActiveWebContents(), one);
  ASSERT_TRUE(
      base::test::RunUntil([&] { return CountWindowsInUse() == 1; }));
}

// Switching between two profiles' spaces several times in a row, each switch
// as soon as the window shows the last one, before the old view has left. The
// other profile's tab has an infobar, which shows in a window built hidden and
// must leave that window's focus manager when it closes.
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest,
                       SwitchingProfilesBackAndForth) {
  SetMaxTreeWaitForTesting(base::Seconds(10));
  Profile* profile = browser()->GetProfile();
  const gfx::NativeWindow native = browser()->GetWindow()->GetNativeWindow();
  ProfileManager* profile_manager = g_browser_process->profile_manager();
  Profile& other = profiles::testing::CreateProfileSync(
      profile_manager, profile_manager->GenerateNextProfileDirectoryPath());
  SpaceDirectory::Get()->List(&other);
  SpaceModel& home = SpaceService::Get(profile)->space_list().active_space();
  SpaceModel& other_home = SpaceService::Get(&other)->space_list().active_space();

  BrowserWindowInterface* shown = browser();
  for (int i = 1; i <= 6; ++i) {
    BrowserWindowInterface* next =
        i % 2 ? SwitchWindowToSpace(shown, &other, other_home)
              : SwitchWindowToSpace(shown, profile, home);
    ASSERT_TRUE(next) << i;
    ASSERT_TRUE(base::test::RunUntil(
        [&] { return next->GetWindow()->GetNativeWindow() == native; }))
        << i;
    shown = next;
    SetBrowser(shown);
    if (i == 1) {
      CreateSimpleAlertInfoBar(
          ConfirmInfoBarCreationAllowlist::GetPassKeyForTesting(),
          infobars::ContentInfoBarManager::FromWebContents(
              shown->GetTabStripModel()->GetActiveWebContents()),
          infobars::InfoBarDelegate::TEST_INFOBAR, nullptr, u"Infobar",
          /*auto_expire=*/false, /*should_animate=*/false);
    }
  }
  ASSERT_TRUE(
      base::test::RunUntil([&] { return CountWindowsInUse() == 1; }));
  EXPECT_EQ(shown->GetProfile(), profile);
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      shown, GURL("data:text/html,<title>After</title>")));
}

// Assigning the window's space to another profile from its editor, as in
// Arc: the window swaps to that profile and reloads the page it showed.
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, SpaceEditorAssignsAProfile) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), GURL("data:text/html,<title>One</title>")));
  ProfileManager* profile_manager = g_browser_process->profile_manager();
  Profile& other = profiles::testing::CreateProfileSync(
      profile_manager, profile_manager->GenerateNextProfileDirectoryPath());
  ASSERT_TRUE(OpenSpaceEditor(sidebar_contents(), RightClickSpace(0)));
  ASSERT_TRUE(content::ExecJs(
      GetSpaceEditorContentsForTesting(),
      content::JsReplace(R"(
        (async (id) => {
          const until = async (f) => {
            while (!f()) await new Promise(r => setTimeout(r, 20));
            return f();
          };
          const root = await until(() => document.querySelector(
              'compass-space-editor-app')?.shadowRoot);
          const select = await until(() =>
              [...root.querySelectorAll('#profile option')]
                  .find(option => option.value === id)?.parentElement);
          select.value = id;
          select.dispatchEvent(new Event('change'));
        })($1))",
                         other.GetBaseName().AsUTF8Unsafe())));

  BrowserWindowInterface* swapped = nullptr;
  ASSERT_TRUE(base::test::RunUntil([&] {
    GlobalBrowserCollection::GetInstance()->ForEach(
        [&](BrowserWindowInterface* window) {
          if (window->GetProfile() == &other &&
              window->GetType() == BrowserWindowInterface::TYPE_NORMAL) {
            swapped = window;
          }
          return !swapped;
        });
    return swapped != nullptr;
  }));
  SetBrowser(swapped);
  // The same space, now the other profile's, alone in the switcher: the
  // first profile had no other space, and the new one's own Home stays out.
  SpaceDirectory* directory = SpaceDirectory::Get();
  ASSERT_EQ(directory->GetSpaces().size(), 1u);
  EXPECT_EQ(directory->GetSpaces()[0].profile, &other);
  EXPECT_EQ(&WindowFeatures::From(swapped)->space_model(),
            directory->GetSpaces()[0].space);
  EXPECT_EQ(swapped->GetTabStripModel()->GetActiveWebContents()->GetVisibleURL(),
            GURL("data:text/html,<title>One</title>"));
}


// The sidebar is the browser's UI, not a page: pinches and smart zoom never
// reach it, it stays at 100% whatever the default page zoom, and its text
// can't be selected (names being edited can).
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, BehavesLikeBrowserUI) {
  content::WebContents* contents = sidebar_contents();
  content::WebContentsDelegate* delegate = contents->GetDelegate();
  ASSERT_TRUE(delegate);
  for (blink::WebInputEvent::Type type :
       {blink::WebInputEvent::Type::kGesturePinchBegin,
        blink::WebInputEvent::Type::kGesturePinchUpdate,
        blink::WebInputEvent::Type::kGesturePinchEnd,
        blink::WebInputEvent::Type::kGestureDoubleTap}) {
    blink::WebGestureEvent event(type, blink::WebInputEvent::kNoModifiers,
                                 base::TimeTicks::Now(),
                                 blink::WebGestureDevice::kTouchpad);
    EXPECT_TRUE(delegate->PreHandleGestureEvent(contents, event));
  }
  // Scrolling still gets through.
  blink::WebGestureEvent scroll(
      blink::WebInputEvent::Type::kGestureScrollUpdate,
      blink::WebInputEvent::kNoModifiers, base::TimeTicks::Now(),
      blink::WebGestureDevice::kTouchpad);
  EXPECT_FALSE(delegate->PreHandleGestureEvent(contents, scroll));

  browser()->GetProfile()->GetZoomLevelPrefs()->SetDefaultZoomLevelPref(
      blink::ZoomFactorToZoomLevel(1.25));
  EXPECT_EQ(content::HostZoomMap::GetZoomLevel(contents), 0.0);

  EXPECT_EQ(content::EvalJs(contents, R"(
      getComputedStyle(document.querySelector('compass-sidebar-app'))
          .userSelect)"),
            "none");
  EXPECT_EQ(content::EvalJs(contents, R"(
      getComputedStyle(document.body).overscrollBehaviorX)"),
            "none");
}

// A trackpad scroll that starts sideways is a swipe: the browser takes it
// from the page (so vertical scrolls never wait on the page's script) and
// tells the page, which pulls in the next space. Vertical ones scroll.
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, SwipesAreTheBrowsers) {
  content::WebContents* contents = sidebar_contents();
  content::WebContentsDelegate* delegate = contents->GetDelegate();
  WindowFeatures* features = WindowFeatures::From(browser());
  SpaceModel* home = &features->space_model();
  SpaceModel* work = features->service().space_list().AddSpace(1, u"Work");
  using Type = blink::WebInputEvent::Type;
  using Phase = blink::WebGestureEvent::InertialPhaseState;
  auto gesture = [&](Type type, float dx, float dy,
                     Phase phase = Phase::kNonMomentum) {
    blink::WebGestureEvent event(type, blink::WebInputEvent::kNoModifiers,
                                 base::TimeTicks::Now(),
                                 blink::WebGestureDevice::kTouchpad);
    if (type == Type::kGestureScrollBegin) {
      event.data.scroll_begin.delta_x_hint = dx;
      event.data.scroll_begin.delta_y_hint = dy;
      event.data.scroll_begin.inertial_phase = phase;
    } else if (type == Type::kGestureScrollUpdate) {
      event.data.scroll_update.delta_x = dx;
      event.data.scroll_update.delta_y = dy;
      event.data.scroll_update.inertial_phase = phase;
    } else if (type == Type::kGestureScrollEnd) {
      event.data.scroll_end.inertial_phase = phase;
    }
    return delegate->PreHandleGestureEvent(contents, event);
  };

  // Vertical: the page scrolls it.
  EXPECT_FALSE(gesture(Type::kGestureScrollBegin, 0, -4));
  EXPECT_FALSE(gesture(Type::kGestureScrollUpdate, 1, -20));
  EXPECT_FALSE(gesture(Type::kGestureScrollEnd, 0, 0));
  EXPECT_EQ(&features->space_model(), home);

  // Fingers to the left, past half the sidebar: the next space. The page
  // gets the scroll's begin and end, so the input router knows it started
  // and ends it (SwipesEndThroughTheWheelQueue); only its updates are taken.
  EXPECT_FALSE(gesture(Type::kGestureScrollBegin, -6, 1));
  for (int i = 0; i < 4; ++i) {
    EXPECT_TRUE(gesture(Type::kGestureScrollUpdate, -80, 0));
  }
  EXPECT_FALSE(gesture(Type::kGestureScrollEnd, 0, 0));
  EXPECT_TRUE(
      base::test::RunUntil([&] { return &features->space_model() == work; }));

  // Its momentum's updates are swallowed; the next scroll isn't.
  EXPECT_FALSE(gesture(Type::kGestureScrollBegin, -30, 0, Phase::kMomentum));
  EXPECT_TRUE(gesture(Type::kGestureScrollUpdate, -30, 0, Phase::kMomentum));
  EXPECT_FALSE(gesture(Type::kGestureScrollEnd, 0, 0, Phase::kMomentum));
  EXPECT_FALSE(gesture(Type::kGestureScrollBegin, 0, -4));
  EXPECT_FALSE(gesture(Type::kGestureScrollUpdate, 0, -20));
  EXPECT_FALSE(gesture(Type::kGestureScrollEnd, 0, 0));

  // On macOS the momentum goes on in the same scroll, whose end comes only
  // once it dies down: its first update is the fingers lifting, which ends
  // the swipe then; the rest of it is swallowed.
  ASSERT_TRUE(content::ExecJs(contents, R"(
    (async () => {
      const app = document.querySelector('compass-sidebar-app');
      while (app.slide_ || app.swipe_) {
        await new Promise(resolve => setTimeout(resolve, 20));
      }
    })())"));
  EXPECT_FALSE(gesture(Type::kGestureScrollBegin, 6, -1));
  for (int i = 0; i < 4; ++i) {
    EXPECT_TRUE(gesture(Type::kGestureScrollUpdate, 80, 0));
  }
  EXPECT_TRUE(gesture(Type::kGestureScrollUpdate, 60, 0, Phase::kMomentum));
  EXPECT_TRUE(
      base::test::RunUntil([&] { return &features->space_model() == home; }));
  EXPECT_TRUE(gesture(Type::kGestureScrollUpdate, 50, 0, Phase::kMomentum));
  EXPECT_FALSE(gesture(Type::kGestureScrollEnd, 0, 0, Phase::kMomentum));
}

// A swipe as the trackpad sends it: wheel events with phases, which the
// input router turns into a scroll's begin, updates and end. Taking the
// begin from the page left the router thinking no scroll had started: it
// sent a begin before every update, which restarted the swipe, and never an
// end, so the page stayed mid-swipe and its entries wouldn't scroll.
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest,
                       SwipesEndThroughTheWheelQueue) {
  WindowFeatures* features = WindowFeatures::From(browser());
  SpaceModel* home = &features->space_model();
  SpaceModel* work = features->service().space_list().AddSpace(1, u"Work");
  content::WebContents* contents = sidebar_contents();
  ASSERT_TRUE(content::ExecJs(contents, R"(
    (async () => {
      const app = () => document.querySelector('compass-sidebar-app');
      while ((app()?.spaces_?.length ?? 0) < 2) {
        await new Promise(resolve => setTimeout(resolve, 20));
      }
    })())"));
  content::RenderWidgetHost* host =
      contents->GetRenderWidgetHostView()->GetRenderWidgetHost();
  const gfx::PointF point(sidebar()->width() / 2, sidebar()->height() / 2);
  using Wheel = blink::WebMouseWheelEvent;
  // One at a time: queued ones would coalesce into a single big update.
  auto wheel = [&](float dx, Wheel::Phase phase,
                   Wheel::Phase momentum = Wheel::kPhaseNone) {
    Wheel event(blink::WebInputEvent::Type::kMouseWheel,
                blink::WebInputEvent::kNoModifiers, base::TimeTicks::Now());
    event.SetPositionInWidget(point);
    event.SetPositionInScreen(point);
    event.delta_x = dx;
    event.phase = phase;
    event.momentum_phase = momentum;
    event.delta_units = ui::ScrollGranularity::kScrollByPrecisePixel;
    event.event_action = Wheel::EventAction::kScroll;
    content::InputEventAckWaiter waiter(
        host, blink::WebInputEvent::Type::kMouseWheel);
    host->ForwardWheelEvent(event);
    waiter.Wait();
  };
  // Whether the page is mid-swipe or its entries can't scroll.
  constexpr char kStuck[] = R"(
    (async () => {
      const app = document.querySelector('compass-sidebar-app');
      // A swipe that let go settles first.
      await new Promise(resolve => setTimeout(resolve, 600));
      return !!app.swipe_ ||
          app.shadowRoot.querySelector('#stage').hasAttribute('sliding');
    })())";

  // The entries follow the fingers past half the sidebar and back: letting
  // go short of a quarter stays.
  const int width = content::EvalJs(contents, R"(
    document.querySelector('compass-sidebar-app').shadowRoot
        .querySelector('#stage').clientWidth)")
                        .ExtractInt();
  ASSERT_GT(width, 80);
  wheel(-4, Wheel::kPhaseBegan);
  for (int pulled = 4; pulled < width * 0.6; pulled += 8) {
    wheel(-8, Wheel::kPhaseChanged);
  }
  EXPECT_EQ(&features->space_model(), home);
  for (int i = 0; i < width * 0.5 / 8; ++i) {
    wheel(8, Wheel::kPhaseChanged);
  }
  wheel(0, Wheel::kPhaseEnded);
  EXPECT_EQ(false, content::EvalJs(contents, kStuck));
  EXPECT_EQ(&features->space_model(), home);

  // Small steps, as a slow swipe sends, add up past half the sidebar; the
  // switch comes as the fingers lift.
  wheel(-4, Wheel::kPhaseBegan);
  for (int pulled = 4; pulled < width * 0.6; pulled += 8) {
    wheel(-8, Wheel::kPhaseChanged);
  }
  EXPECT_EQ(&features->space_model(), home);
  wheel(0, Wheel::kPhaseEnded);
  EXPECT_TRUE(
      base::test::RunUntil([&] { return &features->space_model() == work; }));
  // Its momentum doesn't start another swipe.
  wheel(-8, Wheel::kPhaseNone, Wheel::kPhaseBegan);
  for (int i = 0; i < 10; ++i) {
    wheel(-6, Wheel::kPhaseNone, Wheel::kPhaseChanged);
  }
  wheel(0, Wheel::kPhaseNone, Wheel::kPhaseEnded);
  EXPECT_EQ(false, content::EvalJs(contents, kStuck));

  // A short pull back toward the first space lets go and settles.
  wheel(4, Wheel::kPhaseBegan);
  for (int i = 0; i < 3; ++i) {
    wheel(8, Wheel::kPhaseChanged);
  }
  wheel(0, Wheel::kPhaseEnded);
  EXPECT_EQ(false, content::EvalJs(contents, kStuck));
  EXPECT_EQ(&features->space_model(), work);
}

// With spaces of two profiles there's no profile picker at startup, and the
// window shows the switcher's first space in its profile, though the profile
// used last is the other one (docs/design/spaces.md, "Startup with several
// profiles").
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest,
                       PRE_StartupShowsTheFirstSpace) {
  ProfileManager* profile_manager = g_browser_process->profile_manager();
  Profile& other = profiles::testing::CreateProfileSync(
      profile_manager, profile_manager->GenerateNextProfileDirectoryPath());
  SpaceService* service = SpaceService::Get(&other);
  ASSERT_TRUE(base::test::RunUntil([&] { return service->loaded(); }));
  SpaceDirectory* directory = SpaceDirectory::Get();
  ASSERT_TRUE(base::test::RunUntil([&] { return directory->IsLoaded(); }));
  directory->List(&other);
  SpaceModel* first = service->space_list().AddSpace(0, u"First");
  directory->MoveSpace(*first, 0);
  ASSERT_EQ(directory->GetSpaces()[0].space, first);
  service->store()->Flush();
  directory->Flush();
}

IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, StartupShowsTheFirstSpace) {
  BrowserWindowInterface* shown = nullptr;
  ASSERT_TRUE(base::test::RunUntil([&] {
    shown = nullptr;
    GlobalBrowserCollection::GetInstance()->ForEach(
        [&](BrowserWindowInterface* window) {
          WindowFeatures* features = WindowFeatures::From(window);
          if (window->GetType() == BrowserWindowInterface::TYPE_NORMAL &&
              features && !features->is_parking_window() &&
              !features->swapped_away() &&
              features->space_model().name() == u"First") {
            shown = window;
          }
          return !shown;
        });
    return shown != nullptr;
  }));
  // Not the default profile, which the test harness opened first.
  EXPECT_NE(shown->GetProfile()->GetBaseName(),
            base::FilePath::FromASCII(chrome::kInitialProfile));
  // The window it swapped from closed.
  ASSERT_TRUE(base::test::RunUntil([&] {
    int normal = 0;
    GlobalBrowserCollection::GetInstance()->ForEach(
        [&](BrowserWindowInterface* window) {
          WindowFeatures* features = WindowFeatures::From(window);
          normal += window->GetType() == BrowserWindowInterface::TYPE_NORMAL &&
                    features && !features->is_parking_window() &&
                    !features->standby();
          return true;
        });
    return normal == 1;
  }));
  SetBrowser(shown);
}

IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest,
                       DragOntoASpaceMovesTheEntryAndShortcutsSwitch) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), GURL("data:text/html,<title>One</title>")));
  ASSERT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
      browser(), GURL("data:text/html,<title>Two</title>"),
      WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));
  content::WebContents* two = browser()->tab_strip_model()->GetActiveWebContents();
  WindowFeatures* features = WindowFeatures::From(browser());
  SpaceModel* home = &features->space_model();
  SpaceModel* work = features->service().space_list().AddSpace(1, u"Work");

  ASSERT_EQ(true, content::EvalJs(sidebar_contents(),
                                  content::JsReplace(kDrag, "Two",
                                                     ".space[title='Work']",
                                                     0.5)));

  // Two moved, with its tab; the window shows One.
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return work->today_root()->children().size() == 1u; }));
  EXPECT_EQ(work->today_root()->children()[0]->title(), u"Two");
  EXPECT_EQ(home->today_root()->children().size(), 1u);
  EXPECT_EQ(browser()->tab_strip_model()->count(), 1);
  EXPECT_EQ(browser()->tab_strip_model()->GetActiveWebContents()->GetTitle(),
            u"One");

  // Ctrl+2 goes to Work, where Two is still the same page.
  EXPECT_TRUE(PressSpaceShortcut(browser_view(), 1));
  EXPECT_EQ(&features->space_model(), work);
  EXPECT_EQ(browser()->tab_strip_model()->GetActiveWebContents(), two);
  EXPECT_TRUE(PressSpaceShortcut(browser_view(), 0));
  EXPECT_EQ(&features->space_model(), home);
  // There's no third space.
  EXPECT_FALSE(PressSpaceShortcut(browser_view(), 2));
}

// An entry dragged onto another profile's space goes there too; its page loads
// again with that profile, and the window stays (docs/design/spaces.md,
// "Moving entries to another profile").
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest,
                       DraggingOntoAnotherProfilesSpace) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), GURL("data:text/html,<title>One</title>")));
  ASSERT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
      browser(), GURL("data:text/html,<title>Two</title>"),
      WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));
  SpaceModel* home = &WindowFeatures::From(browser())->space_model();
  ProfileManager* profile_manager = g_browser_process->profile_manager();
  Profile& other = profiles::testing::CreateProfileSync(
      profile_manager, profile_manager->GenerateNextProfileDirectoryPath());
  SpaceDirectory::Get()->List(&other);
  ASSERT_TRUE(
      base::test::RunUntil([] { return SpaceDirectory::Get()->IsLoaded(); }));
  SpaceModel& work = SpaceService::Get(&other)->space_list().active_space();

  ASSERT_EQ(true,
            content::EvalJs(
                sidebar_contents(),
                content::JsReplace(kDrag, "Two",
                                   ".space[data-space-id='" +
                                       work.id().AsLowercaseString() + "']",
                                   0.5)));

  ASSERT_TRUE(base::test::RunUntil(
      [&] { return work.today_root()->children().size() == 1u; }));
  SidebarNode* moved = work.today_root()->children()[0].get();
  EXPECT_EQ(moved->title(), u"Two");
  tabs::TabInterface* tab = SpaceService::Get(&other)->registry().GetTab(moved);
  ASSERT_TRUE(tab);
  EXPECT_EQ(tab->GetContents()->GetBrowserContext(), &other);
  EXPECT_EQ(home->today_root()->children().size(), 1u);
  EXPECT_EQ(browser()->tab_strip_model()->count(), 1);
  EXPECT_EQ(&WindowFeatures::From(browser())->space_model(), home);
}

// Drags the space button titled $1 onto the one titled $2, at fraction $3 of
// its width, using synthetic drag events.
constexpr char kDragSpace[] = R"(
  (async (from, to, fraction) => {
    const root = document.querySelector('compass-sidebar-app').shadowRoot;
    const until = async (f) => {
      while (!f()) await new Promise(r => setTimeout(r, 20));
      return f();
    };
    // No template literals: JsReplace() takes their $ for a placeholder.
    const button = (title) => [...root.querySelectorAll('.space')]
        .find(b => b.title === title);
    const source = await until(() => button(from));
    const target = await until(() => button(to));
    const rect = target.getBoundingClientRect();
    const init = {
      bubbles: true, cancelable: true, composed: true,
      dataTransfer: new DataTransfer(),
      clientX: rect.left + rect.width * fraction,
      clientY: rect.top + rect.height / 2,
    };
    source.dispatchEvent(new DragEvent('dragstart', init));
    target.dispatchEvent(new DragEvent('dragover', init));
    const marked = target.getAttribute('reorder');
    target.dispatchEvent(new DragEvent('drop', init));
    source.dispatchEvent(new DragEvent('dragend', init));
    return marked ?? 'none';
  })($1, $2, $3))";

IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, DraggingASpaceReordersThem) {
  WindowFeatures* features = WindowFeatures::From(browser());
  SpaceList& list = features->service().space_list();
  SpaceModel* home = &features->space_model();
  SpaceModel* work = list.AddSpace(1, u"Work");
  SpaceModel* play = list.AddSpace(2, u"Play");
  auto order = [&] {
    std::vector<SpaceModel*> spaces;
    for (const SpaceDirectory::Entry& entry :
         GetSwitchableSpaces(browser())) {
      spaces.push_back(entry.space);
    }
    return spaces;
  };
  ASSERT_THAT(order(), testing::ElementsAre(home, work, play));

  // Before Home: first.
  EXPECT_EQ("before", content::EvalJs(sidebar_contents(),
                                      content::JsReplace(kDragSpace, "Play",
                                                         "Home", 0.25)));
  ASSERT_TRUE(base::test::RunUntil([&] { return order()[0] == play; }));
  EXPECT_THAT(order(), testing::ElementsAre(play, home, work));

  // Right after itself: nothing to show, nothing moves.
  EXPECT_EQ("none", content::EvalJs(sidebar_contents(),
                                    content::JsReplace(kDragSpace, "Home",
                                                       "Work", 0.25)));
  EXPECT_THAT(order(), testing::ElementsAre(play, home, work));

  // Ctrl+1 follows the new order.
  EXPECT_TRUE(PressSpaceShortcut(browser_view(), 0));
  EXPECT_EQ(&features->space_model(), play);
}

// A space's button opens its editor in a bubble: the name, a symbol, an
// emoji from the picker, and Delete (which asks first).
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest,
                       SpaceEditorRenamesSetsIconsDeletes) {
  WindowFeatures* features = WindowFeatures::From(browser());
  SpaceModel* home = &features->space_model();
  content::WebContents* contents = sidebar_contents();
  ASSERT_TRUE(content::ExecJs(contents, R"(
    document.querySelector('compass-sidebar-app').browserProxy_.handler
        .addSpace();
  )"));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return &features->space_model() != home; }));
  SpaceModel* added = &features->space_model();

  ASSERT_TRUE(OpenSpaceEditor(contents, RightClickSpace(1)));
  ASSERT_EQ(true, InSpaceEditor(R"(
      const input = await until(() => root.querySelector('#name'));
      input.value = 'Work';
      input.dispatchEvent(new Event('change'));
      return true;)"));
  ASSERT_TRUE(base::test::RunUntil([&] { return added->name() == u"Work"; }));

  // A symbol, then an emoji from the picker (found by searching), as the
  // switcher's button shows them.
  ASSERT_EQ(true, InSpaceEditor(R"(
      root.querySelector('.icon-choice[title="Travel"]').click();
      return true;)"));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return added->icon() == *SpaceIcon::Symbol("travel"); }));
  EXPECT_EQ(true, InSpaceEditor(R"(
      root.querySelector('#emojiButton').click();
      const picker = await until(
          () => root.querySelector('compass-emoji-picker')?.shadowRoot);
      await until(() => picker.querySelector('.emoji'));
      const search = picker.querySelector('#search');
      search.value = 'rock';
      search.dispatchEvent(new Event('input', {bubbles: true}));
      const rocket = await until(
          () => picker.querySelector('.emoji[data-emoji="🚀"]'));
      rocket.click();
      // Back to the editor, whose button shows it.
      const button = await until(() => {
        const button = root.querySelector('#emojiButton');
        return button?.textContent.trim() === '🚀' && button;
      });
      return button.hasAttribute('selected');)"));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return added->icon() == *SpaceIcon::Emoji("🚀"); }));
  // An emoji typed in the search (as the system's picker does) is picked
  // with Enter: only its first character.
  EXPECT_EQ(true, InSpaceEditor(R"(
      root.querySelector('#emojiButton').click();
      const picker = await until(
          () => root.querySelector('compass-emoji-picker')?.shadowRoot);
      const search = picker.querySelector('#search');
      search.value = '🎉✨';
      search.dispatchEvent(new Event('input', {bubbles: true}));
      await until(() => picker.querySelector('.emoji[data-emoji="🎉"]'));
      search.dispatchEvent(new KeyboardEvent(
          'keydown', {key: 'Enter', bubbles: true, composed: true}));
      return true;)"));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return added->icon() == *SpaceIcon::Emoji("🎉"); }));
  EXPECT_EQ(true, content::EvalJs(contents, R"(
    (async () => {
      const root = document.querySelector('compass-sidebar-app').shadowRoot;
      const emoji = () =>
          root.querySelectorAll('.space')[1].querySelector('.space-emoji');
      while (emoji()?.textContent !== '🎉') {
        await new Promise(r => setTimeout(r, 20));
      }
      return true;
    })())"));

  // Reopened from the name: Delete asks first. The window goes back to
  // Home, and the bubble closes.
  ASSERT_TRUE(OpenSpaceEditor(contents, kDoubleClickSpaceName));
  ASSERT_EQ(true, InSpaceEditor(R"(
      (await until(() => root.querySelector('#delete'))).click();
      (await until(() => root.querySelector('#confirmDelete'))).click();
      return true;)"));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return features->service().space_list().spaces().size() == 1u;
  }));
  EXPECT_EQ(&features->space_model(), home);
  ASSERT_TRUE(
      base::test::RunUntil([] { return !GetSpaceEditorContentsForTesting(); }));
}

// The space editor's glyph button opens the glyph picker in its place:
// every glyph of the catalog by category, a search (labels, names and
// categories), the chosen one Bold. Picking one beyond the row saves
// "symbol:<name>", the button then shows it, and native menus draw it.
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, SpaceEditorPicksAGlyph) {
  SpaceModel& space = WindowFeatures::From(browser())->space_model();
  content::WebContents* contents = sidebar_contents();
  ASSERT_TRUE(OpenSpaceEditor(contents, RightClickSpace(0)));

  // The picker: categories with headings, far more glyphs than the row,
  // and a search that narrows them; ArrowDown from it reaches the first.
  EXPECT_EQ(true, InSpaceEditor(R"(
      (await until(() => root.querySelector('#glyphButton'))).click();
      const picker = await until(
          () => root.querySelector('compass-glyph-picker')?.shadowRoot);
      await until(() => picker.querySelector('.glyph'));
      if (picker.querySelector('#list').getAttribute('role') !==
          'radiogroup') return 'no radiogroup';
      if (picker.querySelectorAll('section h2').length < 10) return 'sections';
      if (picker.querySelectorAll('.glyph[role="radio"]').length < 200)
        return 'glyphs';
      if (picker.querySelectorAll('.glyph[tabindex="0"]').length !== 1)
        return 'tab stops';
      const search = picker.querySelector('#search');
      search.value = 'ghost';
      search.dispatchEvent(new Event('input', {bubbles: true}));
      const ghost = await until(() => {
        const glyphs = picker.querySelectorAll('.glyph');
        return glyphs.length === 1 && glyphs[0];
      });
      if (ghost.dataset.glyph !== 'ghost_smile') return ghost.dataset.glyph;
      // By category: "Weather" finds the weather glyphs.
      search.value = 'weather';
      search.dispatchEvent(new Event('input', {bubbles: true}));
      await until(() => picker.querySelector('.glyph[data-glyph="cloud_rain"]'));
      search.value = 'ghost';
      search.dispatchEvent(new Event('input', {bubbles: true}));
      await until(() => picker.querySelectorAll('.glyph').length === 1);
      search.dispatchEvent(new KeyboardEvent(
          'keydown', {key: 'ArrowDown', bubbles: true, composed: true}));
      if (picker.activeElement?.dataset.glyph !== 'ghost_smile')
        return 'focus';
      picker.activeElement.click();
      // Back to the editor, whose glyph button shows it, Bold.
      const button = await until(() => {
        const button = root.querySelector('#glyphButton');
        return button?.hasAttribute('selected') && button;
      });
      return button.querySelector('compass-icon').getAttribute('name') ===
          'space-ghost_smile' &&
          button.querySelector('compass-icon').hasAttribute('filled');)"));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return space.icon() == *SpaceIcon::Symbol("ghost_smile"); }));
  // Saved and synced as "symbol:ghost_smile".
  EXPECT_EQ(space.icon().kind(), SpaceIcon::Kind::kSymbol);
  EXPECT_EQ(space.icon().value(), "ghost_smile");

  // Reopened, the picker shows it chosen: checked, Bold, the tab stop.
  EXPECT_EQ(true, InSpaceEditor(R"(
      root.querySelector('#glyphButton').click();
      const picker = await until(
          () => root.querySelector('compass-glyph-picker')?.shadowRoot);
      const chosen = await until(
          () => picker.querySelector('.glyph[aria-checked="true"]'));
      return chosen.dataset.glyph === 'ghost_smile' &&
          chosen.tabIndex === 0 &&
          chosen.querySelector('compass-icon').hasAttribute('filled');)"));

  // The switcher draws it.
  EXPECT_EQ(true, content::EvalJs(contents, R"(
    (async () => {
      const root = document.querySelector('compass-sidebar-app').shadowRoot;
      const symbol = () =>
          root.querySelectorAll('.space')[0].querySelector('.space-symbol');
      while (symbol()?.getAttribute('name') !== 'space-ghost_smile') {
        await new Promise(r => setTimeout(r, 20));
      }
      return true;
    })())"));

  // Native menus (the little window's spaces, the context menus) draw it
  // from the glyph table; a name this build doesn't know draws nothing.
  const ui::ImageModel image = GetSpaceIconImage(space.icon(), 16);
  EXPECT_TRUE(image.IsVectorIcon());
  ASSERT_FALSE(image.GetVectorIcon().is_empty());
  EXPECT_STREQ(image.GetVectorIcon().vector_icon()->name,
               "compass_space_ghost_smile");
  EXPECT_EQ(image.Size(), gfx::Size(16, 16));
  EXPECT_TRUE(
      GetSpaceIconImage(*SpaceIcon::Symbol("no_such_glyph"), 16).IsEmpty());
}

// The space editor's Theme opens the theme editor in its place: the palette
// (colors, then gradients and any color), the pad's dots and their count,
// the intensity wave, the grain dial and the mode; Esc goes back, then
// closes the bubble.
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, ThemeEditorEditsTheSpace) {
  SpaceModel& space = WindowFeatures::From(browser())->space_model();
  ASSERT_TRUE(OpenSpaceEditor(sidebar_contents(), RightClickSpace(0)));
  content::WebContents* contents = GetSpaceEditorContentsForTesting();
  // |action| runs in the editor's shadow root, |editor|.
  auto in_editor = [&](std::string_view action) {
    return content::EvalJs(contents, base::StrCat({R"(
      (async () => {
        const until = async (f) => {
          while (!f()) await new Promise(r => setTimeout(r, 20));
          return f();
        };
        const root = await until(() => document.querySelector(
            'compass-space-editor-app')?.shadowRoot);
        const host = await until(
            () => root.querySelector('compass-theme-editor'));
        await host.updateComplete;
        const editor = host.shadowRoot;
        )", action, R"(
        return true;
      })())"}));
  };
  ASSERT_EQ(true, InSpaceEditor(R"(
      (await until(() => root.querySelector('#theme'))).click();
      return true;)"));

  ASSERT_EQ(true, in_editor("editor.querySelector('.swatch[title=Blue]').click();"));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return space.color() == SpaceColor::kBlue; }));

  // + adds a dot, its keys turn it, − takes it away.
  ASSERT_EQ(true, in_editor("editor.querySelector('#addColor').click();"));
  ASSERT_TRUE(base::test::RunUntil([&] { return space.gradient().size() == 1; }));
  const SpaceColor added = space.gradient()[0];
  ASSERT_EQ(true, in_editor(R"(
      const dot = await until(
          () => editor.querySelector('.dot[data-index="1"]'));
      dot.dispatchEvent(new KeyboardEvent('keydown', {key: 'ArrowRight'}));)"));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return space.gradient().size() == 1 && space.gradient()[0] != added;
  }));
  EXPECT_EQ(space.color(), SpaceColor::kBlue);
  ASSERT_EQ(true, in_editor("editor.querySelector('#removeColor').click();"));
  ASSERT_TRUE(base::test::RunUntil([&] { return space.gradient().empty(); }));

  // Dragging the big dot takes the gradient along.
  space.SetGradient({SpaceColor::kPink});
  ASSERT_EQ(true, in_editor(R"(
      await until(() => editor.querySelectorAll('.dot').length === 2);
      editor.querySelector('.dot[main]').dispatchEvent(
          new KeyboardEvent('keydown', {key: 'ArrowLeft'}));)"));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return space.color() != SpaceColor::kBlue &&
           space.gradient() != std::vector<SpaceColor>{SpaceColor::kPink};
  }));

  // The gradients' page, and any color for the main one.
  ASSERT_EQ(true, in_editor(R"(
      editor.querySelector('.page[title=Gradients]').click();
      await host.updateComplete;
      editor.querySelector('.swatch[title=Ember]').click();)"));
  ASSERT_TRUE(base::test::RunUntil([&] { return space.gradient().size() == 2; }));
  EXPECT_EQ(space.color(), SpaceColor::kRed);
  ASSERT_EQ(true, in_editor(R"(
      const input = editor.querySelector('#customColor input');
      input.value = '#12ab0f';
      input.dispatchEvent(new Event('input', {bubbles: true}));)"));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return space.color() == SpaceColor::FromRGB(0x12, 0xab, 0x0f);
  }));
  EXPECT_EQ(space.gradient().size(), 2u);

  // Intensity and grain by their keys; the dark mode.
  ASSERT_EQ(true, in_editor(R"(
      editor.querySelector('#wave').dispatchEvent(
          new KeyboardEvent('keydown', {key: 'End'}));
      editor.querySelector('#dial').dispatchEvent(
          new KeyboardEvent('keydown', {key: 'PageUp'}));
      editor.querySelector('.mode[title=Dark]').click();)"));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return space.intensity() == 1 && space.grain() > 0.09 &&
           space.appearance() == SpaceAppearance::kDark;
  }));
  // Its text reads best over the tint, which at full intensity hides the
  // frame (GetTintTextMode()).
  EXPECT_EQ(browser_view()->GetWidget()->color_mode_override(),
            GetTintTextMode(space, SK_ColorBLACK));

  // Esc goes back to the editor, then closes the bubble.
  ASSERT_EQ(true, content::EvalJs(contents, R"(
    (async () => {
      const root =
          document.querySelector('compass-space-editor-app').shadowRoot;
      document.dispatchEvent(new KeyboardEvent('keydown', {key: 'Escape'}));
      while (!root.querySelector('#name')) {
        await new Promise(r => setTimeout(r, 20));
      }
      return !root.querySelector('compass-theme-editor');
    })())"));
  ASSERT_TRUE(content::ExecJs(contents, R"(
    document.dispatchEvent(new KeyboardEvent('keydown', {key: 'Escape'}));)"));
  ASSERT_TRUE(
      base::test::RunUntil([] { return !GetSpaceEditorContentsForTesting(); }));
  // Automatic: at full intensity the tint picks the text's mode, at the
  // default the system does.
  space.SetAppearance(SpaceAppearance::kAuto);
  EXPECT_EQ(browser_view()->GetWidget()->color_mode_override(),
            GetTintTextMode(space, SK_ColorBLACK));
  space.SetIntensity(kDefaultSpaceIntensity);
  EXPECT_FALSE(browser_view()->GetWidget()->color_mode_override());
}

IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, DragIntoAFolder) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), GURL("data:text/html,<title>One</title>")));
  content::WebContents* contents = sidebar_contents();
  ASSERT_EQ(true,
            content::EvalJs(
                contents, content::JsReplace(kWaitForTitles,
                                             base::ListValue().Append("One"))));
  ASSERT_TRUE(content::ExecJs(contents, R"(
    (() => {
      const app = document.querySelector('compass-sidebar-app');
      app.browserProxy_.handler.addFolder(
          app.pinned_.id, app.pinned_.children.length, 'New Folder');
    })())"));

  ASSERT_EQ(true,
            content::EvalJs(contents, content::JsReplace(kDrag, "One",
                                                         ".folder-row", 0.5)));

  SpaceModel& model = WindowFeatures::From(browser())->space_model();
  ASSERT_TRUE(base::test::RunUntil([&] {
    return model.pinned_root()->children().size() == 1u &&
           model.pinned_root()->children()[0]->children().size() == 1u;
  }));
  const SidebarNode* folder = model.pinned_root()->children()[0].get();
  EXPECT_EQ(folder->type(), SidebarNode::Type::kFolder);
  EXPECT_EQ(folder->children()[0]->title(), u"One");
}

// Waits until the sidebar page's first folder row says it's collapsed ($1)
// or expanded, with its children hidden or shown to match.
constexpr char kWaitForFolder[] = R"(
  (async () => {
    const root = document.querySelector('compass-sidebar-app').shadowRoot;
    const matches = () => {
      const row = root.querySelector('.folder-row');
      return row &&
          row.getAttribute('aria-expanded') === String(!$1) &&
          !root.querySelector('.folder-children') === $1;
    };
    while (!matches()) {
      await new Promise(r => setTimeout(r, 20));
    }
    return true;
  })())";

IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, FolderCollapseIsShared) {
  SpaceModel& model = WindowFeatures::From(browser())->space_model();
  SidebarNode* folder = model.AddFolder(model.pinned_root(), 0, u"Work");
  model.AddTab(folder, 0, GURL("https://a.test/"), u"Inside");
  content::WebContents* contents = sidebar_contents();
  ASSERT_EQ(true, content::EvalJs(
                      contents, content::JsReplace(kWaitForFolder, false)));

  // Clicking the folder collapses it in the model, which saves it.
  ASSERT_TRUE(content::ExecJs(contents, R"(
    document.querySelector('compass-sidebar-app').shadowRoot
        .querySelector('.folder-row').click();)"));
  ASSERT_TRUE(base::test::RunUntil([&] { return folder->collapsed(); }));
  EXPECT_EQ(true, content::EvalJs(contents,
                                  content::JsReplace(kWaitForFolder, true)));

  // Another window shows it collapsed too.
  BrowserWindowInterface* second = CreateBrowser(browser()->GetProfile());
  content::WebContents* second_contents =
      FindDescendant<CompassSidebarView>(
          BrowserView::GetBrowserViewForBrowser(second))
          ->GetWebContents();
  ASSERT_TRUE(content::WaitForLoadStop(second_contents));
  EXPECT_EQ(true, content::EvalJs(second_contents,
                                  content::JsReplace(kWaitForFolder, true)));

  // Expanding it anywhere expands it everywhere.
  model.SetCollapsed(folder, false);
  EXPECT_EQ(true, content::EvalJs(contents,
                                  content::JsReplace(kWaitForFolder, false)));
  EXPECT_EQ(true, content::EvalJs(second_contents,
                                  content::JsReplace(kWaitForFolder, false)));
}

// Dividers, folders' own icons and the folder styles (docs/design/sidebar.md,
// "Dividers", "Icon and color" and "Folder style").
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, DividersAndFolderStyles) {
  SpaceModel& model = WindowFeatures::From(browser())->space_model();
  SidebarNode* folder = model.AddFolder(model.pinned_root(), 0, u"Work");
  model.SetNodeColor(folder, SpaceColor::FromRGB(0xE1, 0x1D, 0x74));
  model.SetNodeIcon(folder, *SpaceIcon::Symbol("rocket"));
  model.AddTab(folder, 0, GURL("https://a.test/"), u"A");
  SidebarNode* plain = model.AddFolder(folder, 1, u"Plain");
  model.AddTab(plain, 0, GURL("https://b.test/"), u"B");
  SidebarNode* divider = model.AddDivider(model.pinned_root(), 1, u"Later");
  content::WebContents* contents = sidebar_contents();
  // |expression| once it's truthy, with |all| to find elements.
  const auto wait_for = [&](std::string_view expression) {
    return content::EvalJs(contents, base::StrCat({R"(
      (async () => {
        const root = document.querySelector('compass-sidebar-app').shadowRoot;
        const all = selector => [...root.querySelectorAll(selector)];
        while (true) {
          const value = (() => { try { return ()", expression, R"(); }
              catch (e) { return null; } })();
          if (value) return value;
          await new Promise(resolve => setTimeout(resolve, 20));
        }
      })())"}));
  };
  EXPECT_EQ("Later",
            wait_for("all('.item-divider .divider-title')[0].textContent"));
  // The folder's own icon in its color, with a chevron in place of the
  // folder that opens; the plain one has the usual folder.
  EXPECT_EQ("rgb(225, 29, 116)",
            wait_for("getComputedStyle(all('.folder-row .own-icon')[0]).color"));
  EXPECT_EQ(1, wait_for("all('.folder-chevron').length"));
  EXPECT_EQ(1, wait_for("all('.folder-icon').length"));

  // Renaming a divider, by the menu's Rename, to nothing: a plain line.
  EXPECT_EQ(true, content::EvalJs(contents, R"(
    (async () => {
      const root = document.querySelector('compass-sidebar-app').shadowRoot;
      root.querySelector('.item-divider').dispatchEvent(
          new MouseEvent('dblclick', {bubbles: true, composed: true}));
      let input;
      while (!(input = root.querySelector('.divider-title-input'))) {
        await new Promise(resolve => setTimeout(resolve, 20));
      }
      input.value = '';
      input.dispatchEvent(new KeyboardEvent('keydown', {key: 'Enter'}));
      return true;
    })())"));
  ASSERT_TRUE(
      base::test::RunUntil([&] { return divider->title().empty(); }));
  EXPECT_EQ(true, wait_for("!root.querySelector('.divider-title')"));

  // A line in the folder's color, centered on its icon; grey for the plain
  // folder inside, whatever's around it.
  PrefService* prefs = browser()->GetProfile()->GetPrefs();
  prefs->SetInteger(prefs::kFolderStyle,
                    static_cast<int>(prefs::FolderStyle::kGuideLine));
  EXPECT_EQ("rgb(225, 29, 116)",
            wait_for("(style => style.width === '2px' && "
                     "style.backgroundColor)(getComputedStyle("
                     "all('.folder-children')[0], '::before'))"));
  EXPECT_EQ("rgba(128, 128, 128, 0.42)",
            wait_for("getComputedStyle(all('.folder-children')[1], "
                     "'::before').backgroundColor"));

  // Cards: each folder's element has the tint.
  prefs->SetInteger(prefs::kFolderStyle,
                    static_cast<int>(prefs::FolderStyle::kCards));
  EXPECT_EQ(true, wait_for("getComputedStyle(all('[folder]')[0])"
                           ".borderRadius === '12px' && "
                           "getComputedStyle(all('[folder]')[0])"
                           ".boxShadow.includes('inset')"));
  EXPECT_EQ("rgba(128, 128, 128, 0.094)",
            wait_for("getComputedStyle(all('[folder]')[1]).backgroundColor"));
}

// Folder colors and compact favorites (#35): the page draws a folder in its
// color, and favorites smaller with the setting on.
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, FolderColorsAndCompactFavorites) {
  SpaceModel& model = WindowFeatures::From(browser())->space_model();
  SidebarNode* folder = model.AddFolder(model.pinned_root(), 0, u"Work");
  model.SetFolderColor(folder, 5);
  content::WebContents* contents = sidebar_contents();
  ASSERT_EQ(true, content::EvalJs(
                      contents, content::JsReplace(kWaitForFolder, false)));
  // The folder's icon in red (#ef4444), drawn at full strength.
  EXPECT_EQ("rgb(239, 68, 68)", content::EvalJs(contents, R"(
    new Promise(resolve => {
      const look = () => {
        const icon = document.querySelector('compass-sidebar-app').shadowRoot
            .querySelector('.folder-icon[colored]');
        if (icon) {
          resolve(getComputedStyle(icon).color);
        } else {
          setTimeout(look, 50);
        }
      };
      look();
    }))"));

  browser()->GetProfile()->GetPrefs()->SetBoolean(prefs::kCompactFavorites,
                                                   true);
  EXPECT_EQ(true, content::EvalJs(contents, R"(
    new Promise(resolve => {
      const look = () => {
        const favorites = document.querySelector('compass-sidebar-app')
            .shadowRoot.querySelector('#favorites');
        if (favorites && favorites.hasAttribute('compact')) {
          resolve(true);
        } else {
          setTimeout(look, 50);
        }
      };
      look();
    }))"));
}

// Clicks the first element matching selector $1 in the sidebar page once it's
// there, and returns its tooltip.
constexpr char kClickAndGetTitle[] = R"(
  new Promise(resolve => {
    const look = () => {
      const target = document.querySelector('compass-sidebar-app').shadowRoot
          .querySelector($1);
      if (!target) {
        setTimeout(look, 20);
        return;
      }
      const title = target.title;
      target.dispatchEvent(
          new MouseEvent('click', {bubbles: true, composed: true}));
      resolve(title);
    };
    look();
  }))";

// One click on the favicon of the shown pinned tab, away from its pinned
// URL, goes back there, and its tooltip says so (#39). Another tab's favicon
// is part of its row: the click shows the tab where it is. A favorite's tile
// is all icon.
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, FaviconClickGoesBack) {
  ASSERT_TRUE(embedded_test_server()->Start());
  const GURL page = embedded_test_server()->GetURL("/title1.html");
  const GURL saved = embedded_test_server()->GetURL("/title2.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), page));
  WindowFeatures* features = WindowFeatures::From(browser());
  SpaceModel& model = features->space_model();
  tabs::TabInterface* tab = browser()->tab_strip_model()->GetActiveTab();
  SidebarNode* node = features->tab_strip_bridge().GetShownNode(tab);
  ASSERT_TRUE(node);
  chrome::ExecuteCommand(browser(), IDC_WINDOW_PIN_TAB);
  ASSERT_TRUE(model.pinned_root()->Contains(node));
  model.SetSavedUrl(node, saved, u"Saved");
  const std::string id = node->id().AsLowercaseString();
  content::WebContents* contents = sidebar_contents();
  auto click = [&](const std::string& selector) {
    return content::EvalJs(contents,
                           content::JsReplace(kClickAndGetTitle, selector));
  };
  auto url = [&] { return tab->GetContents()->GetLastCommittedURL(); };

  // Not shown: the click shows it, still on its page.
  ASSERT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
      browser(), GURL("data:text/html,<title>Other</title>"),
      WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));
  ASSERT_NE(browser()->tab_strip_model()->GetActiveTab(), tab);
  EXPECT_EQ("Double-click to go back to the pinned URL",
            click(".tab:not([active]) .favicon[away][data-node-id=\"" + id +
                  "\"]"));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return browser()->tab_strip_model()->GetActiveTab() == tab;
  }));
  EXPECT_EQ(url(), page);

  // Shown: the click goes back.
  EXPECT_EQ("Click to go back to the pinned URL",
            click(".tab[active] .favicon[away][data-node-id=\"" + id +
                  "\"]"));
  ASSERT_TRUE(base::test::RunUntil([&] { return url() == saved; }));

  // As a favorite.
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), page));
  SpaceModel& favorites = features->service().space_list().favorites();
  MoveEntry(browser()->GetProfile(), node, favorites, favorites.pinned_root(),
            0);
  node = features->tab_strip_bridge().GetShownNode(tab);
  ASSERT_TRUE(node);
  ASSERT_TRUE(favorites.pinned_root()->Contains(node));
  favorites.SetSavedUrl(node, saved, u"Saved");
  EXPECT_THAT(click(".tile[active][away]").ExtractString(),
              testing::HasSubstr("\nClick to go back to the favorite URL"));
  ASSERT_TRUE(base::test::RunUntil([&] { return url() == saved; }));
}

// The active tab's look (Settings › Design › Sidebar › Active tab): solid is
// white with dark text whatever the scheme, and the window's space stands on
// a square of its own.
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, ActiveTabLook) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), GURL("data:text/html,<title>One</title>")));
  content::WebContents* contents = sidebar_contents();
  ASSERT_EQ(true,
            content::EvalJs(
                contents, content::JsReplace(kWaitForTitles,
                                             base::ListValue().Append("One"))));
  constexpr char kWaitForLook[] = R"(
    new Promise(resolve => {
      const look = () => {
        const app = document.querySelector('compass-sidebar-app');
        const tab = app.shadowRoot.querySelector('.tab[active]');
        // Its background fades to the new one.
        if (app.getAttribute('active-tab') === $1 && tab &&
            !tab.getAnimations().length) {
          const style = getComputedStyle(tab);
          resolve(style.backgroundColor + ' ' + style.color);
        } else {
          setTimeout(look, 20);
        }
      };
      look();
    }))";
  const std::string automatic =
      content::EvalJs(contents, content::JsReplace(kWaitForLook, "automatic"))
          .ExtractString();
  EXPECT_THAT(automatic, testing::StartsWith("rgba(255, 255, 255, 0."));

  PrefService* prefs = browser()->GetProfile()->GetPrefs();
  prefs->SetInteger(prefs::kActiveTabLook,
                    static_cast<int>(prefs::ActiveTabLook::kSolid));
  EXPECT_EQ("rgb(255, 255, 255) rgb(29, 29, 31)",
            content::EvalJs(contents,
                            content::JsReplace(kWaitForLook, "solid")));
  prefs->SetInteger(prefs::kActiveTabLook,
                    static_cast<int>(prefs::ActiveTabLook::kSoft));
  EXPECT_THAT(
      content::EvalJs(contents, content::JsReplace(kWaitForLook, "soft"))
          .ExtractString(),
      testing::StartsWith("rgba(255, 255, 255, 0."));

  EXPECT_EQ(true, content::EvalJs(contents, R"(
    getComputedStyle(document.querySelector('compass-sidebar-app').shadowRoot
        .querySelector('.space[active]')).backgroundColor !==
            'rgba(0, 0, 0, 0)')"));
}

// Right-clicks the first element matching selector $1 in the sidebar page,
// in its middle. Returns whether the page took the event (its own menu
// doesn't show).
constexpr char kRightClick[] = R"(
  (() => {
    const target = document.querySelector('compass-sidebar-app').shadowRoot
        .querySelector($1);
    const rect = target.getBoundingClientRect();
    return !target.dispatchEvent(new MouseEvent('contextmenu', {
      bubbles: true, composed: true, cancelable: true, button: 2,
      clientX: rect.left + rect.width / 2, clientY: rect.top + rect.height / 2,
    }));
  })())";

IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, ContextMenus) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), GURL("data:text/html,<title>One</title>")));
  content::WebContents* contents = sidebar_contents();
  ASSERT_EQ(true,
            content::EvalJs(
                contents, content::JsReplace(kWaitForTitles,
                                             base::ListValue().Append("One"))));
  ui::MenuModel* menu = nullptr;
  gfx::Point point;
  SidebarContextMenu::SetShowCallbackForTesting(base::BindLambdaForTesting(
      [&](ui::MenuModel* model, const gfx::Point& at) {
        menu = model;
        point = at;
      }));
  auto label_index = [&](std::u16string_view label) -> std::optional<size_t> {
    for (size_t i = 0; i < menu->GetItemCount(); ++i) {
      if (menu->GetLabelAt(i) == label) {
        return i;
      }
    }
    return std::nullopt;
  };

  // A tab's menu opens where it was clicked, over its row.
  EXPECT_EQ(true, content::EvalJs(contents,
                                  content::JsReplace(kRightClick, ".tab")));
  ASSERT_TRUE(base::test::RunUntil([&] { return menu != nullptr; }));
  const int row_top = content::EvalJs(contents, R"(
    Math.round(document.querySelector('compass-sidebar-app').shadowRoot
        .querySelector('.tab').getBoundingClientRect().top))")
                          .ExtractInt();
  EXPECT_GT(point.y(), row_top);
  EXPECT_TRUE(sidebar()->GetLocalBounds().Contains(point));
  std::optional<size_t> pin = label_index(u"Pin");
  ASSERT_TRUE(pin);
  menu->ActivatedAt(*pin);
  SpaceModel& model = WindowFeatures::From(browser())->space_model();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return model.pinned_root()->children().size() == 1u; }));

  // Rename in a folder's menu edits its name in place.
  ASSERT_TRUE(content::ExecJs(contents, R"(
    (() => {
      const app = document.querySelector('compass-sidebar-app');
      app.browserProxy_.handler.addFolder(
          app.pinned_.id, app.pinned_.children.length, 'New Folder');
    })())"));
  ASSERT_TRUE(content::ExecJs(contents, R"(
    (async () => {
      const root = document.querySelector('compass-sidebar-app').shadowRoot;
      while (!root.querySelector('.folder-row')) {
        await new Promise(r => setTimeout(r, 20));
      }
    })())"));
  menu = nullptr;
  EXPECT_EQ(true, content::EvalJs(contents, content::JsReplace(
                                                kRightClick, ".folder-row")));
  ASSERT_TRUE(base::test::RunUntil([&] { return menu != nullptr; }));
  std::optional<size_t> rename = label_index(u"Rename");
  ASSERT_TRUE(rename);
  menu->ActivatedAt(*rename);
  EXPECT_EQ(true, content::EvalJs(contents, R"(
    (async () => {
      const root = document.querySelector('compass-sidebar-app').shadowRoot;
      while (!root.activeElement?.classList.contains('folder-title-input')) {
        await new Promise(r => setTimeout(r, 20));
      }
      return true;
    })())"));

  // Elsewhere, there's no menu, not even the page's own.
  menu = nullptr;
  EXPECT_EQ(true, content::EvalJs(contents,
                                  content::JsReplace(kRightClick, "#newTab")));
  // The next menu is the pinned tab's.
  EXPECT_EQ(true, content::EvalJs(contents,
                                  content::JsReplace(kRightClick, ".tab")));
  ASSERT_TRUE(base::test::RunUntil([&] { return menu != nullptr; }));
  EXPECT_TRUE(label_index(u"Unpin"));

  SidebarContextMenu::SetShowCallbackForTesting({});
}

// The + menu's New Divider, to its title's field and its Icon and Color bubble
// (docs/design/sidebar.md, "Dividers").
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, NewDividerFromTheMenu) {
  SpaceModel& model = WindowFeatures::From(browser())->space_model();
  content::WebContents* contents = sidebar_contents();
  ui::MenuModel* menu = nullptr;
  SidebarContextMenu::SetShowCallbackForTesting(base::BindLambdaForTesting(
      [&](ui::MenuModel* shown, const gfx::Point&) { menu = shown; }));
  const auto choose = [&](std::u16string_view label) {
    for (size_t i = 0; i < menu->GetItemCount(); ++i) {
      if (menu->GetLabelAt(i) == label) {
        menu->ActivatedAt(i);
        return true;
      }
    }
    return false;
  };
  ASSERT_TRUE(content::ExecJs(contents, R"(
    document.querySelector('compass-sidebar-app').shadowRoot
        .querySelector('#addSpace').click();)"));
  ASSERT_TRUE(base::test::RunUntil([&] { return menu != nullptr; }));
  ASSERT_TRUE(choose(u"New Divider"));
  ASSERT_EQ(model.pinned_root()->children().size(), 1u);
  const SidebarNode* divider = model.pinned_root()->children()[0].get();
  EXPECT_EQ("Title (optional)", content::EvalJs(contents, R"(
    (async () => {
      const root = document.querySelector('compass-sidebar-app').shadowRoot;
      while (!root.activeElement?.classList.contains('divider-title-input')) {
        await new Promise(r => setTimeout(r, 20));
      }
      return root.activeElement.placeholder;
    })())"));  ASSERT_TRUE(content::ExecJs(contents, R"(
    (input => {
      input.value = 'Later';
      input.dispatchEvent(new KeyboardEvent('keydown', {key: 'Enter'}));
    })(document.querySelector('compass-sidebar-app').shadowRoot.activeElement)
  )"));
  ASSERT_TRUE(
      base::test::RunUntil([&] { return divider->title() == u"Later"; }));

  menu = nullptr;
  EXPECT_EQ(true, content::EvalJs(contents, R"(
    document.querySelector('compass-sidebar-app').shadowRoot
        .querySelector('.item-divider').dispatchEvent(new MouseEvent(
            'contextmenu', {bubbles: true, composed: true, clientX: 40,
                            clientY: 60}));)"));
  ASSERT_TRUE(base::test::RunUntil([&] { return menu != nullptr; }));
  ASSERT_TRUE(choose(u"Icon and Color…"));
  EXPECT_TRUE(
      base::test::RunUntil([] { return GetNodeLookContentsForTesting(); }));

  SidebarContextMenu::SetShowCallbackForTesting({});
}

// Opens three titled tabs, One to Three, and waits for the sidebar to list
// them. Three is active.
void OpenThreeTabs(BrowserWindowInterface* browser, content::WebContents* sidebar) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser, GURL("data:text/html,<title>One</title>")));
  for (const char* title : {"Two", "Three"}) {
    ASSERT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
        browser,
        GURL(std::string("data:text/html,<title>") + title + "</title>"),
        WindowOpenDisposition::kNewForegroundTab,
        ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));
  }
  ASSERT_EQ(true,
            content::EvalJs(sidebar, content::JsReplace(
                                         kWaitForTitles, base::ListValue()
                                                             .Append("One")
                                                             .Append("Two")
                                                             .Append("Three"))));
}

// Hibernate Tab discards a background tab, which stays, dimmed, and loads
// again when shown (docs/design/sidebar.md, "Hibernating").
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, HibernateTab) {
  content::WebContents* contents = sidebar_contents();
  ASSERT_NO_FATAL_FAILURE(OpenThreeTabs(browser(), contents));
  ui::MenuModel* menu = nullptr;
  SidebarContextMenu::SetShowCallbackForTesting(base::BindLambdaForTesting(
      [&](ui::MenuModel* model, const gfx::Point&) { menu = model; }));
  auto label_index = [&](std::u16string_view label) -> std::optional<size_t> {
    for (size_t i = 0; i < menu->GetItemCount(); ++i) {
      if (menu->GetLabelAt(i) == label) {
        return i;
      }
    }
    return std::nullopt;
  };
  constexpr char kRowHibernated[] = R"(
    (async (wanted) => {
      const root = document.querySelector('compass-sidebar-app').shadowRoot;
      while (root.querySelector('.tab').hasAttribute('hibernated') !==
             wanted) {
        await new Promise(r => setTimeout(r, 20));
      }
      return true;
    })($1))";

  // Not the tab on screen.
  EXPECT_EQ(true, content::EvalJs(contents, content::JsReplace(
                                                kRightClick, ".tab[active]")));
  ASSERT_TRUE(base::test::RunUntil([&] { return menu != nullptr; }));
  EXPECT_FALSE(label_index(u"Hibernate Tab"));

  // One, in the background, hibernates and stays in the strip.
  menu = nullptr;
  EXPECT_EQ(true,
            content::EvalJs(contents, content::JsReplace(kRightClick, ".tab")));
  ASSERT_TRUE(base::test::RunUntil([&] { return menu != nullptr; }));
  std::optional<size_t> hibernate = label_index(u"Hibernate Tab");
  ASSERT_TRUE(hibernate);
  menu->ActivatedAt(*hibernate);
  TabStripModel* tabs = browser()->tab_strip_model();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return tabs->GetWebContentsAt(0)->WasDiscarded(); }));
  EXPECT_EQ(3, tabs->count());
  EXPECT_EQ(true, content::EvalJs(contents,
                                  content::JsReplace(kRowHibernated, true)));

  // Hibernated, it has no Hibernate Tab.
  menu = nullptr;
  EXPECT_EQ(true,
            content::EvalJs(contents, content::JsReplace(kRightClick, ".tab")));
  ASSERT_TRUE(base::test::RunUntil([&] { return menu != nullptr; }));
  EXPECT_FALSE(label_index(u"Hibernate Tab"));
  SidebarContextMenu::SetShowCallbackForTesting({});

  // Shown, it loads again.
  tabs->ActivateTabAt(0);
  EXPECT_EQ(true, content::EvalJs(contents,
                                  content::JsReplace(kRowHibernated, false)));
  EXPECT_TRUE(content::WaitForLoadStop(tabs->GetWebContentsAt(0)));
  EXPECT_EQ(u"One", tabs->GetWebContentsAt(0)->GetTitle());
}

// Memory Saver hibernates background tabs after the delay settings chose,
// leaves those kept active (Keep Tab Active, and pinned tabs with their
// switch on) and tries them again later, and hibernates a tab again after
// it was shown (docs/design/sidebar.md, "Hibernating").
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, HibernatesAfterTheDelay) {
  ASSERT_TRUE(embedded_test_server()->Start());
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), embedded_test_server()->GetURL("/title1.html")));
  for (const char* path : {"/title2.html", "/title3.html"}) {
    ASSERT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
        browser(), embedded_test_server()->GetURL(path),
        WindowOpenDisposition::kNewForegroundTab,
        ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));
  }
  TabStripModel* tabs = browser()->tab_strip_model();
  ASSERT_EQ(3, tabs->count());
  LiveTabRegistry& registry =
      SpaceService::Get(browser()->GetProfile())->registry();
  SpaceModel& model = WindowFeatures::From(browser())->space_model();
  SidebarNode* first = registry.GetNode(tabs->GetTabAtIndex(0));
  SidebarNode* second = registry.GetNode(tabs->GetTabAtIndex(1));
  ASSERT_TRUE(first);
  ASSERT_TRUE(second);
  model.Move(first, model.pinned_root(), 0);
  model.SetKeepActive(second, true);
  PrefService* local_state = g_browser_process->local_state();
  local_state->SetBoolean(compass::kKeepPinnedTabsActive, true);

  // The pref sets the policy's delay.
  local_state->SetInteger(
      performance_manager::user_tuning::prefs::kMemorySaverModeState, 2);
  local_state->SetInteger(compass::kHibernateAfterMinutes, 7);
  auto* policy =
      performance_manager::policies::MemorySaverModePolicy::GetInstance();
  ASSERT_TRUE(policy);
  EXPECT_EQ(base::Minutes(7), policy->GetTimeBeforeDiscardForTesting());
  // A test can't wait minutes.
  policy->SetCustomTimeBeforeDiscard(base::Milliseconds(200));

  // Both kept: still loaded after several tries.
  base::RunLoop wait;
  base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
      FROM_HERE, wait.QuitClosure(), base::Seconds(1));
  wait.Run();
  EXPECT_FALSE(tabs->GetWebContentsAt(0)->WasDiscarded());
  EXPECT_FALSE(tabs->GetWebContentsAt(1)->WasDiscarded());
  EXPECT_FALSE(tabs->GetWebContentsAt(2)->WasDiscarded());

  // Let go, each hibernates at its next try; the shown one never does.
  local_state->SetBoolean(compass::kKeepPinnedTabsActive, false);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return tabs->GetWebContentsAt(0)->WasDiscarded(); }));
  EXPECT_FALSE(tabs->GetWebContentsAt(1)->WasDiscarded());
  model.SetKeepActive(second, false);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return tabs->GetWebContentsAt(1)->WasDiscarded(); }));
  EXPECT_FALSE(tabs->GetWebContentsAt(2)->WasDiscarded());
  EXPECT_EQ(3, tabs->count());

  // Shown, it loads again; hidden again, it hibernates again.
  tabs->ActivateTabAt(0);
  EXPECT_TRUE(content::WaitForLoadStop(tabs->GetWebContentsAt(0)));
  EXPECT_FALSE(tabs->GetWebContentsAt(0)->WasDiscarded());
  tabs->ActivateTabAt(2);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return tabs->GetWebContentsAt(0)->WasDiscarded(); }));

  // Automatically: upstream's hours again.
  local_state->SetInteger(compass::kHibernateAfterMinutes, 0);
  EXPECT_GE(policy->GetTimeBeforeDiscardForTesting(), base::Hours(2));
  local_state->SetInteger(
      performance_manager::user_tuning::prefs::kMemorySaverModeState, 0);
}

// Pinned has no header and no hint; a click on the space's name folds it
// away, leaving the window's tab if it's pinned, and a double click still
// renames instead; the + menu has what the header had (Discord #ideas;
// docs/design/sidebar.md, "Folding Pinned away" and "The + menu").
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, FoldsPinnedAndPlusMenu) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), GURL("data:text/html,<title>One</title>")));
  ASSERT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
      browser(), GURL("data:text/html,<title>Two</title>"),
      WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));
  content::WebContents* contents = sidebar_contents();
  ASSERT_EQ(true, content::EvalJs(
                      contents, content::JsReplace(
                                    kWaitForTitles,
                                    base::ListValue().Append("One").Append(
                                        "Two"))));
  SpaceModel& model = WindowFeatures::From(browser())->space_model();

  // Empty, Pinned takes no room: no header, no hint.
  EXPECT_EQ(content::EvalJs(contents, R"(
    (() => {
      const r = document.querySelector('compass-sidebar-app').shadowRoot;
      return [r.querySelectorAll('#sections > .section-header').length,
              !!r.querySelector('#sections .hint'),
              r.querySelector('#pinned').getBoundingClientRect().height,
              r.querySelector('#spaceName').getAttribute('role')];
    })())"),
            base::ListValue().Append(1).Append(false).Append(0).Append(
                base::Value()));

  // The + menu.
  ui::MenuModel* menu = nullptr;
  SidebarContextMenu::SetShowCallbackForTesting(base::BindLambdaForTesting(
      [&](ui::MenuModel* model, const gfx::Point& at) { menu = model; }));
  auto open_plus_menu = [&]() -> std::vector<std::u16string> {
    menu = nullptr;
    EXPECT_TRUE(content::ExecJs(contents, R"(
      document.querySelector('compass-sidebar-app').shadowRoot
          .querySelector('#addSpace').click();)"));
    EXPECT_TRUE(base::test::RunUntil([&] { return menu != nullptr; }));
    std::vector<std::u16string> labels;
    for (size_t i = 0; menu && i < menu->GetItemCount(); ++i) {
      if (menu->GetTypeAt(i) != ui::MenuModel::TYPE_SEPARATOR) {
        labels.push_back(menu->GetLabelAt(i));
      }
    }
    return labels;
  };
  auto choose = [&](std::u16string_view label) {
    for (size_t i = 0; i < menu->GetItemCount(); ++i) {
      if (menu->GetLabelAt(i) == label) {
        menu->ActivatedAt(i);
        return;
      }
    }
    ADD_FAILURE() << "No " << label;
  };
  std::vector<std::u16string> labels = open_plus_menu();
  ASSERT_FALSE(labels.empty());
  EXPECT_EQ(labels.front(), u"New Space");
  EXPECT_THAT(labels, testing::IsSupersetOf({u"New Folder", u"New Easel"}));

  // One pinned, Two shown: a click on the name folds One away.
  TabStripModel* tabs = browser()->tab_strip_model();
  SidebarNode* one = SpaceService::Get(browser()->GetProfile())
                         ->registry()
                         .GetNode(tabs->GetTabAtIndex(0));
  ASSERT_TRUE(one);
  model.Move(one, model.pinned_root(), 0);
  constexpr char kPinnedTitles[] = R"(
    (async () => {
      const r = document.querySelector('compass-sidebar-app').shadowRoot;
      const titles = () => [...r.querySelectorAll('#pinned .tab .title')]
          .map(t => t.textContent.trim()).join();
      for (let i = 0; i < 100 && titles() !== $1; ++i) {
        await new Promise(resolve => setTimeout(resolve, 20));
      }
      return titles();
    })())";
  EXPECT_EQ("One", content::EvalJs(contents,
                                   content::JsReplace(kPinnedTitles, "One")));
  constexpr char kClickName[] = R"(
    (() => {
      const name = document.querySelector('compass-sidebar-app').shadowRoot
          .querySelector('#spaceName');
      for (let detail = 1; detail <= $1; ++detail) {
        name.dispatchEvent(new MouseEvent(
            'click', {bubbles: true, composed: true, detail}));
      }
      if ($1 === 2) {
        name.dispatchEvent(new MouseEvent(
            'dblclick', {bubbles: true, composed: true, detail: 2}));
      }
      return name.getAttribute('aria-expanded');
    })())";
  EXPECT_EQ("true", content::EvalJs(contents, content::JsReplace(kClickName, 1)));
  ASSERT_TRUE(base::test::RunUntil([&] { return model.pinned_collapsed(); }));
  EXPECT_EQ("", content::EvalJs(contents, content::JsReplace(kPinnedTitles, "")));

  // Showing One shows it in the folded Pinned; Two again hides it.
  tabs->ActivateTabAt(0);
  EXPECT_EQ("One", content::EvalJs(contents,
                                   content::JsReplace(kPinnedTitles, "One")));
  tabs->ActivateTabAt(1);
  EXPECT_EQ("", content::EvalJs(contents, content::JsReplace(kPinnedTitles, "")));

  // A double click renames the space: Pinned stays folded.
  EXPECT_EQ("false",
            content::EvalJs(contents, content::JsReplace(kClickName, 2)));
  base::RunLoop wait;
  base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
      FROM_HERE, wait.QuitClosure(), base::Milliseconds(500));
  wait.Run();
  EXPECT_TRUE(model.pinned_collapsed());

  // New Folder unfolds it, with the folder at its end.
  open_plus_menu();
  choose(u"New Folder");
  ASSERT_TRUE(base::test::RunUntil([&] {
    return !model.pinned_collapsed() &&
           model.pinned_root()->children().size() == 2u;
  }));
  EXPECT_EQ(model.pinned_root()->children()[1]->type(),
            SidebarNode::Type::kFolder);
  EXPECT_EQ("One", content::EvalJs(contents,
                                   content::JsReplace(kPinnedTitles, "One")));

  // New Space.
  SpaceModel* home = &model;
  open_plus_menu();
  choose(u"New Space");
  ASSERT_TRUE(base::test::RunUntil([&] {
    return &WindowFeatures::From(browser())->space_model() != home;
  }));
  SidebarContextMenu::SetShowCallbackForTesting({});
}

// Ctrl+Tab in recently used order (docs/design/sidebar.md "Recent tabs").
// A quick tap (Ctrl already up) switches to the previous entry at once.
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, RecentTabsSwitcherTap) {
  ASSERT_NO_FATAL_FAILURE(OpenThreeTabs(browser(), sidebar_contents()));
  SpaceModel& model = WindowFeatures::From(browser())->space_model();
  const base::Time now = base::Time::Now();
  // One was seen 3 hours ago, Two an hour ago; Three is on screen.
  model.SetLastActive(model.today_root()->children()[0].get(),
                      now - base::Hours(3));
  model.SetLastActive(model.today_root()->children()[1].get(),
                      now - base::Hours(1));
  TabStripModel* tabs = browser()->tab_strip_model();
  auto active_title = [&] {
    return base::UTF16ToUTF8(tabs->GetActiveWebContents()->GetTitle());
  };
  TabSwitcher* switcher = TabSwitcher::From(browser());
  ASSERT_TRUE(switcher);
  ASSERT_TRUE(switcher->IsEnabled());

  // Ctrl+Tab's command (accelerator_table.cc), as the key runs it.
  ASSERT_TRUE(chrome::ExecuteCommand(browser(), IDC_CYCLE_TO_NEXT_TAB));
  EXPECT_EQ(active_title(), "Two");
  EXPECT_FALSE(switcher->IsActive());
  // Again: back to Three, the one just left.
  ASSERT_TRUE(chrome::ExecuteCommand(browser(), IDC_CYCLE_TO_NEXT_TAB));
  EXPECT_EQ(active_title(), "Three");
  // Ctrl+Shift+Tab goes to the oldest.
  ASSERT_TRUE(chrome::ExecuteCommand(browser(), IDC_CYCLE_TO_PREV_TAB));
  EXPECT_EQ(active_title(), "One");

  // Next tab (Cmd+Option+Right, ...) stays in sidebar order.
  EXPECT_FALSE(HandleTabSwitcherCommand(browser(), IDC_SELECT_NEXT_TAB));
  // With the setting off, Ctrl+Tab isn't the switcher's either.
  browser()->GetProfile()->GetPrefs()->SetBoolean(prefs::kCtrlTabRecent,
                                                  false);
  EXPECT_FALSE(switcher->IsEnabled());
  EXPECT_FALSE(HandleTabSwitcherCommand(browser(), IDC_CYCLE_TO_NEXT_TAB));
}

// A favorite shown in the window counts as recently used: Ctrl+Tab goes back
// to it like any other tab.
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, RecentTabsSwitcherFavorite) {
  ASSERT_NO_FATAL_FAILURE(OpenThreeTabs(browser(), sidebar_contents()));
  WindowFeatures* features = WindowFeatures::From(browser());
  SpaceModel& space = features->space_model();
  SpaceModel& favorites = features->service().space_list().favorites();
  SidebarNode* one = space.today_root()->children()[0].get();
  SidebarNode* three = space.today_root()->children()[2].get();
  ASSERT_EQ(one->title(), u"One");
  MoveEntry(browser()->GetProfile(), one, favorites, favorites.pinned_root(),
            0);
  ASSERT_EQ(favorites.pinned_root()->children().size(), 1u);
  SidebarNode* fav = favorites.pinned_root()->children()[0].get();
  // Never shown as a favorite yet.
  favorites.SetLastActive(fav, base::Time());

  TabStripModel* tabs = browser()->tab_strip_model();
  TabStripBridge& bridge = features->tab_strip_bridge();
  ASSERT_TRUE(bridge.GetTab(fav));
  ASSERT_TRUE(bridge.GetTab(three));
  // Shown: the favorite, then Three.
  tabs->ActivateTabAt(tabs->GetIndexOfTab(bridge.GetTab(fav)));
  EXPECT_FALSE(fav->last_active().is_null());
  tabs->ActivateTabAt(tabs->GetIndexOfTab(bridge.GetTab(three)));

  ASSERT_TRUE(chrome::ExecuteCommand(browser(), IDC_CYCLE_TO_NEXT_TAB));
  EXPECT_EQ(tabs->GetActiveTab(), bridge.GetTab(fav));
}

// Held, Ctrl+Tab shows cards; Tab moves along them, releasing Ctrl switches
// to the picked one, Esc stays.
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, RecentTabsSwitcherCards) {
  ASSERT_NO_FATAL_FAILURE(OpenThreeTabs(browser(), sidebar_contents()));
  SpaceModel& model = WindowFeatures::From(browser())->space_model();
  const base::Time now = base::Time::Now();
  model.SetLastActive(model.today_root()->children()[0].get(),
                      now - base::Hours(3));
  model.SetLastActive(model.today_root()->children()[1].get(),
                      now - base::Hours(1));
  TabStripModel* tabs = browser()->tab_strip_model();
  auto active_title = [&] {
    return base::UTF16ToUTF8(tabs->GetActiveWebContents()->GetTitle());
  };
  TabSwitcher* switcher = TabSwitcher::From(browser());
  TabSwitcher::SetControlHeldForTesting(true);

  ASSERT_TRUE(chrome::ExecuteCommand(browser(), IDC_CYCLE_TO_NEXT_TAB));
  ASSERT_TRUE(switcher->IsActive());
  EXPECT_EQ(switcher->entry_count_for_testing(), 3u);
  EXPECT_EQ(switcher->selected_for_testing(), 1u);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return switcher->IsShowingForTesting();
  }));
  // Ctrl+Tab again.
  ASSERT_TRUE(chrome::ExecuteCommand(browser(), IDC_CYCLE_TO_NEXT_TAB));
  EXPECT_EQ(switcher->selected_for_testing(), 2u);
  EXPECT_EQ(active_title(), "Three");
  switcher->OnControlReleased();
  EXPECT_EQ(active_title(), "One");
  EXPECT_FALSE(switcher->IsActive());
  EXPECT_FALSE(switcher->IsShowingForTesting());

  // Esc goes back.
  ASSERT_TRUE(switcher->Step(1));
  switcher->OnCancel();
  EXPECT_EQ(active_title(), "One");
  EXPECT_FALSE(switcher->IsActive());
  TabSwitcher::SetControlHeldForTesting(false);
}

// W closes the picked card's entry, as its × does; the switch goes on with
// the rest, and Cmd+Z brings it back.
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, RecentTabsSwitcherClose) {
  ASSERT_NO_FATAL_FAILURE(OpenThreeTabs(browser(), sidebar_contents()));
  SpaceModel& model = WindowFeatures::From(browser())->space_model();
  const base::Time now = base::Time::Now();
  model.SetLastActive(model.today_root()->children()[0].get(),
                      now - base::Hours(3));
  model.SetLastActive(model.today_root()->children()[1].get(),
                      now - base::Hours(1));
  TabStripModel* tabs = browser()->tab_strip_model();
  auto active_title = [&] {
    return base::UTF16ToUTF8(tabs->GetActiveWebContents()->GetTitle());
  };
  TabSwitcher* switcher = TabSwitcher::From(browser());
  TabSwitcher::SetControlHeldForTesting(true);

  // Three, Two, One: Two is picked.
  ASSERT_TRUE(chrome::ExecuteCommand(browser(), IDC_CYCLE_TO_NEXT_TAB));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return switcher->IsShowingForTesting();
  }));
  switcher->OnClose();
  EXPECT_EQ(tabs->count(), 2);
  EXPECT_EQ(model.today_root()->children().size(), 2u);
  // Still switching, the cards shown again without it; One is picked.
  ASSERT_TRUE(switcher->IsActive());
  EXPECT_TRUE(switcher->IsShowingForTesting());
  EXPECT_EQ(switcher->entry_count_for_testing(), 2u);
  EXPECT_EQ(switcher->view_for_testing()->children().size(), 2u);
  EXPECT_EQ(switcher->selected_for_testing(), 1u);
  EXPECT_EQ(active_title(), "Three");
  switcher->OnControlReleased();
  EXPECT_EQ(active_title(), "One");
  TabSwitcher::SetControlHeldForTesting(false);

  // As the sidebar's ×: one step for Cmd+Z.
  EXPECT_TRUE(UndoClose(browser()));
  EXPECT_EQ(model.today_root()->children().size(), 3u);
}

// The cards fit the window: they shrink, then show a few at a time, the row
// sliding to keep the picked one in view.
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, RecentTabsSwitcherFits) {
  ASSERT_NO_FATAL_FAILURE(OpenThreeTabs(browser(), sidebar_contents()));
  for (const char* title : {"Four", "Five", "Six"}) {
    ASSERT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
        browser(),
        GURL(std::string("data:text/html,<title>") + title + "</title>"),
        WindowOpenDisposition::kNewForegroundTab,
        ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));
  }
  // As narrow as the window goes (680 on macOS).
  views::Widget* window =
      BrowserView::GetBrowserViewForBrowser(browser())->GetWidget();
  gfx::Rect narrow = window->GetWindowBoundsInScreen();
  narrow.set_width(400);
  window->SetBounds(narrow);

  TabSwitcher* switcher = TabSwitcher::From(browser());
  TabSwitcher::SetControlHeldForTesting(true);
  ASSERT_TRUE(chrome::ExecuteCommand(browser(), IDC_CYCLE_TO_NEXT_TAB));
  ASSERT_EQ(switcher->entry_count_for_testing(), 6u);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return switcher->IsShowingForTesting();
  }));
  // The cards that show: side by side, each its own size, in the window.
  auto showing = [&] {
    views::View* view = switcher->view_for_testing();
    view->GetWidget()->LayoutRootViewIfNecessary();
    std::vector<size_t> shown;
    int x = 0;
    for (size_t i = 0; i < view->children().size(); ++i) {
      views::View* card = view->children()[i];
      if (!card->GetVisible()) {
        continue;
      }
      shown.push_back(i);
      EXPECT_EQ(card->width(), card->GetPreferredSize().width());
      EXPECT_GE(card->x(), x);
      x = card->bounds().right();
    }
    EXPECT_LE(x, view->width());
    EXPECT_TRUE(window->GetWindowBoundsInScreen().Contains(
        view->GetWidget()->GetWindowBoundsInScreen()));
    return shown;
  };
  const std::vector<size_t> first = showing();
  ASSERT_GE(first.size(), 2u);
  ASSERT_LT(first.size(), 6u);
  EXPECT_EQ(first.front(), 0u);
  // Going past the last card slides the row by one.
  const size_t count = first.size();
  for (size_t i = 1; i < count; ++i) {
    ASSERT_TRUE(chrome::ExecuteCommand(browser(), IDC_CYCLE_TO_NEXT_TAB));
  }
  EXPECT_EQ(switcher->selected_for_testing(), count);
  const std::vector<size_t> slid = showing();
  ASSERT_EQ(slid.size(), count);
  EXPECT_EQ(slid.front(), 1u);
  EXPECT_EQ(slid.back(), count);
  switcher->Cancel();
  TabSwitcher::SetControlHeldForTesting(false);
}

// Clear in Today's header closes every Today tab; the window stays.
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, ClearClosesTodaysTabs) {
  content::WebContents* contents = sidebar_contents();
  OpenThreeTabs(browser(), contents);
  ASSERT_TRUE(content::ExecJs(contents, R"(
    document.querySelector('compass-sidebar-app').shadowRoot
        .querySelector('#clearToday').click();)"));

  SpaceModel& model = WindowFeatures::From(browser())->space_model();
  ASSERT_TRUE(base::test::RunUntil([&] {
    for (int i = 0; i < browser()->tab_strip_model()->count(); ++i) {
      if (browser()->tab_strip_model()->GetWebContentsAt(i)->GetVisibleURL()
              .SchemeIs("data")) {
        return false;
      }
    }
    return true;
  }));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return model.today_root()->children().empty() ||
           browser()->tab_strip_model()->count() == 1;
  }));
  EXPECT_FALSE(browser()->tab_strip_model()->empty());
  for (const auto& entry : model.today_root()->children()) {
    EXPECT_FALSE(entry->url().SchemeIs("data"));
  }
}

IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, FoldersInToday) {
  content::WebContents* contents = sidebar_contents();
  OpenThreeTabs(browser(), contents);
  ASSERT_TRUE(content::ExecJs(contents, R"(
    document.querySelector('compass-sidebar-app').shadowRoot
        .querySelector('#newTodayFolder').click();)"));

  // Into the folder, at the top of Today: its tab leads the strip.
  ASSERT_EQ(true, content::EvalJs(contents,
                                  content::JsReplace(kDrag, "Three",
                                                     "#today .folder-row",
                                                     0.5)));

  SpaceModel& model = WindowFeatures::From(browser())->space_model();
  ASSERT_TRUE(base::test::RunUntil([&] {
    return model.today_root()->children().size() == 3u &&
           model.today_root()->children()[0]->children().size() == 1u;
  }));
  const SidebarNode* folder = model.today_root()->children()[0].get();
  EXPECT_EQ(folder->type(), SidebarNode::Type::kFolder);
  EXPECT_EQ(folder->children()[0]->title(), u"Three");
  ASSERT_TRUE(base::test::RunUntil([&] {
    return browser()->tab_strip_model()->GetWebContentsAt(0)->GetTitle() ==
           u"Three";
  }));
  // Still live, still the active tab.
  EXPECT_EQ(browser()->tab_strip_model()->GetActiveWebContents()->GetTitle(),
            u"Three");
}

IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, SplitsShowSideBySide) {
  content::WebContents* contents = sidebar_contents();
  OpenThreeTabs(browser(), contents);
  SpaceModel& model = WindowFeatures::From(browser())->space_model();
  MultiContentsView* view =
      BrowserView::GetBrowserViewForBrowser(browser())->multi_contents_view();
  ASSERT_FALSE(view->IsInSplitView());

  // One and Three, the active tab: the window shows both, and the sidebar
  // one row for them.
  model.Split(model.today_root()->children()[0].get(),
              model.today_root()->children()[2].get());
  ASSERT_TRUE(base::test::RunUntil([&] { return view->IsInSplitView(); }));
  EXPECT_EQ(true, content::EvalJs(contents, R"(
    (async () => {
      const root = document.querySelector('compass-sidebar-app').shadowRoot;
      while (root.querySelectorAll('#today .split .pane').length !== 2) {
        await new Promise(r => setTimeout(r, 20));
      }
      return true;
    })())"));

  // Separated, it's one page again.
  model.Unsplit(model.today_root()->children()[0].get());
  ASSERT_TRUE(base::test::RunUntil([&] { return !view->IsInSplitView(); }));
  EXPECT_EQ(model.today_root()->children().size(), 3u);
}

// Up to four panes, in a row (docs/design/sidebar.md, "Split tabs").
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, SplitsOfFourShowSideBySide) {
  content::WebContents* contents = sidebar_contents();
  OpenThreeTabs(browser(), contents);
  ASSERT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
      browser(), GURL("data:text/html,<title>Four</title>"),
      WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));
  SpaceModel& model = WindowFeatures::From(browser())->space_model();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return model.today_root()->children().size() == 4u; }));
  MultiContentsView* view =
      BrowserView::GetBrowserViewForBrowser(browser())->multi_contents_view();
  // The panes that show, in order.
  auto shown = [&] {
    std::vector<ContentsContainerView*> panes;
    for (ContentsContainerView* pane : view->contents_container_views()) {
      if (pane->GetVisible() && pane->contents_view()->web_contents()) {
        panes.push_back(pane);
      }
    }
    std::ranges::sort(panes, {}, [](ContentsContainerView* pane) {
      return pane->GetBoundsInScreen().x();
    });
    return panes;
  };

  SidebarNode* split = model.Split(model.today_root()->children()[0].get(),
                                   model.today_root()->children()[1].get());
  model.Split(split, model.today_root()->children()[1].get());
  model.Split(split, model.today_root()->children()[1].get());
  ASSERT_EQ(split->children().size(), 4u);
  ASSERT_TRUE(base::test::RunUntil([&] { return shown().size() == 4u; }));
  EXPECT_TRUE(view->IsInSplitView());
  // Side by side, each a fair share of the width, none over another.
  views::test::RunScheduledLayout(
      BrowserView::GetBrowserViewForBrowser(browser()));
  std::vector<ContentsContainerView*> panes = shown();
  for (size_t i = 0; i < panes.size(); ++i) {
    EXPECT_GT(panes[i]->width(), view->width() / 8);
    if (i > 0) {
      EXPECT_LE(panes[i - 1]->GetBoundsInScreen().right(),
                panes[i]->GetBoundsInScreen().x());
    }
  }
  EXPECT_EQ(true, content::EvalJs(contents, R"(
    (async () => {
      const root = document.querySelector('compass-sidebar-app').shadowRoot;
      while (root.querySelectorAll('#today .split .pane').length !== 4) {
        await new Promise(r => setTimeout(r, 20));
      }
      return true;
    })())"));

  // The third pane's title changes while it's the active tab: upstream's
  // accessible tab label knew only two panes (left/right, top/bottom) and
  // crashed past them (20261219.0031). With more, the title alone.
  content::WebContents* third = panes[2]->contents_view()->web_contents();
  browser()->tab_strip_model()->ActivateTabAt(
      browser()->tab_strip_model()->GetIndexOfWebContents(third));
  ASSERT_TRUE(content::ExecJs(third, "document.title = 'Third pane'"));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return third->GetTitle() == u"Third pane"; }));
  EXPECT_NE(BrowserView::GetBrowserViewForBrowser(browser())
                ->GetAccessibleWindowTitle()
                .find(u"Third pane"),
            std::u16string::npos);

  // A pane closes: three are left, still split.
  const int closing = browser()->tab_strip_model()->GetIndexOfWebContents(
      panes[1]->contents_view()->web_contents());
  browser()->tab_strip_model()->CloseWebContentsAt(closing, CLOSE_NONE);
  ASSERT_TRUE(base::test::RunUntil([&] { return shown().size() == 3u; }));
  EXPECT_EQ(split->children().size(), 3u);

  // Separated, it's one page again.
  model.Unsplit(split);
  ASSERT_TRUE(base::test::RunUntil([&] { return !view->IsInSplitView(); }));
  EXPECT_EQ(shown().size(), 1u);
}

// Split layouts (docs/design/sidebar.md, "Split layouts", issue #33): a
// split of four stacked, then in a grid, sized as its entry says; down to
// three, two above one across the bottom.
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, SplitsShowStackedAndAsGrid) {
  using Layout = SidebarNode::SplitLayout;
  content::WebContents* contents = sidebar_contents();
  OpenThreeTabs(browser(), contents);
  ASSERT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
      browser(), GURL("data:text/html,<title>Four</title>"),
      WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));
  SpaceModel& model = WindowFeatures::From(browser())->space_model();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return model.today_root()->children().size() == 4u; }));
  BrowserView* browser_view = BrowserView::GetBrowserViewForBrowser(browser());
  MultiContentsView* view = browser_view->multi_contents_view();
  // The panes that show, in the split's order.
  auto shown = [&] {
    std::vector<ContentsContainerView*> panes;
    for (ContentsContainerView* pane : view->contents_container_views()) {
      if (pane->GetVisible() && pane->contents_view()->web_contents()) {
        panes.push_back(pane);
      }
    }
    return panes;
  };
  SidebarNode* split = model.Split(model.today_root()->children()[0].get(),
                                   model.today_root()->children()[1].get());
  model.Split(split, model.today_root()->children()[1].get());
  model.Split(split, model.today_root()->children()[1].get());
  ASSERT_TRUE(base::test::RunUntil([&] { return shown().size() == 4u; }));

  // Stacked: each a fair share of the height, across the whole width.
  model.SetSplitLayout(split, Layout::kStacked);
  views::test::RunScheduledLayout(browser_view);
  std::vector<ContentsContainerView*> panes = shown();
  ASSERT_EQ(panes.size(), 4u);
  for (size_t i = 0; i < panes.size(); ++i) {
    EXPECT_GT(panes[i]->height(), view->height() / 8);
    EXPECT_GT(panes[i]->width(), view->width() / 2);
    if (i > 0) {
      EXPECT_LE(panes[i - 1]->bounds().bottom(), panes[i]->y());
    }
  }

  // A grid, its first column 30% wide and its first row 60% high.
  model.SetSplitLayout(split, Layout::kGrid, {30, 60});
  views::test::RunScheduledLayout(browser_view);
  panes = shown();
  ASSERT_EQ(panes.size(), 4u);
  EXPECT_EQ(panes[0]->y(), panes[1]->y());
  EXPECT_LT(panes[0]->bounds().right(), panes[1]->x());
  EXPECT_LT(panes[0]->bounds().bottom(), panes[2]->y());
  EXPECT_EQ(panes[2]->y(), panes[3]->y());
  EXPECT_EQ(panes[0]->x(), panes[2]->x());
  EXPECT_LT(panes[0]->width(), panes[1]->width());
  EXPECT_GT(panes[0]->height(), panes[2]->height());

  // Three: two above one across the bottom.
  browser()->tab_strip_model()->CloseWebContentsAt(
      browser()->tab_strip_model()->GetIndexOfWebContents(
          panes[3]->contents_view()->web_contents()),
      CLOSE_NONE);
  ASSERT_TRUE(base::test::RunUntil([&] { return shown().size() == 3u; }));
  views::test::RunScheduledLayout(browser_view);
  panes = shown();
  EXPECT_EQ(panes[0]->y(), panes[1]->y());
  EXPECT_LT(panes[0]->bounds().bottom(), panes[2]->y());
  EXPECT_GT(panes[2]->width(), panes[0]->width() + panes[1]->width());
  EXPECT_EQ(split->split_layout(), Layout::kGrid);
}

// A pane dragged by its mini toolbar onto another pane (issue #33): side by
// side, it goes before or after that pane; in a grid, the two swap.
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, DraggingAPaneMovesIt) {
  content::WebContents* contents = sidebar_contents();
  OpenThreeTabs(browser(), contents);
  SpaceModel& model = WindowFeatures::From(browser())->space_model();
  BrowserView* browser_view = BrowserView::GetBrowserViewForBrowser(browser());
  MultiContentsView* view = browser_view->multi_contents_view();
  SidebarNode* split = model.Split(model.today_root()->children()[0].get(),
                                   model.today_root()->children()[1].get());
  model.Split(split, model.today_root()->children()[1].get());
  ASSERT_TRUE(base::test::RunUntil([&] {
    size_t count = 0;
    for (ContentsContainerView* pane : view->contents_container_views()) {
      count += pane->GetVisible() && pane->contents_view()->web_contents();
    }
    return count == 3u;
  }));
  views::test::RunScheduledLayout(browser_view);
  auto container_of = [&](const SidebarNode* pane) -> ContentsContainerView* {
    for (ContentsContainerView* container : view->contents_container_views()) {
      content::WebContents* page = container->contents_view()->web_contents();
      if (container->GetVisible() && page &&
          WindowFeatures::From(browser())->tab_strip_bridge().GetShownNode(
              tabs::TabInterface::GetFromContents(page)) == pane) {
        return container;
      }
    }
    return nullptr;
  };
  // Drags |pane| by its toolbar to |fraction| across |onto|'s width.
  auto drag = [&](const SidebarNode* pane, const SidebarNode* onto,
                  double fraction) {
    ContentsContainerView* from = container_of(pane);
    ContentsContainerView* to = container_of(onto);
    ASSERT_TRUE(from && to);
    views::View* toolbar = from->mini_toolbar();
    ASSERT_TRUE(toolbar);
    gfx::Point target(to->x() + to->width() * fraction, to->y() + 20);
    views::View::ConvertPointToTarget(view, toolbar, &target);
    const gfx::Point start(2, 2);
    toolbar->OnMousePressed(ui::MouseEvent(
        ui::EventType::kMousePressed, start, start, base::TimeTicks::Now(),
        ui::EF_LEFT_MOUSE_BUTTON, ui::EF_LEFT_MOUSE_BUTTON));
    for (const gfx::Point& point : {start + gfx::Vector2d(10, 0), target}) {
      toolbar->OnMouseDragged(ui::MouseEvent(
          ui::EventType::kMouseDragged, point, point, base::TimeTicks::Now(),
          ui::EF_LEFT_MOUSE_BUTTON, 0));
    }
    toolbar->OnMouseReleased(ui::MouseEvent(
        ui::EventType::kMouseReleased, target, target, base::TimeTicks::Now(),
        ui::EF_LEFT_MOUSE_BUTTON, ui::EF_LEFT_MOUSE_BUTTON));
  };
  SidebarNode* a = split->children()[0].get();
  SidebarNode* b = split->children()[1].get();
  SidebarNode* c = split->children()[2].get();

  // The first onto the right half of the last: after it.
  drag(a, c, 0.75);
  EXPECT_EQ(split->children()[0].get(), b);
  EXPECT_EQ(split->children()[1].get(), c);
  EXPECT_EQ(split->children()[2].get(), a);
  ASSERT_TRUE(base::test::RunUntil([&] {
    views::test::RunScheduledLayout(browser_view);
    ContentsContainerView* first = container_of(b);
    ContentsContainerView* last = container_of(a);
    return first && last && first->x() < last->x();
  }));

  // In a grid, the two swap.
  model.SetSplitLayout(split, SidebarNode::SplitLayout::kGrid);
  views::test::RunScheduledLayout(browser_view);
  drag(a, b, 0.25);
  EXPECT_EQ(split->children()[0].get(), a);
  EXPECT_EQ(split->children()[1].get(), c);
  EXPECT_EQ(split->children()[2].get(), b);
}

// In the sidebar, a split picked up by a pane and dropped on another pane
// of its own row moves that pane there (issue #33).
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, DroppingAPaneOnItsSplitMovesIt) {
  content::WebContents* contents = sidebar_contents();
  OpenThreeTabs(browser(), contents);
  SpaceModel& model = WindowFeatures::From(browser())->space_model();
  SidebarNode* split = model.Split(model.today_root()->children()[0].get(),
                                   model.today_root()->children()[1].get());
  model.Split(split, model.today_root()->children()[1].get());
  const std::u16string first = split->children()[0]->title();
  ASSERT_EQ(true, content::EvalJs(contents, R"(
    (async () => {
      const root = document.querySelector('compass-sidebar-app').shadowRoot;
      let panes;
      while ((panes = root.querySelectorAll('#today .split .pane')).length !==
             3) {
        await new Promise(r => setTimeout(r, 20));
      }
      const row = panes[0].closest('.row');
      const from = panes[0].getBoundingClientRect();
      const to = panes[2].getBoundingClientRect();
      const at = (rect, fraction) => ({
        bubbles: true, cancelable: true, composed: true,
        dataTransfer: new DataTransfer(),
        clientX: rect.left + rect.width * fraction,
        clientY: rect.top + rect.height / 2,
      });
      row.dispatchEvent(new DragEvent('dragstart', at(from, 0.5)));
      panes[2].dispatchEvent(new DragEvent('dragover', at(to, 0.75)));
      panes[2].dispatchEvent(new DragEvent('drop', at(to, 0.75)));
      row.dispatchEvent(new DragEvent('dragend', at(to, 0.75)));
      return true;
    })())"));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return split->children()[2]->title() == first; }));
  EXPECT_EQ(split->children().size(), 3u);
}

IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, DropOnATabSplitsThem) {
  content::WebContents* contents = sidebar_contents();
  OpenThreeTabs(browser(), contents);

  // One onto the middle of Three, its right half: Three, then One.
  ASSERT_EQ(true, content::EvalJs(
                      contents, content::JsReplace(
                                    kDrag, "One",
                                    "#today .tab.row[title='Three']", 0.5)));

  SpaceModel& model = WindowFeatures::From(browser())->space_model();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return model.today_root()->children().size() == 2u; }));
  const SidebarNode* split = model.today_root()->children()[1].get();
  ASSERT_EQ(split->type(), SidebarNode::Type::kSplit);
  EXPECT_EQ(split->children()[0]->title(), u"Three");
  EXPECT_EQ(split->children()[1]->title(), u"One");
  MultiContentsView* view =
      BrowserView::GetBrowserViewForBrowser(browser())->multi_contents_view();
  ASSERT_TRUE(base::test::RunUntil([&] { return view->IsInSplitView(); }));
}

// Double-clicks the tab row titled $1, types $2 into its name and presses
// Enter. Returns the row's title once it shows $3.
constexpr char kRenameTab[] = R"(
  (async (title, name, shown) => {
    const root = document.querySelector('compass-sidebar-app').shadowRoot;
    const until = async (f) => {
      while (!f()) await new Promise(r => setTimeout(r, 20));
      return f();
    };
    const row = await until(() => [...root.querySelectorAll('.tab.row')]
        .find(r => r.title === title));
    row.dispatchEvent(new MouseEvent('dblclick', {bubbles: true}));
    const input = await until(() => root.activeElement?.classList.contains(
        'tab-title-input') && root.activeElement);
    input.value = name;
    input.dispatchEvent(new KeyboardEvent('keydown', {key: 'Enter'}));
    return (await until(() => [...root.querySelectorAll('.tab.row')]
        .find(r => r.title === shown))).querySelector('.title')
        .textContent.trim();
  })($1, $2, $3))";

IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, DoubleClickRenamesATab) {
  content::WebContents* contents = sidebar_contents();
  OpenThreeTabs(browser(), contents);
  SpaceModel& model = WindowFeatures::From(browser())->space_model();
  SidebarNode* two = model.today_root()->children()[1].get();
  ASSERT_EQ(two->title(), u"Two");

  EXPECT_EQ("Second", content::EvalJs(contents,
                                      content::JsReplace(kRenameTab, "Two",
                                                         "Second", "Second")));
  EXPECT_EQ(two->custom_title(), u"Second");

  // An empty name goes back to the page's title.
  EXPECT_EQ("Two", content::EvalJs(contents, content::JsReplace(
                                                 kRenameTab, "Second", "",
                                                 "Two")));
  EXPECT_TRUE(two->custom_title().empty());
}

// Presses |key| on the focused row, and returns the title of the row focused
// after it.
constexpr char kPressKey[] = R"(
  (async (key) => {
    const root = document.querySelector('compass-sidebar-app').shadowRoot;
    root.activeElement.dispatchEvent(new KeyboardEvent('keydown', {
      key, bubbles: true, cancelable: true, composed: true,
    }));
    await new Promise(r => setTimeout(r, 0));
    return root.activeElement?.title ?? '';
  })($1))";

IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, KeyboardNavigation) {
  content::WebContents* contents = sidebar_contents();
  ASSERT_NO_FATAL_FAILURE(OpenThreeTabs(browser(), contents));
  TabStripModel* tabs = browser()->tab_strip_model();
  // Focus events need a focused page.
  contents->Focus();

  // Focusing the list lands on the active entry.
  EXPECT_EQ("Three", content::EvalJs(contents, R"(
    const root = document.querySelector('compass-sidebar-app').shadowRoot;
    root.querySelector('#sections').focus();
    root.activeElement.title;)"));
  EXPECT_EQ("Two", content::EvalJs(contents,
                                   content::JsReplace(kPressKey, "ArrowUp")));
  EXPECT_EQ("One", content::EvalJs(contents,
                                   content::JsReplace(kPressKey, "Home")));
  EXPECT_EQ("Two", content::EvalJs(contents,
                                   content::JsReplace(kPressKey, "ArrowDown")));

  ASSERT_TRUE(
      content::ExecJs(contents, content::JsReplace(kPressKey, "Enter")));
  EXPECT_TRUE(base::test::RunUntil([&] {
    return tabs->GetActiveWebContents()->GetTitle() == u"Two";
  }));

  // Closing moves the focus to the next row.
  EXPECT_EQ("Three", content::EvalJs(contents,
                                     content::JsReplace(kPressKey, "Delete")));
  EXPECT_TRUE(base::test::RunUntil([&] { return tabs->count() == 2; }));
}

IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, FavoritesKeyboardNavigation) {
  content::WebContents* contents = sidebar_contents();
  ASSERT_NO_FATAL_FAILURE(OpenThreeTabs(browser(), contents));
  WindowFeatures* features = WindowFeatures::From(browser());
  SpaceModel& space = features->space_model();
  SpaceModel& favorites = features->service().space_list().favorites();
  for (const char16_t* title : {u"One", u"Two"}) {
    SidebarNode* node = nullptr;
    for (const auto& child : space.today_root()->children()) {
      if (child->title() == title) {
        node = child.get();
      }
    }
    ASSERT_TRUE(node);
    MoveEntry(browser()->GetProfile(), node, favorites, favorites.pinned_root(),
              favorites.pinned_root()->children().size());
  }
  ASSERT_TRUE(base::test::RunUntil([&] {
    return content::EvalJs(contents, R"(
        document.querySelector('compass-sidebar-app').shadowRoot
            .querySelectorAll('.tile').length)")
               .ExtractInt() == 2;
  }));
  contents->Focus();

  // The list lands on the active entry; Up goes into the grid.
  EXPECT_EQ("Three", content::EvalJs(contents, R"(
    const root = document.querySelector('compass-sidebar-app').shadowRoot;
    root.querySelector('#sections').focus();
    root.activeElement.title;)"));
  EXPECT_EQ("Two", content::EvalJs(contents,
                                   content::JsReplace(kPressKey, "ArrowUp")));
  EXPECT_EQ("One", content::EvalJs(
                       contents, content::JsReplace(kPressKey, "ArrowLeft")));
  EXPECT_EQ("Two", content::EvalJs(
                       contents, content::JsReplace(kPressKey, "ArrowRight")));
  // Two tiles fit in one row: Down leaves the grid.
  EXPECT_EQ("Three", content::EvalJs(
                         contents, content::JsReplace(kPressKey, "ArrowDown")));
  EXPECT_EQ("One", content::EvalJs(contents,
                                   content::JsReplace(kPressKey, "Home")));

  ASSERT_TRUE(
      content::ExecJs(contents, content::JsReplace(kPressKey, "Enter")));
  TabStripModel* tabs = browser()->tab_strip_model();
  EXPECT_TRUE(base::test::RunUntil([&] {
    return tabs->GetActiveWebContents()->GetTitle() == u"One";
  }));
}

// Rests the pointer on the |index|th tab row, or on nothing (-1: it leaves
// the list).
constexpr char kHover[] = R"(
  ((index) => {
    const root = document.querySelector('compass-sidebar-app').shadowRoot;
    const sections = root.querySelector('#sections');
    if (index < 0) {
      sections.dispatchEvent(new PointerEvent('pointerleave', {
        pointerType: 'mouse',
      }));
      return;
    }
    root.querySelectorAll('.tab')[index].dispatchEvent(
        new PointerEvent('pointerover', {
          pointerType: 'mouse', bubbles: true, composed: true,
        }));
  })($1))";

IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, HoverCards) {
  content::WebContents* contents = sidebar_contents();
  ASSERT_NO_FATAL_FAILURE(OpenThreeTabs(browser(), contents));
  SidebarHoverCard* card = SidebarHoverCard::FromWebContents(contents);
  ASSERT_TRUE(card);

  ASSERT_TRUE(content::ExecJs(contents, content::JsReplace(kHover, 0)));
  ASSERT_TRUE(base::test::RunUntil([&] { return card->IsShowing(); }));
  views::Widget* widget = card->bubble_for_testing()->GetWidget();
  // A new card shows its tab, not an empty frame.
  EXPECT_EQ(card->bubble_for_testing()->GetTitleViewForTesting()->GetText(),
            u"One");
  // One isn't the active tab: the card has room for its preview.
  EXPECT_TRUE(card->bubble_for_testing()->GetThumbnailViewForTesting());
  EXPECT_TRUE(base::test::RunUntil([&] { return widget->IsVisible(); }));
  // To the sidebar's right; its shadow may overlap the edge.
  EXPECT_GT(widget->GetWindowBoundsInScreen().CenterPoint().x(),
            sidebar()->GetBoundsInScreen().right());
  const int first_y = widget->GetWindowBoundsInScreen().y();

  // Moving down the list moves the card.
  ASSERT_TRUE(content::ExecJs(contents, content::JsReplace(kHover, 1)));
  EXPECT_TRUE(base::test::RunUntil(
      [&] { return widget->GetWindowBoundsInScreen().y() > first_y; }));
  EXPECT_EQ(card->bubble_for_testing()->GetWidget(), widget);
  EXPECT_EQ(card->bubble_for_testing()->GetTitleViewForTesting()->GetText(),
            u"Two");

  ASSERT_TRUE(content::ExecJs(contents, content::JsReplace(kHover, -1)));
  EXPECT_TRUE(base::test::RunUntil([&] { return !card->IsShowing(); }));
}

// The plugin preview in |view|'s tree, or null.
TabPreviewView* FindTabPreview(views::View* view) {
  if (auto* preview = views::AsViewClass<TabPreviewView>(view)) {
    return preview;
  }
  for (views::View* child : view->children()) {
    if (TabPreviewView* found = FindTabPreview(child)) {
      return found;
    }
  }
  return nullptr;
}

// The texts of |view|'s labels, in order.
std::vector<std::u16string> LabelTexts(views::View* view) {
  std::vector<std::u16string> texts;
  if (auto* label = views::AsViewClass<views::Label>(view)) {
    texts.push_back(std::u16string(label->GetText()));
  }
  for (views::View* child : view->children()) {
    std::vector<std::u16string> more = LabelTexts(child);
    texts.insert(texts.end(), more.begin(), more.end());
  }
  return texts;
}

// A browser page's card shows it as compass://, as the pill does
// (docs/design/branding.md, "compass://").
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, HoverCardCompassScheme) {
  content::WebContents* contents = sidebar_contents();
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(),
                                           GURL("chrome://version/")));
  ASSERT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
      browser(), GURL("data:text/html,<title>Two</title>"),
      WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));
  SidebarHoverCard* card = SidebarHoverCard::FromWebContents(contents);
  ASSERT_TRUE(card);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return content::ExecJs(contents, content::JsReplace(kHover, 0)) &&
           card->IsShowing();
  }));
  EXPECT_TRUE(base::test::RunUntil([&] {
    std::vector<std::u16string> texts = LabelTexts(card->bubble_for_testing());
    return std::ranges::find(texts, u"compass://version") != texts.end();
  }));
  for (const std::u16string& text : LabelTexts(card->bubble_for_testing())) {
    EXPECT_EQ(text.find(u"chrome://"), std::u16string::npos) << text;
  }
}

// Pages on real-looking hosts (preview.example.com), from the test server:
// previews match registrable domains, not IP addresses.
class CompassSidebarPreviewBrowserTest : public CompassSidebarBrowserTest {
 protected:
  void SetUpOnMainThread() override {
    CompassSidebarBrowserTest::SetUpOnMainThread();
    host_resolver()->AddRule("*", "127.0.0.1");
  }
};

// A plugin's tab preview takes the screenshot's place in the card of a tab
// whose page it matches (docs/design/live-folders.md, "Tab previews").
IN_PROC_BROWSER_TEST_F(CompassSidebarPreviewBrowserTest,
                       HoverCardPluginPreview) {
  embedded_test_server()->RegisterRequestHandler(base::BindRepeating(
      [](const net::test_server::HttpRequest& request)
          -> std::unique_ptr<net::test_server::HttpResponse> {
        if (request.relative_url != "/inbox") {
          return nullptr;
        }
        auto response = std::make_unique<net::test_server::BasicHttpResponse>();
        response->set_content_type("text/html");
        response->set_content(
            "<title>Inbox</title><ul><li data-id=1>Alpha</li>"
            "<li data-id=2>Beta</li></ul>");
        return response;
      }));
  ASSERT_TRUE(embedded_test_server()->Start());

  LiveFolderService* service = LiveFolderService::Get(browser()->GetProfile());
  ASSERT_TRUE(service);
  auto package = MakeLivePluginPackage(
      GURL("https://plugins.test/hover-preview/manifest.json"),
      R"({"id": "test.hover-preview", "name": "Hover preview",
          "version": "1", "api": 1, "folder": false,
          "preview": {"matches": ["http://preview.example.com/*"],
                      "select": {"rows": {"selector": "li",
                                          "attrs": ["data-id"],
                                          "text": true}}}})",
      R"(async function previewTab(page) {
           return {title: 'Rows', items: page.groups.rows.map(
               (r) => ({id: r.attrs['data-id'], title: r.text}))};
         })",
      std::string());
  ASSERT_TRUE(package.has_value()) << package.error();
  {
    base::ScopedAllowBlockingForTesting allow_blocking;
    ASSERT_TRUE(WriteLivePluginPackage(service->plugins_dir(), *package));
  }
  LivePluginRegistry::Get().AddInstalled(*package);
  // Installed plugins wait for the user.
  const GURL inbox =
      embedded_test_server()->GetURL("preview.example.com", "/inbox");
  EXPECT_FALSE(service->previews().FindPlugin(inbox));
  service->previews().SetEnabled("test.hover-preview", true);
  ASSERT_TRUE(service->previews().FindPlugin(inbox));

  content::WebContents* contents = sidebar_contents();
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), inbox));
  ASSERT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
      browser(), GURL("data:text/html,<title>Two</title>"),
      WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));
  ASSERT_EQ(true, content::EvalJs(contents,
                                  content::JsReplace(kWaitForTitles,
                                                     base::ListValue()
                                                         .Append("Inbox")
                                                         .Append("Two"))));
  SidebarHoverCard* card = SidebarHoverCard::FromWebContents(contents);
  ASSERT_TRUE(card);

  // The background tab: the plugin's rows, not the screenshot.
  ASSERT_TRUE(content::ExecJs(contents, content::JsReplace(kHover, 0)));
  ASSERT_TRUE(base::test::RunUntil([&] {
    if (!card->IsShowing()) {
      return false;
    }
    TabPreviewView* preview = FindTabPreview(card->bubble_for_testing());
    return preview && !preview->is_loading();
  }));
  TabPreviewView* preview = FindTabPreview(card->bubble_for_testing());
  EXPECT_EQ(LabelTexts(preview),
            (std::vector<std::u16string>{u"Rows", u"Alpha", u"Beta"}));
  if (views::View* thumbnail =
          card->bubble_for_testing()->GetThumbnailViewForTesting()) {
    EXPECT_FALSE(thumbnail->GetVisible());
  }

  // The active tab is on screen: no preview.
  ASSERT_TRUE(content::ExecJs(contents, content::JsReplace(kHover, 1)));
  EXPECT_TRUE(base::test::RunUntil([&] {
    return card->IsShowing() &&
           card->bubble_for_testing()->GetTitleViewForTesting()->GetText() ==
               u"Two" &&
           !FindTabPreview(card->bubble_for_testing());
  }));

  // Turned off, the background tab has its screenshot again.
  service->previews().SetEnabled("test.hover-preview", false);
  ASSERT_TRUE(content::ExecJs(contents, content::JsReplace(kHover, 0)));
  EXPECT_TRUE(base::test::RunUntil([&] {
    return card->bubble_for_testing()->GetTitleViewForTesting()->GetText() ==
               u"Inbox" &&
           !FindTabPreview(card->bubble_for_testing());
  }));
}

// The rows of a plugin's preview take clicks: the tab, at the row's link if
// it has one, or the link in a new tab with Cmd (Ctrl).
IN_PROC_BROWSER_TEST_F(CompassSidebarPreviewBrowserTest,
                       HoverCardPluginPreviewClicks) {
  embedded_test_server()->RegisterRequestHandler(base::BindRepeating(
      [](const net::test_server::HttpRequest& request)
          -> std::unique_ptr<net::test_server::HttpResponse> {
        if (request.GetURL().path() != "/inbox") {
          return nullptr;
        }
        auto response = std::make_unique<net::test_server::BasicHttpResponse>();
        response->set_content_type("text/html");
        response->set_content(
            "<title>Inbox</title><ul><li data-id=1>Alpha</li>"
            "<li data-id=2>Beta</li></ul>");
        return response;
      }));
  ASSERT_TRUE(embedded_test_server()->Start());
  LiveFolderService* service = LiveFolderService::Get(browser()->GetProfile());
  ASSERT_TRUE(service);
  // Alpha links to #alpha on the page; Beta has no link.
  auto package = MakeLivePluginPackage(
      GURL("https://plugins.test/click-preview/manifest.json"),
      R"({"id": "test.click-preview", "name": "Click preview",
          "version": "1", "api": 1, "folder": false,
          "preview": {"matches": ["http://preview.example.com/*"],
                      "select": {"rows": {"selector": "li",
                                          "attrs": ["data-id"],
                                          "text": true}}}})",
      R"(async function previewTab(page) {
           const base = page.url.split('#')[0];
           return {items: page.groups.rows.map((r) => ({
               id: r.attrs['data-id'], title: r.text,
               url: r.attrs['data-id'] === '1' ? base + '#alpha' : undefined,
           }))};
         })",
      std::string());
  ASSERT_TRUE(package.has_value()) << package.error();
  {
    base::ScopedAllowBlockingForTesting allow_blocking;
    ASSERT_TRUE(WriteLivePluginPackage(service->plugins_dir(), *package));
  }
  LivePluginRegistry::Get().AddInstalled(*package);
  service->previews().SetEnabled("test.click-preview", true);

  const GURL inbox =
      embedded_test_server()->GetURL("preview.example.com", "/inbox");
  content::WebContents* contents = sidebar_contents();
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), inbox));
  ASSERT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
      browser(), GURL("data:text/html,<title>Two</title>"),
      WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));
  ASSERT_EQ(true, content::EvalJs(contents,
                                  content::JsReplace(kWaitForTitles,
                                                     base::ListValue()
                                                         .Append("Inbox")
                                                         .Append("Two"))));
  SidebarHoverCard* card = SidebarHoverCard::FromWebContents(contents);
  ASSERT_TRUE(card);
  TabStripModel* strip = browser()->tab_strip_model();
  content::WebContents* inbox_tab = strip->GetWebContentsAt(0);

  // Hovers the Inbox tab and returns its card's rows, Alpha's and Beta's.
  // The pointer leaves the rows first, as it did on its way to the card for
  // the last click.
  auto hover_rows = [&]() -> std::vector<views::Button*> {
    std::vector<views::Button*> rows;
    if (!content::ExecJs(contents, content::JsReplace(kHover, -1)) ||
        !content::ExecJs(contents, content::JsReplace(kHover, 0))) {
      return rows;
    }
    if (!base::test::RunUntil([&] {
          TabPreviewView* preview =
              card->IsShowing() ? FindTabPreview(card->bubble_for_testing())
                                : nullptr;
          return preview && preview->has_clickable_rows();
        })) {
      return rows;
    }
    for (views::View* child :
         FindTabPreview(card->bubble_for_testing())->children()) {
      if (auto* button = views::AsViewClass<views::Button>(child)) {
        rows.push_back(button);
      }
    }
    return rows;
  };
  auto click = [](views::Button* row, int flags) {
    views::test::ButtonTestApi(row).NotifyClick(ui::MouseEvent(
        ui::EventType::kMousePressed, gfx::Point(), gfx::Point(),
        ui::EventTimeForNow(), ui::EF_LEFT_MOUSE_BUTTON | flags,
        ui::EF_LEFT_MOUSE_BUTTON));
  };

  // A row without a link shows the tab, and the card goes.
  std::vector<views::Button*> rows = hover_rows();
  ASSERT_EQ(rows.size(), 2u);
  click(rows[1], 0);
  EXPECT_EQ(strip->active_index(), 0);
  EXPECT_FALSE(card->IsShowing());
  EXPECT_EQ(inbox_tab->GetVisibleURL(), inbox);

  // With Cmd (Ctrl), a row's link opens in a new background tab.
  strip->ActivateTabAt(1);
  rows = hover_rows();
  ASSERT_EQ(rows.size(), 2u);
  const GURL alpha = inbox.Resolve("#alpha");
#if BUILDFLAG(IS_MAC)
  click(rows[0], ui::EF_COMMAND_DOWN);
#else
  click(rows[0], ui::EF_CONTROL_DOWN);
#endif
  ASSERT_EQ(strip->count(), 3);
  EXPECT_EQ(strip->active_index(), 1);
  EXPECT_EQ(inbox_tab->GetVisibleURL(), inbox);
  content::WebContents* opened = nullptr;
  for (int i = 0; i < strip->count(); ++i) {
    content::WebContents* tab = strip->GetWebContentsAt(i);
    if (tab != inbox_tab && tab->GetVisibleURL() == alpha) {
      opened = tab;
    }
  }
  ASSERT_TRUE(opened);

  // A plain click shows the tab at the row's link.
  strip->CloseWebContentsAt(strip->GetIndexOfWebContents(opened),
                            CLOSE_NONE);
  ASSERT_EQ(true, content::EvalJs(contents,
                                  content::JsReplace(kWaitForTitles,
                                                     base::ListValue()
                                                         .Append("Inbox")
                                                         .Append("Two"))));
  ASSERT_EQ(strip->GetWebContentsAt(0), inbox_tab);
  strip->ActivateTabAt(1);
  rows = hover_rows();
  ASSERT_EQ(rows.size(), 2u);
  click(rows[0], 0);
  EXPECT_EQ(strip->GetActiveWebContents(), inbox_tab);
  EXPECT_TRUE(base::test::RunUntil(
      [&] { return inbox_tab->GetLastCommittedURL() == alpha; }));
}

// A badge plugin's count shows on its tab's row, kept current without a
// hover, and goes with the plugin (docs/design/live-folders.md, "Badges").
IN_PROC_BROWSER_TEST_F(CompassSidebarPreviewBrowserTest, PluginBadges) {
  embedded_test_server()->RegisterRequestHandler(base::BindRepeating(
      [](const net::test_server::HttpRequest& request)
          -> std::unique_ptr<net::test_server::HttpResponse> {
        if (request.relative_url != "/inbox") {
          return nullptr;
        }
        auto response = std::make_unique<net::test_server::BasicHttpResponse>();
        response->set_content_type("text/html");
        response->set_content(
            "<title>Inbox</title><ul><li class=unread>A</li>"
            "<li class=unread>B</li><li>C</li></ul>");
        return response;
      }));
  ASSERT_TRUE(embedded_test_server()->Start());
  LiveFolderService* service = LiveFolderService::Get(browser()->GetProfile());
  ASSERT_TRUE(service);
  auto package = MakeLivePluginPackage(
      GURL("https://plugins.test/badge/manifest.json"),
      R"({"id": "test.badge", "name": "Badge", "version": "1", "api": 1,
          "folder": false,
          "preview": {"matches": ["http://badge.example.com/*"],
                      "badge": true,
                      "select": {"unread": {"selector": "li.unread"}}}})",
      R"(async function previewTab(page) {
           return {items: [], count: page.groups.unread.length};
         })",
      std::string());
  ASSERT_TRUE(package.has_value()) << package.error();
  {
    base::ScopedAllowBlockingForTesting allow_blocking;
    ASSERT_TRUE(WriteLivePluginPackage(service->plugins_dir(), *package));
  }
  LivePluginRegistry::Get().AddInstalled(*package);
  service->previews().SetEnabled("test.badge", true);

  content::WebContents* contents = sidebar_contents();
  const GURL inbox =
      embedded_test_server()->GetURL("badge.example.com", "/inbox");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), inbox));
  ASSERT_EQ(true, content::EvalJs(contents,
                                  content::JsReplace(kWaitForTitles,
                                                     base::ListValue()
                                                         .Append("Inbox"))));
  constexpr char kBadge[] = R"(
    (async () => {
      const r = () => document.querySelector('compass-sidebar-app').shadowRoot;
      for (let i = 0; i < 200; i++) {
        const badge = r().querySelector('.tab .tab-badge');
        if ((badge?.textContent ?? '') === $1) return true;
        await new Promise(resolve => setTimeout(resolve, 50));
      }
      return r().querySelector('.tab .tab-badge')?.textContent ?? 'none';
    })())";

  // Counted in the background, even for the active tab.
  service->previews().RefreshCounts();
  EXPECT_EQ(true, content::EvalJs(contents, content::JsReplace(kBadge, "2")));
  EXPECT_EQ(service->previews().GetCount(inbox).count, 2);

  // The plugin off: the badge goes.
  service->previews().SetEnabled("test.badge", false);
  EXPECT_TRUE(base::test::RunUntil([&] {
    return service->previews().GetCount(inbox).empty();
  }));
  EXPECT_EQ(true, content::EvalJs(contents, R"(
    (async () => {
      const r = () => document.querySelector('compass-sidebar-app').shadowRoot;
      for (let i = 0; i < 200 && r().querySelector('.tab .tab-badge'); i++) {
        await new Promise(resolve => setTimeout(resolve, 50));
      }
      return !r().querySelector('.tab .tab-badge');
    })())"));
}

IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, ArchivePanel) {
  content::WebContents* contents = sidebar_contents();
  ASSERT_NO_FATAL_FAILURE(OpenThreeTabs(browser(), contents));
  WindowFeatures* features = WindowFeatures::From(browser());
  SpaceModel& model = features->space_model();
  // One was last seen two days ago; Three is on screen.
  model.SetLastActive(model.today_root()->children()[0].get(),
                      base::Time::Now() - base::Days(2));

  features->service().ArchiveIdleEntries();

  TabStripModel* tabs = browser()->tab_strip_model();
  ASSERT_TRUE(base::test::RunUntil([&] { return tabs->count() == 2; }));
  ASSERT_EQ(model.archive().size(), 1u);
  EXPECT_EQ(true, content::EvalJs(contents, content::JsReplace(
                                                kWaitForTitles,
                                                base::ListValue()
                                                    .Append("Two")
                                                    .Append("Three"))));

  // The archive button opens the bubble, which lists it; clicking it
  // brings it back and closes the bubble.
  ASSERT_TRUE(content::ExecJs(contents, R"(
      document.querySelector('compass-sidebar-app').shadowRoot
          .querySelector('#archiveButton').click();)"));
  ASSERT_TRUE(base::test::RunUntil([] {
    content::WebContents* bubble = GetArchiveContentsForTesting();
    return bubble && content::WaitForLoadStop(bubble);
  }));
  EXPECT_EQ("One", content::EvalJs(GetArchiveContentsForTesting(), R"(
    (async () => {
      const root = () =>
          document.querySelector('compass-archive-app').shadowRoot;
      let entry;
      while (!(entry = root().querySelector('.archived'))) {
        await new Promise(r => setTimeout(r, 20));
      }
      const title = entry.title;
      entry.click();
      return title;
    })())"));
  EXPECT_TRUE(base::test::RunUntil([&] {
    return tabs->count() == 3 &&
           tabs->GetActiveWebContents()->GetTitle() == u"One";
  }));
  EXPECT_TRUE(model.archive().empty());
  EXPECT_TRUE(
      base::test::RunUntil([] { return !GetArchiveContentsForTesting(); }));
}

// Window sync across real windows (docs/design/sidebar.md, "Window sync").
using CompassWindowSyncBrowserTest = CompassSidebarBrowserTest;

IN_PROC_BROWSER_TEST_F(CompassWindowSyncBrowserTest,
                       ClosingAWindowKeepsItsTabs) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), GURL("data:text/html,<title>One</title>")));
  BrowserWindowInterface* second = CreateBrowser(browser()->GetProfile());
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      second, GURL("data:text/html,<title>Two</title>")));
  content::WebContents* two =
      second->GetTabStripModel()->GetActiveWebContents();

  CloseBrowserSynchronously(second);

  // The same page, moved, not reloaded.
  TabStripModel* model = browser()->tab_strip_model();
  ASSERT_EQ(model->count(), 2);
  EXPECT_NE(model->GetIndexOfWebContents(two), TabStripModel::kNoTab);
  EXPECT_EQ(model->GetActiveWebContents()->GetTitle(), u"One");
}

// So does a fullscreen one, whose fullscreen ends while its tabs move: the
// window's own, then a page's.
IN_PROC_BROWSER_TEST_F(CompassWindowSyncBrowserTest,
                       ClosingAFullscreenWindowKeepsItsTabs) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), GURL("data:text/html,<title>One</title>")));
  TabStripModel* model = browser()->tab_strip_model();
  int count = 1;
  for (const bool by_page : {false, true}) {
    SCOPED_TRACE(by_page);
    BrowserWindowInterface* second = CreateBrowser(browser()->GetProfile());
    ASSERT_TRUE(ui_test_utils::NavigateToURL(
        second, GURL("data:text/html,<title>Two</title>")));
    content::WebContents* two =
        second->GetTabStripModel()->GetActiveWebContents();
    if (by_page) {
      ASSERT_TRUE(content::ExecJs(
          two, "document.documentElement.requestFullscreen()"));
      ASSERT_TRUE(base::test::RunUntil(
          [&] { return second->GetWindow()->IsFullscreen(); }));
    } else {
      ui_test_utils::ToggleFullscreenModeAndWait(second);
      ASSERT_TRUE(second->GetWindow()->IsFullscreen());
    }

    CloseBrowserSynchronously(second);

    // The same page, moved; neither it nor the window left is fullscreen.
    ASSERT_EQ(model->count(), ++count);
    const int index = model->GetIndexOfWebContents(two);
    ASSERT_NE(index, TabStripModel::kNoTab);
    EXPECT_FALSE(browser()->GetWindow()->IsFullscreen());
    model->ActivateTabAt(index);
    EXPECT_TRUE(base::test::RunUntil([&] {
      return content::EvalJs(two, "document.fullscreenElement === null")
          .ExtractBool();
    }));
    EXPECT_FALSE(browser()->GetWindow()->IsFullscreen());
  }
}

IN_PROC_BROWSER_TEST_F(CompassWindowSyncBrowserTest,
                       PlaceholderBringsTheTabBack) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), GURL("data:text/html,<title>One</title>")));
  BrowserWindowInterface* second = CreateBrowser(browser()->GetProfile());
  SpaceModel& model = WindowFeatures::From(browser())->space_model();
  SidebarNode* one = nullptr;
  ASSERT_TRUE(base::test::RunUntil([&] {
    for (const auto& node : model.today_root()->children()) {
      if (node->title() == u"One") {
        one = node.get();
      }
    }
    return one != nullptr;
  }));

  // Open One from the second window: it moves there, and the first window,
  // which has no other tab, shows a placeholder instead of closing.
  WindowFeatures::From(second)->tab_strip_bridge().OpenNode(one);
  ASSERT_EQ(browser()->tab_strip_model()->count(), 1);
  content::WebContents* placeholder =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(content::WaitForLoadStop(placeholder));
  EXPECT_EQ(true, content::EvalJs(placeholder, R"(
    (async () => {
      while (document.querySelector('#title').textContent !== 'One') {
        await new Promise(r => setTimeout(r, 20));
      }
      return true;
    })())"));

  // It shows the tab as it was when it left.
  EXPECT_EQ(true, content::EvalJs(placeholder, R"(
    (async () => {
      const img = document.querySelector('#snapshot');
      while (!img.src) {
        await new Promise(r => setTimeout(r, 20));
      }
      await img.decode();
      return img.src.startsWith('data:image/jpeg') && img.naturalWidth > 0;
    })())"));

  ASSERT_TRUE(content::ExecJs(placeholder,
                              "document.querySelector('#bringHere').click()"));

  EXPECT_TRUE(base::test::RunUntil([&] {
    TabStripModel* first = browser()->tab_strip_model();
    return first->count() == 1 &&
           first->GetActiveWebContents()->GetTitle() == u"One";
  }));
  // Now the second window keeps showing One, as a placeholder.
  EXPECT_EQ(second->GetTabStripModel()->count(), 2);
}

// With the toolbar shown ("Show the toolbar"), the load bar runs along the
// toolbar's bottom edge, the page's full width, right above it.
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, LoadBarAlongToolbar) {
  net::test_server::ControllableHttpResponse response(embedded_test_server(),
                                                      "/slow");
  ASSERT_TRUE(embedded_test_server()->Start());
  browser()->GetProfile()->GetPrefs()->SetBoolean(prefs::kShowToolbar, true);
  LoadBar* bar = FindDescendant<LoadBar>(browser_view());
  ASSERT_TRUE(bar);
  content::WebContents* contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(content::WaitForLoadStop(contents));
  ASSERT_TRUE(base::test::RunUntil([&] { return !bar->IsShownForTesting(); }));

  contents->GetController().LoadURL(embedded_test_server()->GetURL("/slow"),
                                    content::Referrer(),
                                    ui::PAGE_TRANSITION_TYPED, std::string());
  response.WaitForRequest();
  ASSERT_TRUE(base::test::RunUntil([&] { return bar->IsShownForTesting(); }));

  views::View* card =
      BrowserView::GetBrowserViewForBrowser(browser())->multi_contents_view();
  const gfx::Rect card_bounds = views::View::ConvertRectToTarget(
      card, browser_view(), card->GetLocalBounds());
  EXPECT_EQ(bar->bounds().x(), card_bounds.x());
  EXPECT_EQ(bar->bounds().width(), card_bounds.width());
  EXPECT_EQ(bar->bounds().bottom(), card_bounds.y());

  response.Send("HTTP/1.1 200 OK\r\nContent-Type: text/html\r\n\r\n");
  response.Done();
  ASSERT_TRUE(content::WaitForLoadStop(contents));
}

// The load bar stays over the page with the sidebar on the right too, with the
// toolbar and without (#85).
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, LoadBarSidebarOnRight) {
  net::test_server::ControllableHttpResponse response(embedded_test_server(),
                                                      "/slow");
  ASSERT_TRUE(embedded_test_server()->Start());
  PrefService* prefs = browser()->GetProfile()->GetPrefs();
  prefs->SetBoolean(prefs::kSidebarOnRight, true);
  prefs->SetBoolean(prefs::kShowToolbar, true);
  LoadBar* bar = FindDescendant<LoadBar>(browser_view());
  ASSERT_TRUE(bar);
  content::WebContents* contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(content::WaitForLoadStop(contents));
  ASSERT_TRUE(base::test::RunUntil([&] { return !bar->IsShownForTesting(); }));

  contents->GetController().LoadURL(embedded_test_server()->GetURL("/slow"),
                                    content::Referrer(),
                                    ui::PAGE_TRANSITION_TYPED, std::string());
  response.WaitForRequest();
  ASSERT_TRUE(base::test::RunUntil([&] { return bar->IsShownForTesting(); }));

  // On the screen: where a view is drawn, whichever way its parent lays out.
  views::View* card =
      BrowserView::GetBrowserViewForBrowser(browser())->multi_contents_view();
  gfx::Rect card_bounds = card->GetBoundsInScreen();
  gfx::Rect bar_bounds = bar->GetBoundsInScreen();
  EXPECT_EQ(bar_bounds.x(), card_bounds.x());
  EXPECT_EQ(bar_bounds.width(), card_bounds.width());
  EXPECT_EQ(bar_bounds.bottom(), card_bounds.y());

  prefs->SetBoolean(prefs::kShowToolbar, false);
  browser_view()->GetWidget()->LayoutRootViewIfNecessary();
  // It follows at its next tick.
  EXPECT_TRUE(base::test::RunUntil([&] {
    card_bounds = card->GetBoundsInScreen();
    bar_bounds = bar->GetBoundsInScreen();
    return bar_bounds.width() > 0 &&
           bar_bounds.width() < card_bounds.width() &&
           bar_bounds.CenterPoint().x() == card_bounds.CenterPoint().x();
  })) << bar_bounds.ToString()
      << " over " << card_bounds.ToString();

  response.Send("HTTP/1.1 200 OK\r\nContent-Type: text/html\r\n\r\n");
  response.Done();
  ASSERT_TRUE(content::WaitForLoadStop(contents));
}

// The load bar sits in the frame's gap above the page: sweeping while the
// server hasn't answered, then a line that fills, then gone.
IN_PROC_BROWSER_TEST_F(CompassSidebarBrowserTest, LoadBarSweepsWhileConnecting) {
  net::test_server::ControllableHttpResponse response(embedded_test_server(),
                                                      "/slow");
  ASSERT_TRUE(embedded_test_server()->Start());
  LoadBar* bar = FindDescendant<LoadBar>(browser_view());
  ASSERT_TRUE(bar);
  content::WebContents* contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  // The first page's load, done and faded.
  ASSERT_TRUE(content::WaitForLoadStop(contents));
  ASSERT_TRUE(base::test::RunUntil([&] { return !bar->IsShownForTesting(); }));

  contents->GetController().LoadURL(embedded_test_server()->GetURL("/slow"),
                                    content::Referrer(),
                                    ui::PAGE_TRANSITION_TYPED, std::string());
  response.WaitForRequest();
  ASSERT_TRUE(base::test::RunUntil([&] { return bar->IsSweepingForTesting(); }));
  EXPECT_TRUE(bar->GetVisible());

  // Over the card, in the gap above it.
  views::View* card =
      BrowserView::GetBrowserViewForBrowser(browser())->multi_contents_view();
  const gfx::Rect card_bounds = views::View::ConvertRectToTarget(
      card, browser_view(), card->GetLocalBounds());
  const gfx::Rect bar_bounds = bar->bounds();
  EXPECT_GT(bar_bounds.width(), 0);
  EXPECT_LE(bar_bounds.bottom(), card_bounds.y());
  EXPECT_GE(bar_bounds.x(), card_bounds.x());
  EXPECT_LE(bar_bounds.right(), card_bounds.right());

  // The server answers: no more sweep.
  response.Send(
      "HTTP/1.1 200 OK\r\nContent-Type: text/html\r\n\r\n<p>half");
  ASSERT_TRUE(base::test::RunUntil([&] {
    return bar->IsShownForTesting() && !bar->IsSweepingForTesting();
  }));

  response.Send("</p>");
  response.Done();
  ASSERT_TRUE(content::WaitForLoadStop(contents));
  ASSERT_TRUE(base::test::RunUntil([&] { return !bar->IsShownForTesting(); }));
  EXPECT_FALSE(bar->GetVisible());
}

// A space ID in the switcher's order that no profile has (its space was lost
// with a crash) is dropped once every listed profile's spaces are in.
class SpaceDirectoryStaleOrderBrowserTest : public InProcessBrowserTest {
 protected:
  static constexpr char kStaleId[] = "d530ee77-2ecf-4010-926b-5585d0d80fb6";

  bool SetUpUserDataDirectory() override {
    base::FilePath user_data_dir;
    return base::PathService::Get(chrome::DIR_USER_DATA, &user_data_dir) &&
           base::WriteFile(
               user_data_dir.AppendASCII("Compass Spaces.json"),
               base::StrCat({R"({"version": 1, "profiles": ["Default"], )",
                             R"("order": [")", kStaleId, R"("]})"}));
  }
};

IN_PROC_BROWSER_TEST_F(SpaceDirectoryStaleOrderBrowserTest,
                       DropsSpacesNoProfileHas) {
  SpaceDirectory* directory = SpaceDirectory::Get();
  ASSERT_TRUE(base::test::RunUntil([&] { return directory->IsLoaded(); }));
  EXPECT_FALSE(directory->GetSpaces().empty());
  directory->Flush();
  base::ScopedAllowBlockingForTesting allow_blocking;
  base::FilePath user_data_dir;
  ASSERT_TRUE(base::PathService::Get(chrome::DIR_USER_DATA, &user_data_dir));
  std::string json;
  ASSERT_TRUE(base::test::RunUntil([&] {
    return base::ReadFileToString(
               user_data_dir.AppendASCII("Compass Spaces.json"), &json) &&
           json.find("\"order\"") != std::string::npos &&
           json.find(kStaleId) == std::string::npos;
  })) << json;
}

}  // namespace
// The pages fade from one space to the next: just before the switch, a copy
// of the shown page goes over the window, and goes once it has faded.
IN_PROC_BROWSER_TEST_F(CompassSidebarMotionBrowserTest,
                       PagesFadeBetweenSpaces) {
  WindowFeatures* features = WindowFeatures::From(browser());
  SpaceModel* work = features->service().space_list().AddSpace(1, u"Work");
  ui::Layer* root = BrowserView::GetBrowserViewForBrowser(browser())
                        ->GetWidget()
                        ->GetLayer();
  auto copy = [&]() -> ui::Layer* {
    for (ui::Layer* layer : root->children()) {
      if (layer->name() == "SpaceFade") {
        return layer;
      }
    }
    return nullptr;
  };
  ui::Layer* pane = BrowserView::GetBrowserViewForBrowser(browser())
                       ->multi_contents_view()
                       ->contents_container_views()[0]
                       ->contents_view()
                       ->layer();
  ASSERT_FALSE(copy());

  // The page fades with a swipe's fingers, and back as it lets go.
  features->SetSpacePreview(work, 0.5);
  EXPECT_FLOAT_EQ(pane->GetTargetOpacity(), 0.5f);
  features->SetSpacePreview(nullptr, 0);
  EXPECT_FLOAT_EQ(pane->GetTargetOpacity(), 1.f);

  // Switching: the copy goes on top as faded as the swipe left the page,
  // and fades out while the new page fades in.
  features->SetSpacePreview(work, 0.5);
  features->SwitchToSpace(*work);
  ui::Layer* fade = copy();
  ASSERT_TRUE(fade);
  ASSERT_EQ(fade->children().size(), 1u);
  EXPECT_FLOAT_EQ(fade->children()[0]->GetTargetOpacity(), 0.5f);
  EXPECT_EQ(root->children().back(), fade);
  EXPECT_EQ(fade->GetTargetOpacity(), 0.f);
  EXPECT_FLOAT_EQ(pane->GetTargetOpacity(), 1.f);
  EXPECT_TRUE(base::test::RunUntil([&] { return !copy(); }));
  EXPECT_FLOAT_EQ(pane->opacity(), 1.f);
}

}  // namespace compass
