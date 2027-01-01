// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Upstream features Compass removes: bookmarks and the reading list (pinned
// tabs are the bookmarks), horizontal tabs, tab search and parts of the app
// menu (compass::IsRemovedCommand()).

#include "build/build_config.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_command_controller.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/recent_tabs_sub_menu_model.h"
#include "chrome/browser/ui/tabs/vertical_tab_strip_state_controller.h"
#include "chrome/browser/ui/toolbar/app_menu_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/location_bar/location_bar_view.h"
#include "chrome/browser/ui/views/permissions/chip/chip_controller.h"
#include "chrome/browser/ui/views/permissions/chip/permission_chip_interface.h"
#include "chrome/browser/ui/views/toolbar/toolbar_view.h"
#include "chrome/common/pref_names.h"
#include "chrome/common/webui_url_constants.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "components/bookmarks/common/bookmark_pref_names.h"
#include "components/feature_engagement/public/feature_constants.h"
#include "components/lens/lens_features.h"
#include "components/prefs/pref_service.h"
#include "components/strings/grit/components_strings.h"
#include "content/public/browser/webui_config_map.h"
#include "content/public/test/browser_test.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/native_theme/features/native_theme_features.h"
#include "url/gurl.h"
#include "compass/browser/ui/compass_command_ids.h"

