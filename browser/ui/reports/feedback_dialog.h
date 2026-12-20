// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_UI_REPORTS_FEEDBACK_DIALOG_H_
#define COMPASS_BROWSER_UI_REPORTS_FEEDBACK_DIALOG_H_

#include <cstdint>
#include <vector>

class BrowserWindowInterface;

namespace content {
class WebContents;
}

namespace compass {

enum class FeedbackDialogMode {
  // "Send feedback": a bug report or an idea.
  kFeedback,
  // The crash prompt (crash_prompt.h).
  kCrashes,
};

// Opens compass://compass-feedback in a dialog over |browser|, modal to it. For
// feedback, the active tab is captured first: the form offers it as the
// screenshot, unticked. One dialog at a time.
void ShowFeedbackDialog(BrowserWindowInterface* browser,
                        FeedbackDialogMode mode);

// The same over the newest normal window (Settings, the macOS Help menu);
// nothing without one.
void ShowFeedbackDialogInNewestWindow();

// kSendFeedbackCommand (the menus' Send feedback…): the form over |browser|,
// or the newest normal window when |browser| isn't one; false for other
// commands.
bool HandleSendFeedbackCommand(BrowserWindowInterface* browser, int id);

// The active tab's picture, as JPEG, taken when the dialog opened; empty
// if there's none. The form sends it only if the user ticks it.
const std::vector<uint8_t>& FeedbackScreenshot();

// Tests: the open dialog's page, or null.
content::WebContents* GetFeedbackDialogContentsForTesting();

}  // namespace compass

#endif  // COMPASS_BROWSER_UI_REPORTS_FEEDBACK_DIALOG_H_
