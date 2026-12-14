// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/views/little_window/little_window_mac.h"

#import <AppKit/AppKit.h>
#include <CoreGraphics/CoreGraphics.h>
#include <unistd.h>

#include <vector>

#include "base/apple/bridging.h"
#include "base/functional/bind.h"
#include "base/scoped_observation.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "ui/gfx/mac/coordinate_conversion.h"
#include "ui/gfx/native_ui_types.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_observer.h"

namespace compass {

namespace {

// After showing the window: once more when the activation macOS started has
// raised the app's windows, and once in case it came later still.
constexpr base::TimeDelta kSettleDelay = base::Milliseconds(300);
constexpr base::TimeDelta kActivationWatch = base::Seconds(2);

NSArray* CopyOnScreenWindows() {
  return base::apple::CFToNSOwnershipCast(CGWindowListCopyWindowInfo(
      kCGWindowListOptionOnScreenOnly | kCGWindowListExcludeDesktopElements,
      kCGNullWindowID));
}

void ReorderBehind(NSWindow* little, NSInteger opener) {
  if (!little) {
    return;
  }
  // Front to back: ours above the opener's window, in that order.
  std::vector<NSInteger> above;
  const pid_t self = getpid();
  bool found = false;
  for (NSDictionary* info in CopyOnScreenWindows()) {
    const NSInteger number = [info[(id)kCGWindowNumber] integerValue];
    if (number == opener) {
      found = true;
      break;
    }
    if ([info[(id)kCGWindowOwnerPID] intValue] == self &&
        [info[(id)kCGWindowLayer] intValue] == 0) {
      above.push_back(number);
    }
  }
  if (!found) {
    return;
  }
  // Back to front, each just under the opener's window: the order holds.
  for (auto it = above.rbegin(); it != above.rend(); ++it) {
    NSWindow* window = [NSApp windowWithWindowNumber:*it];
    if (!window || window == little || window.parentWindow ||
        window.level != NSNormalWindowLevel) {
      continue;
    }
    [window orderWindow:NSWindowBelow relativeTo:opener];
  }
  [little orderFront:nil];
}

// |window| is |root| or one of its child windows (a bubble, a prompt).
bool IsWithin(NSWindow* window, NSWindow* root) {
  for (; window; window = window.parentWindow) {
    if (window == root) {
      return true;
    }
  }
  return false;
}

}  // namespace

std::optional<OpenerWindow> FindOpenerWindow() {
  const pid_t self = getpid();
  for (NSDictionary* info in CopyOnScreenWindows()) {
    if ([info[(id)kCGWindowLayer] intValue] != 0 ||
        [info[(id)kCGWindowOwnerPID] intValue] == self ||
        [info[(id)kCGWindowAlpha] doubleValue] <= 0) {
      continue;
    }
    CGRect rect;
    if (!CGRectMakeWithDictionaryRepresentation(
            (__bridge CFDictionaryRef)info[(id)kCGWindowBounds], &rect) ||
        rect.size.width < 100 || rect.size.height < 100) {
      continue;
    }
    // CoreGraphics' global coordinates, like gfx's screen coordinates on
    // macOS, start at the primary display's top left.
    return OpenerWindow{
        gfx::Rect(rect),
        static_cast<int>([info[(id)kCGWindowNumber] integerValue]),
        [info[(id)kCGWindowOwnerPID] intValue]};
  }
  return std::nullopt;
}

void KeepOtherWindowsBehind(views::Widget* little, const OpenerWindow& opener) {
  NSWindow* window = little->GetNativeWindow().GetNativeNSWindow();
  const NSInteger number = opener.number;
  ReorderBehind(window, number);

  __weak NSWindow* weak_window = window;
  dispatch_after(dispatch_time(DISPATCH_TIME_NOW,
                               kSettleDelay.InNanoseconds()),
                 dispatch_get_main_queue(), ^{
                   ReorderBehind(weak_window, number);
                 });

  __block id observer = [NSNotificationCenter.defaultCenter
      addObserverForName:NSApplicationDidBecomeActiveNotification
                  object:NSApp
                   queue:nil
              usingBlock:^(NSNotification*) {
                ReorderBehind(weak_window, number);
              }];
  dispatch_after(
      dispatch_time(DISPATCH_TIME_NOW, kActivationWatch.InNanoseconds()),
      dispatch_get_main_queue(), ^{
        [NSNotificationCenter.defaultCenter removeObserver:observer];
      });
}

namespace {

// Gives the focus back to the opener's app when the little window closes
// while it's key. Decided in OnWidgetClosing(), before the bridge's
// -orderOut: (native_widget_ns_window_bridge.mm, CloseWindow()): that makes
// Compass's next window key at once, so by NSWindowWillCloseNotification the
// little window no longer is, and the key change looked like the user going
// on in Compass. Deletes itself when the widget closes or goes.
class OpenerReturner : public views::WidgetObserver {
 public:
  OpenerReturner(views::Widget* little, pid_t pid) : pid_(pid) {
    observation_.Observe(little);
    NSWindow* window = little->GetNativeWindow().GetNativeNSWindow();
    __weak NSWindow* weak_window = window;
    // Another Compass window key (not one of the little window's bubbles):
    // the user went on in Compass. Only once the little window has been
    // key: as the link's activation comes in, macOS may first make the
    // window that was key before it key again.
    __block bool shown = window.keyWindow;
    bool* went_on = &went_on_;
    became_key_ = [NSNotificationCenter.defaultCenter
        addObserverForName:NSWindowDidBecomeKeyNotification
                    object:nil
                     queue:nil
                usingBlock:^(NSNotification* note) {
                  if (IsWithin(note.object, weak_window)) {
                    shown = true;
                  } else if (shown) {
                    *went_on = true;
                  }
                }];
  }
  OpenerReturner(const OpenerReturner&) = delete;
  OpenerReturner& operator=(const OpenerReturner&) = delete;
  ~OpenerReturner() override {
    [NSNotificationCenter.defaultCenter removeObserver:became_key_];
  }

