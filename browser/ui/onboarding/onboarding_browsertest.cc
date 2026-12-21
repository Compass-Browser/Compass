// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/onboarding/onboarding.h"

#include <optional>
#include <string>

#include "base/run_loop.h"
#include "base/test/run_until.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_attributes_entry.h"
#include "chrome/browser/profiles/profile_attributes_storage.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "compass/browser/adblock/adblock_prefs.h"
#include "compass/browser/prefs/compass_prefs.h"
#include "compass/browser/sidebar/space_model.h"
#include "compass/browser/ui/views/settings_window/settings_window.h"
#include "compass/browser/ui/webui/welcome/welcome_ui.h"
#include "compass/browser/sidebar/space_list.h"
#include "compass/browser/window_sync/space_service.h"
#include "compass/components/compass_reports/analytics_prefs.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

// The first-run onboarding: docs/design/onboarding.md.

namespace compass::onboarding {
namespace {

// Finds |selector| anywhere in the page, through every shadow root.
constexpr char kDeepQuery[] = R"(
  function deepQuery(selector, root = document) {
    const found = root.querySelector(selector);
    if (found) {
      return found;
    }
    for (const element of root.querySelectorAll('*')) {
      if (element.shadowRoot) {
        const inside = deepQuery(selector, element.shadowRoot);
        if (inside) {
          return inside;
        }
      }
    }
    return null;
  }
)";

class OnboardingBrowserTest : public InProcessBrowserTest {
 protected:
  void TearDownOnMainThread() override {
    SetFirstRunForOnboardingForTesting(std::nullopt);
    SetStartupQuestionsForTesting(std::nullopt);
    local_state().ClearPref(prefs::kOnboardingDone);
    local_state().ClearPref(reports::prefs::kAnalyticsEnabled);
    local_state().ClearPref(reports::prefs::kAnalyticsAsked);
    local_state().ClearPref(adblock::prefs::kEnabled);
    InProcessBrowserTest::TearDownOnMainThread();
  }

  PrefService& local_state() { return *g_browser_process->local_state(); }

  // The onboarding dialog's page, or null.
  static content::WebContents* Dialog() {
    return GetOnboardingDialogContentsForTesting();
  }

  // Opens a window, as the first of a run that |first_run| says, and lets
  // its sidebar decide.
  BrowserWindowInterface* OpenFirstWindow(bool first_run) {
    SetFirstRunForOnboardingForTesting(first_run);
    BrowserWindowInterface* window = CreateBrowser(browser()->GetProfile());
    base::RunLoop().RunUntilIdle();
    return window;
  }

  // Resolves with what |expression| (using deepQuery()) gives once it's
  // truthy.
  static content::EvalJsResult WaitFor(content::WebContents* contents,
                                       const std::string& expression) {
    return content::EvalJs(contents, std::string(kDeepQuery) + R"(
      new Promise(resolve => {
        const check = () => {
          const value = ()" + expression + R"();
          if (value) {
            resolve(value);
          } else {
            setTimeout(check, 20);
          }
        };
        check();
      }))");
  }

