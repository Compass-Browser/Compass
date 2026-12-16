// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Privacy › Keep history in the real settings window (docs/design/privacy.md,
// "Keeping history").

#include "base/test/run_until.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/chrome_pages.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "compass/browser/prefs/compass_prefs.h"
#include "compass/browser/ui/views/settings_window/settings_window.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace compass {
namespace {

using HistoryRetentionBrowserTest = InProcessBrowserTest;

// Three months by default, as upstream; the popup sets the pref.
IN_PROC_BROWSER_TEST_F(HistoryRetentionBrowserTest, KeepHistoryInPrivacy) {
  PrefService* prefs = browser()->GetProfile()->GetPrefs();
  ASSERT_EQ(prefs->GetInteger(prefs::kHistoryKeepDays), 90);
  // Keep history is on Privacy › Browsing data.
  chrome::ShowSettingsSubPage(browser(), "clearBrowserData");
  SettingsWindow* window = SettingsWindow::FromProfile(browser()->GetProfile());
  ASSERT_TRUE(window);
  ASSERT_TRUE(content::WaitForLoadStop(window->web_contents()));
  EXPECT_EQ(content::EvalJs(window->web_contents(), R"(
      new Promise(resolve => {
        const check = () => {
          const select =
              document.querySelector('[data-row="keepHistory"] select');
          if (select && select.options.length === 3 && select.value === '90') {
            const shown = select.selectedOptions[0].textContent.trim();
            select.value = '0';
            select.dispatchEvent(new Event('change'));
            resolve(shown);
          } else {
            setTimeout(check, 20);
          }
        };
        check();
      }))"),
            "3 months");
  EXPECT_TRUE(base::test::RunUntil(
      [&] { return prefs->GetInteger(prefs::kHistoryKeepDays) == 0; }));
}

}  // namespace
}  // namespace compass
