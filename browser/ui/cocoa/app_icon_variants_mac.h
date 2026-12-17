// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_UI_COCOA_APP_ICON_VARIANTS_MAC_H_
#define COMPASS_BROWSER_UI_COCOA_APP_ICON_VARIANTS_MAC_H_

#import <AppKit/AppKit.h>

namespace compass::app_icon {

// Only icons shipped in the outer app bundle are selectable.
NSArray<NSURL*>* Variants(NSBundle* app);

// Run on the icon file sequence. An empty id clears the custom file icon.
// On success, |image| is the image for the Dock (nil for the original).
bool Apply(NSBundle* app, NSString* icon_id, bool restoring, NSImage** image);

}  // namespace compass::app_icon

#endif  // COMPASS_BROWSER_UI_COCOA_APP_ICON_VARIANTS_MAC_H_