  // Clicks Continue (or Skip) until |selector| shows; true once it does.
  static content::EvalJsResult ContinueTo(content::WebContents* contents,
                                          const std::string& selector) {
    return content::EvalJs(contents, std::string(kDeepQuery) + R"(
      new Promise(resolve => {
        let clicks = 0;
        const step = () => {
          if (deepQuery(')" + selector + R"(')) {
            resolve(true);
            return;
          }
          const next = deepQuery('#next');
          if (next && !next.disabled) {
            if (++clicks > 10) {
              resolve(false);
              return;
            }
            next.click();
          }
          setTimeout(step, 20);
        };
        step();
      }))");
  }
};

// A fresh install's first window opens the onboarding, in a dialog.
IN_PROC_BROWSER_TEST_F(OnboardingBrowserTest, OpensOnFirstRun) {
  OpenFirstWindow(/*first_run=*/true);
  ASSERT_TRUE(base::test::RunUntil([&] { return Dialog(); }));
  EXPECT_EQ(Dialog()->GetVisibleURL().host(), kWelcomeHost);
}

// It opens once: a second window of the same first run opens no other.
IN_PROC_BROWSER_TEST_F(OnboardingBrowserTest, OnlyTheFirstWindow) {
  OpenFirstWindow(/*first_run=*/true);
  ASSERT_TRUE(base::test::RunUntil([&] { return Dialog(); }));
  content::WebContents* first = Dialog();
  CreateBrowser(browser()->GetProfile());
  base::RunLoop().RunUntilIdle();
  EXPECT_EQ(Dialog(), first);
}

// Not after an update: only a first run opens it.
IN_PROC_BROWSER_TEST_F(OnboardingBrowserTest, NotOnLaterRuns) {
  OpenFirstWindow(/*first_run=*/false);
  EXPECT_FALSE(Dialog());
}

// Not once it was finished or skipped.
IN_PROC_BROWSER_TEST_F(OnboardingBrowserTest, NotOnceDone) {
  local_state().SetBoolean(prefs::kOnboardingDone, true);
  OpenFirstWindow(/*first_run=*/true);
  EXPECT_FALSE(Dialog());
}

// The steps change what they say: the space, the ad blocker; the AI step
// opens its settings; "Skip setup" ends it for good and closes the dialog.
IN_PROC_BROWSER_TEST_F(OnboardingBrowserTest, Steps) {
  OpenFirstWindow(/*first_run=*/true);
  ASSERT_TRUE(base::test::RunUntil([&] { return Dialog(); }));
  content::WebContents* contents = Dialog();
  ASSERT_TRUE(content::WaitForLoadStop(contents));

  // compassbrowser.org's look from Compass UI's web kit: the palette and
  // fonts of /compass_ui/site.css.
  EXPECT_EQ(true, content::EvalJs(contents,
                                  "getComputedStyle(document.body).fontFamily"
                                  ".includes('Geist')"));

  // The first step asks the user's name, which the profile takes too.
  ASSERT_EQ(true, WaitFor(contents, "!!deepQuery('#user-name')"));
  ASSERT_TRUE(content::ExecJs(contents, std::string(kDeepQuery) + R"(
    const name = deepQuery('#user-name');
    name.value = '  Ada  ';
    name.dispatchEvent(new Event('input'));
  )"));
  ASSERT_EQ(true, ContinueTo(contents, "#space-name"));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return local_state().GetString(prefs::kUserName) == "Ada"; }));
  ProfileAttributesEntry* entry =
      g_browser_process->profile_manager()
          ->GetProfileAttributesStorage()
          .GetProfileAttributesWithPath(browser()->GetProfile()->GetPath());
  ASSERT_TRUE(entry);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return entry->GetLocalProfileName() == u"Ada"; }));
  // The first window recorded when Compass was first used.
  EXPECT_FALSE(local_state().GetTime(prefs::kFirstUseTime).is_null());

  // The space: a name, the palette's blue (the second swatch) and the work
  // symbol.
  ASSERT_EQ(true, ContinueTo(contents, "#space-name"));
  ASSERT_TRUE(content::ExecJs(contents, std::string(kDeepQuery) + R"(
    const name = deepQuery('#space-name');
    name.value = 'Work';
    name.dispatchEvent(new Event('input'));
    deepQuery('.swatch:nth-child(2)').click();
    deepQuery('.icon-choice[data-symbol="work"]').click();
  )"));
  SpaceModel& space =
      SpaceService::Get(browser()->GetProfile())->space_list().active_space();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return space.color() == SpaceColor::kBlue; }));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return space.icon() == *SpaceIcon::Symbol("work"); }));
  // Continue keeps the name.
  ASSERT_EQ(true, ContinueTo(contents, "#ad-block"));
  ASSERT_TRUE(base::test::RunUntil([&] { return space.name() == u"Work"; }));

  // The ad blocker, on by default.
  EXPECT_EQ(true, WaitFor(contents, "deepQuery('#ad-block').checked"));
  ASSERT_TRUE(content::ExecJs(contents, std::string(kDeepQuery) +
                                            "deepQuery('#ad-block').click();"));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return !local_state().GetBoolean(adblock::prefs::kEnabled); }));

  // Help improve Compass: off until ticked; "See what's sent" shows the
  // ping as it would go (docs/design/analytics.md).
  ASSERT_EQ(true, ContinueTo(contents, "#analytics"));
  EXPECT_EQ(false, content::EvalJs(contents, std::string(kDeepQuery) +
                                                 "deepQuery('#analytics')"
                                                 ".checked"));
  ASSERT_TRUE(content::ExecJs(contents, std::string(kDeepQuery) + R"(
    deepQuery('.whats-sent').open = true;
  )"));
  EXPECT_EQ(true, WaitFor(contents, "deepQuery('#analytics-preview')"
                                    ".textContent.includes('\"ping\"')"));
  EXPECT_FALSE(local_state().GetBoolean(reports::prefs::kAnalyticsEnabled));
  ASSERT_TRUE(content::ExecJs(contents, std::string(kDeepQuery) +
                                            "deepQuery('#analytics').click();"));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return local_state().GetBoolean(reports::prefs::kAnalyticsEnabled);
  }));

  // The AI step opens the settings window's AI pane (its "claude" sub-page).
  ASSERT_EQ(true, ContinueTo(contents, "#ai"));
  // Its button, site_pill.css.js's.
  EXPECT_EQ("999px 13px",
            content::EvalJs(contents, std::string(kDeepQuery) +
                                          "(s => s.borderRadius + ' ' + "
                                          "s.fontSize)(getComputedStyle("
                                          "deepQuery('#ai')))"));
  ASSERT_TRUE(content::ExecJs(contents, std::string(kDeepQuery) +
                                            "deepQuery('#ai').click();"));
  ASSERT_TRUE(base::test::RunUntil([&] {
    SettingsWindow* settings =
        SettingsWindow::FromProfile(browser()->GetProfile());
    return settings && settings->web_contents() &&
           settings->web_contents()->GetVisibleURL().path() == "/ai";
  }));

  // Skip setup: done, and the dialog goes.
  content::WebContentsDestroyedWatcher closed(contents);
  ASSERT_TRUE(content::ExecJs(contents, std::string(kDeepQuery) +
                                            "deepQuery('#skip-setup').click();"));
  closed.Wait();
  EXPECT_TRUE(local_state().GetBoolean(prefs::kOnboardingDone));
  // Analytics was asked about with the rest.
  EXPECT_TRUE(local_state().GetBoolean(reports::prefs::kAnalyticsAsked));
}

