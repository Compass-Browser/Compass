// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/views/node_look_bubble/node_look_bubble.h"

#include <string>
#include <string_view>

#include "base/strings/strcat.h"
#include "base/test/run_until.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "compass/browser/sidebar/sidebar_node.h"
#include "compass/browser/sidebar/space_model.h"
#include "compass/browser/window_sync/window_features.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/widget/widget.h"

namespace compass {
namespace {

class NodeLookBubbleBrowserTest : public InProcessBrowserTest {
 protected:
  SpaceModel& space() { return WindowFeatures::From(browser())->space_model(); }

  // Opens |node|'s bubble and waits until it shows.
  content::WebContents* Open(const SidebarNode& node) {
    const gfx::Rect window =
        BrowserView::GetBrowserViewForBrowser(browser())->GetBoundsInScreen();
    ShowNodeLookBubble(browser(), node.id(),
                       gfx::Rect(window.x(), window.y() + 100, 240, 32));
    if (!base::test::RunUntil([] {
          content::WebContents* contents = GetNodeLookContentsForTesting();
          views::Widget* widget =
              contents ? views::Widget::GetTopLevelWidgetForNativeView(
                             contents->GetNativeView())
                       : nullptr;
          return widget && widget->IsVisible();
        })) {
      return nullptr;
    }
    return GetNodeLookContentsForTesting();
  }

  // |expression| in the page, where |root| is its shadow root.
  static content::EvalJsResult Eval(content::WebContents* page,
                                    std::string_view expression) {
    return content::EvalJs(
        page, base::StrCat({"(root => ", expression,
                            ")(document.querySelector("
                            "'compass-node-look-app').shadowRoot)"}));
  }
};

// A folder's colors, the user's own too, and icons (docs/design/sidebar.md,
// "Icon and color"); Esc closes the bubble.
IN_PROC_BROWSER_TEST_F(NodeLookBubbleBrowserTest, Folder) {
  SidebarNode* folder = space().AddFolder(space().pinned_root(), 0, u"Work");
  content::WebContents* page = Open(*folder);
  ASSERT_TRUE(page);
  EXPECT_EQ("Work", Eval(page, "root.querySelector('#title').textContent"));
  // None, the palette's seven and any color.
  EXPECT_EQ(9, Eval(page, "root.querySelectorAll('.swatch').length"));
  EXPECT_EQ(true,
            Eval(page, "root.querySelector('#noColor').matches('[selected]')"));

  ASSERT_TRUE(
      Eval(page, "root.querySelector('[data-index=\"0\"]').click()").is_ok());
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return GetNodeColor(*folder) == SpaceColor::kBlue; }));
  ASSERT_TRUE(Eval(page,
                   "(input => { input.value = '#e11d74'; input.dispatchEvent("
                   "new Event('input', {bubbles: true})); })("
                   "root.querySelector('input[type=color]'))")
                  .is_ok());
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return folder->custom_color() == 0xE11D74u; }));

  ASSERT_TRUE(Eval(page, "root.querySelector('[data-symbol=\"work\"]').click()")
                  .is_ok());
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return folder->icon() == *SpaceIcon::Symbol("work"); }));
  ASSERT_TRUE(
      Eval(page, "root.querySelector('[data-symbol=\"\"]').click()").is_ok());
  ASSERT_TRUE(base::test::RunUntil([&] { return folder->icon().is_none(); }));

  ASSERT_TRUE(
      content::ExecJs(page,
                      "document.dispatchEvent(new KeyboardEvent('keydown', "
                      "{key: 'Escape'}));"));
  ASSERT_TRUE(
      base::test::RunUntil([] { return !GetNodeLookContentsForTesting(); }));
}

// A divider without a title is called one, and the bubble goes with it.
IN_PROC_BROWSER_TEST_F(NodeLookBubbleBrowserTest, ClosesWithItsDivider) {
  SidebarNode* divider = space().AddDivider(space().pinned_root(), 0, u"");
  content::WebContents* page = Open(*divider);
  ASSERT_TRUE(page);
  EXPECT_EQ("Divider", Eval(page, "root.querySelector('#title').textContent"));
  space().Remove(divider);
  ASSERT_TRUE(
      base::test::RunUntil([] { return !GetNodeLookContentsForTesting(); }));
}

}  // namespace
}  // namespace compass
