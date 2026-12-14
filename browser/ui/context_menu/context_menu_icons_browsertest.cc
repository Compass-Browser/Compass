// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include <memory>

#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/renderer_context_menu/render_view_context_menu_test_util.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "content/public/browser/context_menu_params.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "ui/menus/simple_menu_model.h"
#include "url/gurl.h"

namespace compass {
namespace {

// docs/design/context-menu-icons.md.
class ContextMenuIconsBrowserTest : public InProcessBrowserTest {
 protected:
  std::unique_ptr<TestRenderViewContextMenu> Menu(
      const content::ContextMenuParams& params) {
    content::WebContents* contents =
        browser()->tab_strip_model()->GetActiveWebContents();
    auto menu = std::make_unique<TestRenderViewContextMenu>(
        *contents->GetPrimaryMainFrame(), params);
    menu->Init();
    return menu;
  }

  static bool HasIcon(TestRenderViewContextMenu& menu, int command) {
    const auto found = menu.GetMenuModelAndItemIndex(command);
    return found && !found->first->GetIconAt(found->second).IsEmpty();
  }
};

IN_PROC_BROWSER_TEST_F(ContextMenuIconsBrowserTest, PageAndLinkItems) {
  const GURL page("data:text/html,<a href='https://example.com/'>Link</a>");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), page));

  content::ContextMenuParams params;
  params.page_url = page;
  params.frame_url = page;
  std::unique_ptr<TestRenderViewContextMenu> menu = Menu(params);
  ASSERT_TRUE(menu->IsItemPresent(IDC_RELOAD));
  EXPECT_TRUE(HasIcon(*menu, IDC_RELOAD));
  EXPECT_TRUE(HasIcon(*menu, IDC_BACK));
  EXPECT_TRUE(HasIcon(*menu, IDC_PRINT));

  params.link_url = GURL("https://example.com/");
  params.unfiltered_link_url = params.link_url;
  menu = Menu(params);
  ASSERT_TRUE(menu->IsItemPresent(IDC_CONTENT_CONTEXT_OPENLINKNEWTAB));
  EXPECT_TRUE(HasIcon(*menu, IDC_CONTENT_CONTEXT_OPENLINKNEWTAB));
  EXPECT_TRUE(HasIcon(*menu, IDC_CONTENT_CONTEXT_COPYLINKLOCATION));
  EXPECT_TRUE(HasIcon(*menu, IDC_CONTENT_CONTEXT_SAVELINKAS));

  // Separators stay as they are.
  const ui::SimpleMenuModel& model = menu->menu_model();
  for (size_t i = 0; i < model.GetItemCount(); ++i) {
    if (model.GetTypeAt(i) == ui::MenuModel::TYPE_SEPARATOR) {
      EXPECT_TRUE(model.GetIconAt(i).IsEmpty());
    }
  }
}

}  // namespace
}  // namespace compass
