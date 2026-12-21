// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_UI_COCOA_HELP_MENU_MAC_H_
#define COMPASS_BROWSER_UI_COCOA_HELP_MENU_MAC_H_

#import <AppKit/AppKit.h>

namespace compass {

// Help › Send Feedback… (docs/design/analytics.md), which upstream's
// BuildHelpMenu() puts first (patches/
// chrome-browser-ui-cocoa-main_menu_builder.mm.patch): the feedback form
// over the newest window, offering a picture of the window in front. Its own
// target, not a command: AppKit enables it whatever upstream's command
// updater knows.
NSMenuItem* BuildSendFeedbackMenuItem();

}  // namespace compass

#endif  // COMPASS_BROWSER_UI_COCOA_HELP_MENU_MAC_H_