  // views::WidgetObserver:
  void OnWidgetClosing(views::Widget* widget) override {
    NSWindow* window = widget->GetNativeWindow().GetNativeNSWindow();
    const bool key = !went_on_ && NSApp.active && window &&
                     IsWithin(NSApp.keyWindow, window);
    const pid_t pid = pid_;
    delete this;
    if (!key) {
      return;
    }
    NSRunningApplication* app =
        [NSRunningApplication runningApplicationWithProcessIdentifier:pid];
    if (!app || app.terminated) {
      return;
    }
    // Since macOS 14 an app activates another only by yielding to it first.
    if (@available(macOS 14, *)) {
      [NSApp yieldActivationToApplication:app];
    }
    [app activateWithOptions:0];
  }
  void OnWidgetDestroying(views::Widget* widget) override { delete this; }

 private:
  const pid_t pid_;
  bool went_on_ = false;
  id became_key_ = nil;
  base::ScopedObservation<views::Widget, views::WidgetObserver> observation_{
      this};
};

}  // namespace

void ReturnToOpenerOnClose(views::Widget* little, const OpenerWindow& opener) {
  if (!little || !little->GetNativeWindow().GetNativeNSWindow() ||
      opener.pid <= 0 || opener.pid == getpid()) {
    return;
  }
  new OpenerReturner(little, opener.pid);  // Deletes itself.
}

gfx::NativeWindow GetCompassWindowOnTopAt(const gfx::Point& point) {
  // The window server's topmost window there, of any app, on the current
  // desktop only; 0 for none.
  const NSInteger number =
      [NSWindow windowNumberAtPoint:gfx::ScreenPointToNSPoint(point)
          belowWindowWithWindowNumber:0];
  NSWindow* window = number ? [NSApp windowWithWindowNumber:number] : nil;
  if (!window || !window.visible || window.alphaValue <= 0 ||
      window.ignoresMouseEvents) {
    return gfx::NativeWindow();
  }
  return gfx::NativeWindow(window);
}

}  // namespace compass
