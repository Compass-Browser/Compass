// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/views/toast_look/toast_look.h"

#include <algorithm>

#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/multi_contents_view.h"
#include "compass/browser/ui/views/find_bar/find_bar.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/size.h"
#include "ui/gfx/geometry/transform.h"
#include "ui/views/bubble/bubble_border.h"
#include "ui/views/view.h"
#include "ui/views/widget/widget.h"

namespace compass::toasts {

namespace {

// How much smaller the pill starts as it comes in.
constexpr float kEntryScale = 0.92f;

}  // namespace

gfx::Rect GetToastBounds(views::View* anchor_view,
                         const gfx::Size& preferred_size) {
  views::Widget* widget = anchor_view->GetWidget()->GetTopLevelWidget();
  BrowserView* browser_view =
      BrowserView::GetBrowserViewForNativeWindow(widget->GetNativeWindow());

  if (!browser_view) {
    return gfx::Rect();
  }

  // The page card; a window without one (a popup) has its client area.
  gfx::Rect card = widget->GetClientAreaBoundsInScreen();
  if (browser_view->multi_contents_view() &&
      browser_view->multi_contents_view()->GetVisible()) {
    card = browser_view->multi_contents_view()->GetBoundsInScreen();
  }

  // The bounds hold the pill's shadow: the pill itself is that far in.
  const int shadow = views::BubbleBorder::kShadowBlur;
  const int inset = kToastCardPadding - shadow;
  const int width = std::min(preferred_size.width(),
                             std::max(card.width() - 2 * inset, 0));
  const int x = card.right() - inset - width;
  int y = card.y() + inset;

  // The find bar sits in the same corner of the active pane: the toast goes
  // under it (its bounds hold its shadow too, which spaces them).
  if (FindBar* find_bar = FindBar::From(browser_view->browser());
      find_bar && find_bar->IsShowing()) {
    const gfx::Rect bar = find_bar->GetBoundsInScreen();
    if (bar.x() < x + width && x < bar.right()) {
      y = std::max(y, bar.bottom() - shadow);
    }
  }

  return gfx::Rect(x, y, width, preferred_size.height());
}

gfx::Transform GetToastEntryTransform(const gfx::Rect& bounds) {
  const float pivot_x = bounds.right() - views::BubbleBorder::kShadowBlur;
  const float pivot_y = bounds.y() + views::BubbleBorder::kShadowBlur;
  gfx::Transform transform;
  transform.Translate(pivot_x, pivot_y);
  transform.Scale(kEntryScale, kEntryScale);
  transform.Translate(-pivot_x, -pivot_y);
  return transform;
}

}  // namespace compass::toasts
