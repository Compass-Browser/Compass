// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/views/site_actions/share_picker_mac.h"

#import <AppKit/AppKit.h>

#include <utility>

#include "base/apple/foundation_util.h"
#include "base/files/file_path.h"
#include "base/strings/sys_string_conversions.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/mac/coordinate_conversion.h"
#include "ui/views/view.h"
#include "ui/views/widget/widget.h"
#include "url/gurl.h"

// Adds Compass's entries before the system's, and keeps itself (and the
// picker) alive until the picker closes.
@interface CompassSharePickerDelegate
    : NSObject <NSSharingServicePickerDelegate>
@property(nonatomic, strong) NSSharingServicePicker* picker;
@property(nonatomic, copy) NSArray<NSSharingService*>* services;
@end

namespace {

// The delegates of open pickers.
NSMutableSet<CompassSharePickerDelegate*>* OpenPickers() {
  static NSMutableSet<CompassSharePickerDelegate*>* pickers =
      [[NSMutableSet alloc] init];
  return pickers;
}

}  // namespace

@implementation CompassSharePickerDelegate

@synthesize picker = _picker;
@synthesize services = _services;

- (NSArray<NSSharingService*>*)
       sharingServicePicker:(NSSharingServicePicker*)sharingServicePicker
    sharingServicesForItems:(NSArray*)items
    proposedSharingServices:(NSArray<NSSharingService*>*)proposedServices {
  return [self.services arrayByAddingObjectsFromArray:proposedServices];
}

- (void)sharingServicePicker:(NSSharingServicePicker*)sharingServicePicker
     didChooseSharingService:(NSSharingService*)service {
  // Also when it closes without a choice (|service| nil).
  [OpenPickers() removeObject:self];
}

@end

namespace compass {

SharePickerItem::SharePickerItem() = default;
SharePickerItem::SharePickerItem(std::u16string title,
                                 std::string symbol,
                                 base::RepeatingClosure action)
    : title(std::move(title)),
      symbol(std::move(symbol)),
      action(std::move(action)) {}
SharePickerItem::SharePickerItem(SharePickerItem&&) = default;
SharePickerItem& SharePickerItem::operator=(SharePickerItem&&) = default;
SharePickerItem::~SharePickerItem() = default;

namespace {

// Shows the picker for |shared| beside |rect| (in screen coordinates) in
// |window|, with |items| first.
void ShowPicker(NSWindow* window,
                NSRect rect,
                NSArray* shared,
                std::vector<SharePickerItem> items) {
  NSView* content = window.contentView;
  if (!content) {
    return;
  }

  NSMutableArray<NSSharingService*>* services = [NSMutableArray array];
  for (SharePickerItem& item : items) {
    NSImage* image =
        [NSImage imageWithSystemSymbolName:base::SysUTF8ToNSString(item.symbol)
                  accessibilityDescription:nil];
    base::RepeatingClosure action = std::move(item.action);
    NSSharingService* service = [[NSSharingService alloc]
         initWithTitle:base::SysUTF16ToNSString(item.title)
                 image:image ? image : [[NSImage alloc] init]
        alternateImage:nil
               handler:^{
                 action.Run();
               }];
    [services addObject:service];
  }

  CompassSharePickerDelegate* delegate =
      [[CompassSharePickerDelegate alloc] init];
  delegate.services = services;
  delegate.picker = [[NSSharingServicePicker alloc] initWithItems:shared];
  delegate.picker.delegate = delegate;
  [OpenPickers() addObject:delegate];

  // From the screen to the window's content view.
  rect = [window convertRectFromScreen:rect];
  rect = [content convertRect:rect fromView:nil];
  [delegate.picker showRelativeToRect:rect
                               ofView:content
                        preferredEdge:NSRectEdgeMaxX];
}

}  // namespace

void ShowSharePicker(views::View* anchor,
                     const GURL& url,
                     std::vector<SharePickerItem> items) {
  views::Widget* widget = anchor ? anchor->GetWidget() : nullptr;
  NSWindow* window =
      widget ? widget->GetNativeWindow().GetNativeNSWindow() : nil;
  NSURL* ns_url = [NSURL URLWithString:base::SysUTF8ToNSString(url.spec())];
  if (!window || !ns_url) {
    return;
  }
  ShowPicker(window, gfx::ScreenRectToNSRect(anchor->GetBoundsInScreen()),
             @[ ns_url ], std::move(items));
}

void ShowSharePickerForFile(gfx::NativeView view,
                            const gfx::Rect& anchor,
                            const base::FilePath& file,
                            std::vector<SharePickerItem> items) {
  NSWindow* window = view.GetNativeNSView().window;
  if (!window) {
    return;
  }
  ShowPicker(window, gfx::ScreenRectToNSRect(anchor),
             @[ base::apple::FilePathToNSURL(file) ], std::move(items));
}

}  // namespace compass