// Skip setup before the analytics step shows that step first, which Done
// ends: the question is never skipped, and the switch stays off.
IN_PROC_BROWSER_TEST_F(OnboardingBrowserTest, SkipSetupAsksAnalytics) {
  OpenFirstWindow(/*first_run=*/true);
  ASSERT_TRUE(base::test::RunUntil([&] { return Dialog(); }));
  content::WebContents* contents = Dialog();
  ASSERT_EQ(true, WaitFor(contents, "!!deepQuery('#skip-setup')"));
  ASSERT_TRUE(content::ExecJs(contents, std::string(kDeepQuery) +
                                            "deepQuery('#skip-setup').click();"));
  ASSERT_EQ(true, WaitFor(contents, "!!deepQuery('#analytics')"));
  EXPECT_FALSE(local_state().GetBoolean(prefs::kOnboardingDone));
  EXPECT_EQ(false, content::EvalJs(contents,
                                   std::string(kDeepQuery) +
                                       "!!deepQuery('#skip-setup') || "
                                       "!!deepQuery('#back') || "
                                       "!!deepQuery('#next') || "
                                       "deepQuery('#analytics').checked"));
  content::WebContentsDestroyedWatcher closed(contents);
  ASSERT_TRUE(content::ExecJs(contents, std::string(kDeepQuery) +
                                            "deepQuery('#finish').click();"));
  closed.Wait();
  EXPECT_TRUE(local_state().GetBoolean(prefs::kOnboardingDone));
  EXPECT_TRUE(local_state().GetBoolean(reports::prefs::kAnalyticsAsked));
  EXPECT_FALSE(local_state().GetBoolean(reports::prefs::kAnalyticsEnabled));
}

// An install from before the analytics step is asked once, with that step
// alone; Done closes it, analytics still off unless ticked.
IN_PROC_BROWSER_TEST_F(OnboardingBrowserTest, AsksExistingInstallsOnce) {
  SetStartupQuestionsForTesting(true);
  local_state().SetBoolean(prefs::kOnboardingDone, true);
  OpenFirstWindow(/*first_run=*/false);
  ASSERT_TRUE(base::test::RunUntil([&] { return Dialog(); }));
  content::WebContents* contents = Dialog();
  EXPECT_EQ(contents->GetVisibleURL().query(), "analytics");
  ASSERT_EQ(true, WaitFor(contents, "!!deepQuery('#analytics')"));
  EXPECT_EQ(false, content::EvalJs(contents,
                                   std::string(kDeepQuery) +
                                       "!!deepQuery('#user-name') || "
                                       "!!deepQuery('#skip-setup') || "
                                       "!!deepQuery('#next')"));
  EXPECT_EQ(false, content::EvalJs(contents, std::string(kDeepQuery) +
                                                 "deepQuery('#analytics')"
                                                 ".checked"));
  content::WebContentsDestroyedWatcher closed(contents);
  ASSERT_TRUE(content::ExecJs(contents, std::string(kDeepQuery) +
                                            "deepQuery('#finish').click();"));
  closed.Wait();
  EXPECT_TRUE(local_state().GetBoolean(reports::prefs::kAnalyticsAsked));
  EXPECT_FALSE(local_state().GetBoolean(reports::prefs::kAnalyticsEnabled));

  // Never again.
  OpenFirstWindow(/*first_run=*/false);
  EXPECT_FALSE(Dialog());
}

// Not with --no-first-run (browser tests, automation).
IN_PROC_BROWSER_TEST_F(OnboardingBrowserTest, NoQuestionsWithNoFirstRun) {
  local_state().SetBoolean(prefs::kOnboardingDone, true);
  OpenFirstWindow(/*first_run=*/false);
  EXPECT_FALSE(Dialog());
  EXPECT_FALSE(local_state().GetBoolean(reports::prefs::kAnalyticsAsked));
}

}  // namespace
}  // namespace compass::onboarding
