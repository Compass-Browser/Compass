// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#import "compass/browser/ui/cocoa/help_menu_mac.h"

#include "compass/browser/ui/reports/feedback_dialog.h"
#include "compass/strings/grit/compass_strings.h"
#include "ui/base/l10n/l10n_util_mac.h"

@interface CompassSendFeedbackTarget : NSObject
- (void)sendFeedback:(id)sender;
@end

@implementation CompassSendFeedbackTarget

- (void)sendFeedback:(id)sender {
  // The picture the form offers: the window in front (a browser window, the
  // settings window...).
  NSWindow* front = NSApp.keyWindow ? NSApp.keyWindow : NSApp.mainWindow;
  compass::ShowFeedbackDialogInNewestWindow(
      front ? gfx::NativeWindow(front) : gfx::NativeWindow());
}

@end

namespace compass {

NSMenuItem* BuildSendFeedbackMenuItem() {
  // A menu item doesn't keep its target.
  static CompassSendFeedbackTarget* target =
      [[CompassSendFeedbackTarget alloc] init];
  NSMenuItem* item = [[NSMenuItem alloc]
      initWithTitle:l10n_util::GetNSStringWithFixup(
                        IDS_COMPASS_MENU_SEND_FEEDBACK_MAC)
             action:@selector(sendFeedback:)
      keyEquivalent:@""];
  item.target = target;
  return item;
}

}  // namespace compass
