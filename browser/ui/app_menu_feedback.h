// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_UI_APP_MENU_FEEDBACK_H_
#define COMPASS_BROWSER_UI_APP_MENU_FEEDBACK_H_

// The app menu's Send feedback… (docs/design/analytics.md), which upstream's
// AppMenuModel adds after About (patches/
// chrome-browser-ui-toolbar-app_menu_model.cc.patch); its command is
// compass::kSendFeedbackCommand (compass_command_ids.h), which
// compass::HandleBrowserCommand() runs.
//
// A declaration only, in //compass/browser/ui:app_menu_hooks, so upstream's
// toolbar target can include it without Compass's strings; defined in
// //compass/browser/ui.
namespace compass {

// The item's label, IDS_COMPASS_MENU_SEND_FEEDBACK.
int GetSendFeedbackMenuStringId();

// New blank window's, after New Incognito window: IDS_COMPASS_NEW_BLANK_WINDOW
// (kNewBlankWindowCommand; docs/design/spaces.md, "Blank windows").
int GetNewBlankWindowMenuStringId();

}  // namespace compass

#endif  // COMPASS_BROWSER_UI_APP_MENU_FEEDBACK_H_
