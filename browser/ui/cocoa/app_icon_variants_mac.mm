// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#import "compass/browser/ui/cocoa/app_icon_variants_mac.h"

namespace compass::app_icon {

NSArray<NSURL*>* Variants(NSBundle* app) {
  NSArray<NSURL*>* urls = [app URLsForResourcesWithExtension:@"icns"
                                                subdirectory:@"CompassIcons"];
  return
      [urls sortedArrayUsingComparator:^NSComparisonResult(NSURL* a, NSURL* b) {
        return [a.lastPathComponent compare:b.lastPathComponent];
      }];
}

bool Apply(NSBundle* app, NSString* icon_id, bool restoring, NSImage** image) {
  *image = nil;
  if (![app.bundlePath.pathExtension isEqualToString:@"app"] || !icon_id) {
    return false;
  }
  if (icon_id.length) {
    for (NSURL* url in Variants(app)) {
      if ([url.lastPathComponent.stringByDeletingPathExtension
              isEqualToString:icon_id]) {
        *image = [[NSImage alloc] initWithContentsOfURL:url];
        break;
      }
    }
    if (![*image isValid]) {
      return false;
    }
    // Finder stores a folder's custom icon in the resource fork of Icon\r.
    // Avoid rewriting it at each launch. Sparkle can replace the app bundle.
    NSString* custom =
        [app.bundlePath stringByAppendingPathComponent:@"Icon\r"];
    if (restoring && [NSFileManager.defaultManager fileExistsAtPath:custom]) {
      return true;
    }
  }
  return [[NSWorkspace sharedWorkspace] setIcon:*image
                                        forFile:app.bundlePath
                                        options:0];
}

}  // namespace compass::app_icon
