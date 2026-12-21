// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/reports/feedback_window.h"

#import <AppKit/AppKit.h>

#include "components/remote_cocoa/common/native_widget_ns_window.mojom.h"
#include "ui/views/widget/native_widget_mac.h"

namespace compass {
namespace {

// The page runs under a transparent title bar, as the settings window's,
// with the traffic lights centered on the page's top row (feedback/app.css,
// :host([mac])).
class FeedbackNativeWidgetMac : public views::NativeWidgetMac {
 public:
  explicit FeedbackNativeWidgetMac(views::Widget* widget)
      : views::NativeWidgetMac(widget) {}

  // views::NativeWidgetMac:
  void GetWindowFrameTitlebarHeight(bool* override_titlebar_height,
                                    float* titlebar_height) override {
    *override_titlebar_height = true;
    *titlebar_height = kTrafficLightsRowHeight;
  }

 protected:
  void PopulateCreateWindowParams(
      const views::Widget::InitParams& widget_params,
      remote_cocoa::mojom::CreateWindowParams* params) override {
    // The browser window class: it places the traffic lights by
    // GetWindowFrameTitlebarHeight().
    params->window_class = remote_cocoa::mojom::WindowClass::kBrowser;
    params->style_mask = NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                         NSWindowStyleMaskMiniaturizable |
                         NSWindowStyleMaskFullSizeContentView;
    params->titlebar_appears_transparent = true;
    params->window_title_hidden = true;
    params->animation_enabled = true;
  }

 private:
  // The page's top row, above its card.
  static constexpr float kTrafficLightsRowHeight = 36;
};

}  // namespace

views::NativeWidget* CreateFeedbackNativeWidget(views::Widget* widget) {
  return new FeedbackNativeWidgetMac(widget);
}

}  // namespace compass
