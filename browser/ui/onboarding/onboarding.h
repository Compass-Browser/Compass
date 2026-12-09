// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_UI_ONBOARDING_ONBOARDING_H_
#define COMPASS_BROWSER_UI_ONBOARDING_ONBOARDING_H_

#include <optional>

class BrowserWindowInterface;

namespace content {
class WebContents;
}

// The first-run onboarding (docs/design/onboarding.md): compass://welcome,
// in a dialog over the first window of a fresh install, modal to it.
namespace compass::onboarding {

// Opens the welcome tab even when it isn't the first run, or the onboarding
// was done: for trying the page.
inline constexpr char kForceOnboardingSwitch[] = "compass-force-onboarding";

// On the first run (first_run::IsChromeFirstRun()), unless the onboarding
// was finished or skipped (prefs::kOnboardingDone), opens compass://welcome
// in a dialog over the process's first normal window. Only that window
// decides. Closing the dialog, however it's closed, marks the onboarding
// done. Called by the sidebar of each window once it's built.
void MaybeOpenOnboarding(BrowserWindowInterface* browser);

// Tests: the open dialog's page, or null.
content::WebContents* GetOnboardingDialogContentsForTesting();

// Tests: the next normal window is considered again, as a first run or not
// (nullopt: as first_run::IsChromeFirstRun() says).
void SetFirstRunForOnboardingForTesting(std::optional<bool> first_run);

}  // namespace compass::onboarding

#endif  // COMPASS_BROWSER_UI_ONBOARDING_ONBOARDING_H_