namespace compass {
namespace {

using CompassRemovedFeaturesBrowserTest = InProcessBrowserTest;

IN_PROC_BROWSER_TEST_F(CompassRemovedFeaturesBrowserTest, NoBookmarks) {
  for (int command :
       {IDC_BOOKMARK_THIS_TAB, IDC_BOOKMARK_ALL_TABS, IDC_SHOW_BOOKMARK_BAR,
        IDC_SHOW_BOOKMARK_MANAGER, IDC_SHOW_BOOKMARK_SIDE_PANEL,
        IDC_BOOKMARKS_MENU}) {
    EXPECT_FALSE(chrome::SupportsCommand(browser(), command)) << command;
    EXPECT_FALSE(chrome::IsCommandEnabled(browser(), command)) << command;
    EXPECT_FALSE(chrome::ExecuteCommand(browser(), command)) << command;
  }
  EXPECT_FALSE(chrome::CanBookmarkCurrentTab(browser()));

  // The bar stays hidden even with Chrome's "always show" pref.
  browser()->GetProfile()->GetPrefs()->SetBoolean(
      bookmarks::prefs::kShowBookmarkBar, true);
  EXPECT_FALSE(
      BrowserView::GetBrowserViewForBrowser(browser())->IsBookmarkBarVisible());

  EXPECT_FALSE(content::WebUIConfigMap::GetInstance().GetConfig(
      browser()->GetProfile(), GURL(chrome::kChromeUIBookmarksURL)));
}

IN_PROC_BROWSER_TEST_F(CompassRemovedFeaturesBrowserTest, NoReadingList) {
  for (int command : {IDC_READING_LIST_MENU, IDC_READING_LIST_MENU_ADD_TAB,
                      IDC_READING_LIST_MENU_SHOW_UI}) {
    EXPECT_FALSE(chrome::SupportsCommand(browser(), command)) << command;
    EXPECT_FALSE(chrome::IsCommandEnabled(browser(), command)) << command;
    EXPECT_FALSE(chrome::ExecuteCommand(browser(), command)) << command;
  }
}

IN_PROC_BROWSER_TEST_F(CompassRemovedFeaturesBrowserTest,
                       TabsStayVertical) {
  tabs::VerticalTabStripStateController* controller =
      tabs::VerticalTabStripStateController::From(browser());
  ASSERT_TRUE(controller);
  EXPECT_TRUE(controller->ShouldDisplayVerticalTabs());

  EXPECT_FALSE(chrome::SupportsCommand(browser(), IDC_TOGGLE_VERTICAL_TABS));
  EXPECT_FALSE(chrome::ExecuteCommand(browser(), IDC_TOGGLE_VERTICAL_TABS));

  controller->SetVerticalTabsEnabled(false);
  EXPECT_TRUE(controller->ShouldDisplayVerticalTabs());

  // A direct pref write is undone.
  PrefService* prefs = browser()->GetProfile()->GetPrefs();
  prefs->SetBoolean(prefs::kVerticalTabsEnabled, false);
  EXPECT_TRUE(prefs->GetBoolean(prefs::kVerticalTabsEnabled));
  EXPECT_TRUE(controller->ShouldDisplayVerticalTabs());
}

// The app menu has no profile row, no tab groups menu, no Google Lens
// ("Search this tab with Image Search") and no "Search tabs", Name Window
// or Customize Chrome under More tools; History has no "Your devices".
IN_PROC_BROWSER_TEST_F(CompassRemovedFeaturesBrowserTest, AppMenuLeavesOut) {
  EXPECT_FALSE(chrome::SupportsCommand(browser(), IDC_TAB_SEARCH));
  EXPECT_FALSE(chrome::ExecuteCommand(browser(), IDC_TAB_SEARCH));

  AppMenuModel model(/*provider=*/nullptr, browser());
  model.Init();
  EXPECT_FALSE(
      model.GetIndexOfCommandId(AppMenuModel::kProfileMenuPlaceholder));
  EXPECT_FALSE(
      model.GetIndexOfCommandId(AppMenuModel::kSavedTabGroupsMenuPlaceholder));
  EXPECT_TRUE(model.GetIndexOfCommandId(AppMenuModel::kRecentTabsMenuPlaceholder));

  // Compass's own, after the other new windows.
  EXPECT_EQ(model.GetIndexOfCommandId(kNewBlankWindowCommand),
            model.GetIndexOfCommandId(IDC_NEW_INCOGNITO_WINDOW).value() + 1);

  EXPECT_FALSE(model.GetIndexOfCommandId(IDC_CONTENT_CONTEXT_LENS_OVERLAY));

  ToolsMenuModel tools(&model, browser());
  EXPECT_TRUE(tools.GetItemCount());
  for (int command : {IDC_TAB_SEARCH, IDC_TAB_SEARCH_TOGGLE_PIN,
                      IDC_NAME_WINDOW,
                      IDC_SHOW_CUSTOMIZE_CHROME_SIDE_PANEL}) {
    EXPECT_FALSE(tools.GetIndexOfCommandId(command)) << command;
    EXPECT_FALSE(chrome::SupportsCommand(browser(), command)) << command;
  }

  RecentTabsSubMenuModel history(/*accelerator_provider=*/nullptr, browser());
  const std::u16string devices = l10n_util::GetStringUTF16(IDS_YOUR_DEVICES);
  for (size_t i = 0; i < history.GetItemCount(); ++i) {
    EXPECT_NE(history.GetLabelAt(i), devices) << i;
  }
}

// Google Lens is off: the page's menu has no "Search with Google Lens"
// either (feature_overrides.cc).
// Upstream updates every tab's native view, which Compass doesn't make, when
// the permission chip in the address shows or hides. That crashed on blocking a
// prompt that had no chip: the chip then shows, to confirm.
IN_PROC_BROWSER_TEST_F(CompassRemovedFeaturesBrowserTest,
                       PermissionChipNeedsNoTabView) {
  PermissionChipInterface* chip =
      BrowserView::GetBrowserViewForBrowser(browser())
          ->toolbar()
          ->location_bar()
          ->GetChipController()
          ->chip();
  ASSERT_TRUE(chip);
  ASSERT_FALSE(chip->GetVisible());
  chip->SetVisible(true);
  EXPECT_TRUE(chip->GetVisible());
  chip->SetVisible(false);
  EXPECT_FALSE(chip->GetVisible());
}

IN_PROC_BROWSER_TEST_F(CompassRemovedFeaturesBrowserTest, NoGoogleLens) {
  EXPECT_FALSE(base::FeatureList::IsEnabled(lens::features::kLensOverlay));
  EXPECT_FALSE(base::FeatureList::IsEnabled(lens::features::kLensStandalone));
}

// Chrome's tips about its split view (feature_overrides.cc).
IN_PROC_BROWSER_TEST_F(CompassRemovedFeaturesBrowserTest, NoSplitViewTips) {
  EXPECT_FALSE(base::FeatureList::IsEnabled(
      feature_engagement::kIPHSideBySideTabSwitchFeature));
  EXPECT_FALSE(base::FeatureList::IsEnabled(
      feature_engagement::kIPHSideBySidePinnableFeature));
}

#if BUILDFLAG(IS_WIN) || BUILDFLAG(IS_LINUX)
// Not removed but replaced: pages get thin overlay scrollbars, not the
// classic ones (feature_overrides.cc, #12).
IN_PROC_BROWSER_TEST_F(CompassRemovedFeaturesBrowserTest,
                       OverlayScrollbarsNotClassicOnes) {
  EXPECT_TRUE(ui::IsFluentOverlayScrollbarEnabled());
}
#endif

}  // namespace
}  // namespace compass
