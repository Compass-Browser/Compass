// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Dark mode for sites (docs/design/dark-mode.md, #21): a darkened site's
// pages get Blink's auto dark mode, at once and after navigations, and
// other sites' don't.

#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "compass/browser/dark_mode/dark_mode.h"
#include "compass/browser/prefs/compass_prefs.h"
#include "components/prefs/pref_service.h"
#include "content/public/test/browser_test_utils.h"
#include "compass/browser/ui/views/dark_mode/dark_mode_page_info.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "net/dns/mock_host_resolver.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/blink/public/common/web_preferences/web_preferences.h"

namespace compass {
namespace {

class DarkModeBrowserTest : public InProcessBrowserTest {
 protected:
  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    host_resolver()->AddRule("*", "127.0.0.1");
    ASSERT_TRUE(embedded_test_server()->Start());
  }

  content::WebContents* contents() {
    return browser()->GetTabStripModel()->GetActiveWebContents();
  }

  bool Dark() {
    return contents()->GetOrCreateWebPreferences().force_dark_mode_enabled;
  }

  void Load(const char* host) {
    ASSERT_TRUE(ui_test_utils::NavigateToURL(
        browser(), embedded_test_server()->GetURL(host, "/title1.html")));
  }
};

IN_PROC_BROWSER_TEST_F(DarkModeBrowserTest, DarkensTheSite) {
  Load("a.test");
  EXPECT_FALSE(Dark());

  // At once, without a reload.
  SetDarkModeForSite(contents(), true);
  EXPECT_TRUE(dark_mode::IsEnabledFor(contents()));
  EXPECT_TRUE(Dark());

  // Only that site.
  Load("b.test");
  EXPECT_FALSE(Dark());
  Load("a.test");
  EXPECT_TRUE(Dark());

  SetDarkModeForSite(contents(), false);
  EXPECT_FALSE(Dark());
}

// Every site (docs/design/dark-mode.md, "All sites"): open pages change at
// once, they're asked for their own dark theme first, and a site turned off
// in site information is left out.
IN_PROC_BROWSER_TEST_F(DarkModeBrowserTest, AllSites) {
  Load("a.test");
  PrefService* prefs = browser()->GetProfile()->GetPrefs();
  ASSERT_FALSE(Dark());
  // The page's preferred color scheme, as the test machine's appearance has
  // it.
  const bool system_dark =
      content::EvalJs(contents(),
                      "matchMedia('(prefers-color-scheme: dark)').matches")
          .ExtractBool();

  prefs->SetInteger(prefs::kDarkModeAllSites,
                    static_cast<int>(dark_mode::AllSites::kAlways));
  EXPECT_TRUE(Dark());
  EXPECT_EQ(content::EvalJs(contents(),
                            "matchMedia('(prefers-color-scheme: dark)')"
                            ".matches"),
            true);
  Load("b.test");
  EXPECT_TRUE(Dark());

  // Off for b.test only.
  SetDarkModeForSite(contents(), false);
  EXPECT_FALSE(Dark());
  EXPECT_EQ(content::EvalJs(contents(),
                            "matchMedia('(prefers-color-scheme: dark)')"
                            ".matches"),
            system_dark);
  Load("a.test");
  EXPECT_TRUE(Dark());

  // While Compass is dark: as the appearance is.
  prefs->SetInteger(prefs::kDarkModeAllSites,
                    static_cast<int>(dark_mode::AllSites::kWhenDark));
  EXPECT_EQ(Dark(), system_dark);

  prefs->SetInteger(prefs::kDarkModeAllSites,
                    static_cast<int>(dark_mode::AllSites::kOff));
  EXPECT_FALSE(Dark());
}

}  // namespace
}  // namespace compass
