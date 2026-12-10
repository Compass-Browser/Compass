// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#import <AppKit/AppKit.h>

#include "compass/browser/ui/views/frame/window_frame.h"

#include <objc/runtime.h>

#import "components/remote_cocoa/app_shim/native_widget_mac_nswindow.h"
#include "ui/color/color_provider_key.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/native_ui_types.h"
#include "ui/views/cocoa/native_widget_mac_ns_window_host.h"
#include "ui/views/widget/widget.h"

// The window's backdrop: macOS's sidebar material, behind the compositor's
// view (the bridge sorts NSVisualEffectViews first). It lets clicks through
// to the views over it.
@interface CompassBackdropView : NSVisualEffectView
@end

@implementation CompassBackdropView
- (NSView*)hitTest:(NSPoint)point {
  return nil;
}
@end

namespace compass {

namespace {

CompassBackdropView* FindBackdrop(NSView* content_view) {
  for (NSView* view in content_view.subviews) {
    if ([view isKindOfClass:[CompassBackdropView class]]) {
      return static_cast<CompassBackdropView*>(view);
    }
  }
  return nil;
}

}  // namespace

bool IsWindowBackdropSupported() {
  return true;
}

void SetWindowBackdrop(views::Widget* widget, bool on) {
  views::NativeWidgetMacNSWindowHost* host =
      views::NativeWidgetMacNSWindowHost::GetFromNativeWindow(
          widget->GetNativeWindow());
  // Browser windows are always in this process.
  NSWindow* window = host ? host->GetInProcessNSWindow() : nil;
  if (!window) {
    return;
  }
  NSView* content_view = window.contentView;
  CompassBackdropView* backdrop = FindBackdrop(content_view);
  if (!on && !backdrop) {
    return;
  }
  if (on && !backdrop) {
    host->SetLayerAndCompositorOpaque(false);
    window.opaque = NO;
    // As upstream's glass frame: a clear background has AppKit invalidate
    // the window's surface all the time; this is as good as clear.
    window.backgroundColor =
        [NSColor.windowBackgroundColor colorWithAlphaComponent:0.001];
    backdrop = [[CompassBackdropView alloc] initWithFrame:content_view.bounds];
    backdrop.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    backdrop.material = NSVisualEffectMaterialSidebar;
    backdrop.blendingMode = NSVisualEffectBlendingModeBehindWindow;
    backdrop.state = NSVisualEffectStateFollowsWindowActiveState;
    [content_view addSubview:backdrop positioned:NSWindowBelow relativeTo:nil];
  }
  if (on) {
    // The window's mode, which a space can set apart from the system's: the
    // window's own appearance follows the system.
    backdrop.appearance = [NSAppearance
        appearanceNamed:widget->GetColorMode() ==
                                ui::ColorProviderKey::ColorMode::kDark
                            ? NSAppearanceNameDarkAqua
                            : NSAppearanceNameAqua];
  } else {
    [backdrop removeFromSuperview];
    host->SetLayerAndCompositorOpaque(true);
    window.backgroundColor = NSColor.windowBackgroundColor;
    window.opaque = YES;
  }
}

bool IsBubbleBackdropSupported() {
  return true;
}

void AddBubbleBackdrop(views::Widget* widget,
                       const gfx::Rect& bounds,
                       int corner_radius) {
  views::NativeWidgetMacNSWindowHost* host =
      views::NativeWidgetMacNSWindowHost::GetFromNativeWindow(
          widget->GetNativeWindow());
  // Browser bubbles are always in this process.
  NSWindow* window = host ? host->GetInProcessNSWindow() : nil;
  if (!window) {
    return;
  }
  NSView* content_view = window.contentView;
  CompassBackdropView* backdrop = FindBackdrop(content_view);
  if (!backdrop) {
    backdrop = [[CompassBackdropView alloc] initWithFrame:NSZeroRect];
    backdrop.material = NSVisualEffectMaterialSidebar;
    backdrop.blendingMode = NSVisualEffectBlendingModeBehindWindow;
    // Blurred whether or not the bubble has the activation, as the
    // window's frame behind it.
    backdrop.state = NSVisualEffectStateActive;
    [content_view addSubview:backdrop positioned:NSWindowBelow relativeTo:nil];
  }
  // The bubble's rounded rectangle, stretched from its corners.
  const CGFloat radius = corner_radius;
  const CGFloat edge = 2 * radius + 1;
  NSImage* mask = [NSImage
       imageWithSize:NSMakeSize(edge, edge)
             flipped:NO
      drawingHandler:^BOOL(NSRect rect) {
        [NSColor.blackColor set];
        [[NSBezierPath bezierPathWithRoundedRect:rect
                                         xRadius:radius
                                         yRadius:radius] fill];
        return YES;
      }];
  mask.capInsets = NSEdgeInsetsMake(radius, radius, radius, radius);
  mask.resizingMode = NSImageResizingModeStretch;
  backdrop.maskImage = mask;

  const NSRect content_bounds = content_view.bounds;
  NSRect frame = NSMakeRect(bounds.x(), bounds.y(), bounds.width(),
                            bounds.height());
  if (!content_view.isFlipped) {
    frame.origin.y = NSHeight(content_bounds) - bounds.bottom();
  }
  backdrop.frame = frame;
  // The same distance from each edge as the window grows and shrinks with
  // its page.
  backdrop.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
  // The window's mode, which a space can set apart from the system's.
  backdrop.appearance = [NSAppearance
      appearanceNamed:widget->GetColorMode() ==
                              ui::ColorProviderKey::ColorMode::kDark
                          ? NSAppearanceNameDarkAqua
                          : NSAppearanceNameAqua];
  [window invalidateShadow];
}

void SetCaptionButtonsOpacity(views::Widget* widget, float opacity) {
  // Null for a window in another process (an app shim's), which browser
  // windows never are.
  NSWindow* window = widget->GetNativeWindow().GetNativeNSWindow();
  for (NSWindowButton type :
       {NSWindowCloseButton, NSWindowMiniaturizeButton, NSWindowZoomButton}) {
    NSButton* button = [window standardWindowButton:type];
    button.alphaValue = opacity;
    button.hidden = opacity == 0;
  }
}

void FadeCaptionButtons(views::Widget* widget,
                        float opacity,
                        base::TimeDelta duration) {
  NSWindow* window = widget->GetNativeWindow().GetNativeNSWindow();
  if (!window) {
    return;
  }
  if (duration.is_zero()) {
    SetCaptionButtonsOpacity(widget, opacity);
    return;
  }
  NSMutableArray<NSButton*>* buttons = [NSMutableArray array];
  for (NSWindowButton type :
       {NSWindowCloseButton, NSWindowMiniaturizeButton, NSWindowZoomButton}) {
    if (NSButton* button = [window standardWindowButton:type]) {
      button.hidden = NO;
      [buttons addObject:button];
    }
  }
  [NSAnimationContext
      runAnimationGroup:^(NSAnimationContext* context) {
        context.duration = duration.InSecondsF();
        for (NSButton* button in buttons) {
          button.animator.alphaValue = opacity;
        }
      }
      completionHandler:^{
        // Not if a fade in took over.
        for (NSButton* button in buttons) {
          if (opacity == 0 && button.alphaValue == 0) {
            button.hidden = YES;
          }
        }
      }];
}

gfx::Rect GetCaptionButtonsBounds(views::Widget* widget) {
  NSWindow* window = widget->GetNativeWindow().GetNativeNSWindow();
  if (!window) {
    return gfx::Rect();
  }
  gfx::Rect bounds;
  const NSRect frame = window.frame;
  for (NSWindowButton type :
       {NSWindowCloseButton, NSWindowMiniaturizeButton, NSWindowZoomButton}) {
    NSButton* button = [window standardWindowButton:type];
    if (!button) {
      continue;
    }
    // From the window's top left (AppKit's y goes up from its bottom).
    const NSRect rect = [button convertRect:button.bounds toView:nil];
    bounds.Union(gfx::Rect(rect.origin.x, NSHeight(frame) - NSMaxY(rect),
                           NSWidth(rect), NSHeight(rect)));
  }
  return bounds;
}

void SetCaptionButtonsShift(views::Widget* widget, int shift) {
  NSWindow* window = widget->GetNativeWindow().GetNativeNSWindow();
  if (!window) {
    return;
  }
  // Upstream's frame (BrowserWindowFrame, patch) adds it to the buttons'
  // inset.
  objc_setAssociatedObject(window, sel_registerName("compassCaptionButtonsShift"),
                           shift ? @(shift) : nil,
                           OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  // Moved now, by what's left to go: AppKit lays them out only now and
  // then (it asks the frame's inset then, which agrees). Cheap enough for
  // every frame of the sidebar's animation.
  NSButton* close = [window standardWindowButton:NSWindowCloseButton];
  if (!close) {
    return;
  }
  const CGFloat x = [close convertRect:close.bounds toView:nil].origin.x;
  const CGFloat delta = GetSystemCaptionButtonsInset() + shift - x;
  if (delta == 0) {
    return;
  }
  for (NSWindowButton type :
       {NSWindowCloseButton, NSWindowMiniaturizeButton, NSWindowZoomButton}) {
    NSButton* button = [window standardWindowButton:type];
    NSPoint origin = button.frame.origin;
    origin.x += delta;
    [button setFrameOrigin:origin];
  }
}

void RelayoutCaptionButtons(views::Widget* widget) {
  NSWindow* window = widget->GetNativeWindow().GetNativeNSWindow();
  if (!window) {
    return;
  }
  // As upstream's BrowserFrameViewMac::OnTabStripStateChanged(): toggling
  // the full size content view lays the buttons out again (asking the
  // title bar height and the inset, shift included).
  const NSRect frame = window.frame;
  const NSUInteger style_mask = window.styleMask;
  window.styleMask = style_mask ^ NSWindowStyleMaskFullSizeContentView;
  window.styleMask = style_mask;
  [window setFrame:frame display:YES];
}

gfx::Rect GetCaptionButtonBoundsForTesting(views::Widget* widget) {
  NSWindow* window = widget->GetNativeWindow().GetNativeNSWindow();
  NSButton* close = [window standardWindowButton:NSWindowCloseButton];
  if (!close) {
    return gfx::Rect();
  }
  // From the window's top left (AppKit's y goes up from its bottom).
  const NSRect rect = [close convertRect:close.bounds toView:nil];
  const NSRect frame = window.frame;
  return gfx::Rect(rect.origin.x,
                   NSHeight(frame) - NSMaxY(rect), NSWidth(rect),
                   NSHeight(rect));
}

int GetSystemCaptionButtonsInset() {
  // Upstream's BrowserWindowFrame -_minXTitlebarWidgetInset; AppKit's
  // before macOS 26.
  if (@available(macOS 26, *)) {
    return 13;
  }
  return 20;
}

}  // namespace compass
